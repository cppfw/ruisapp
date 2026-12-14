/*
ruisapp - ruis GUI adaptation layer

Copyright (C) 2016-2025  Ivan Gagis <igagis@gmail.com>

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program. If not, see <http://www.gnu.org/licenses/>.
*/

/* ================ LICENSE END ================ */

#include <array>
#include <string_view>
#include <utility>
#include <vector>

#include <nitki/queue.hpp>
#include <opros/wait_set.hpp>
#include <utki/unicode.hpp>

#ifdef RUISAPP_RENDER_OPENGL
#	include <ruis/render/opengl/context.hpp>
#	include <ruis/render/opengl/factory.hpp>

#elif defined(RUISAPP_RENDER_OPENGLES)
#	include <ruis/render/opengles/context.hpp>
#	include <ruis/render/opengles/factory.hpp>

#elif defined(RUISAPP_RENDER_VULKAN)
#	include <X11/Xlib.h>
#	include <ruis/render/vulkan/context.hpp>
#	include <vulkan/vulkan.h>
#	include <vulkan/vulkan_xlib.h>
#	include <ruis/render/vulkan/device.hpp>
#	include <ruis/render/vulkan/surface.hpp>

#else
#	error "Unknown graphics API"
#endif

#include "../../../application.hpp"
#include "../../unix_common.hxx"

#include "cursor.hxx"
#include "display.hxx"
#include "key_code_map.hxx"
#ifdef RUISAPP_RENDER_VULKAN
#	include "vulkan_window.hxx"
#elif defined(RUISAPP_RENDER_OPENGL)
#	include "opengl_window.hxx"
#elif defined(RUISAPP_RENDER_OPENGLES)
#	include "opengles_window.hxx"
#endif

using namespace std::string_literals;
using namespace std::string_view_literals;

using namespace ruisapp;

#ifdef RUISAPP_RENDER_VULKAN
using native_window_type = vulkan_native_window;
#elif defined(RUISAPP_RENDER_OPENGL)
using native_window_type = opengl_native_window;
#elif defined(RUISAPP_RENDER_OPENGLES)
using native_window_type = opengles_native_window;
#endif

#ifdef RUISAPP_RENDER_VULKAN
namespace {
const utki::shared_ref<ruis::render::vulkan::device> make_device()
{
	std::vector<std::string> instance_extensions = {VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_XLIB_SURFACE_EXTENSION_NAME};
	std::vector<std::string> device_extensions = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
	return utki::make_shared<ruis::render::vulkan::device>(
		instance_extensions, //
		device_extensions //
	);
}
} // namespace
#endif

namespace {
class app_window : public ruisapp::window
{
public:
	utki::shared_ref<native_window_type> ruis_native_window;

	app_window(
		utki::shared_ref<ruis::context> ruis_context, //
		utki::shared_ref<native_window_type> ruis_native_window
	) :
		ruisapp::window(std::move(ruis_context)),
		ruis_native_window(std::move(ruis_native_window))
	{
		utki::assert(
			[&]() {
				ruis::render::native_window& w1 = this->ruis_native_window.get();
				ruis::render::native_window& w2 = this->gui.context.get().window();
				return &w1 == &w2;
			},
			SL
		);
	}

	ruis::vec2 new_win_dims{-1, -1};

	/**
	 * @brief True while a frame rendered due to a dirty GUI has not been presented yet.
	 *
	 * When frame completion detection is available (see
	 * native_window::is_frame_completion_supported()), the main loop skips rendering
	 * the window until the presentation of the frame rendered for the dirty GUI is
	 * done, otherwise the newly rendered frame would be queued behind the pending
	 * one and latched to a later refresh boundary, adding a frame of latency.
	 * The flag is cleared once the frame is presented (see application_glue::render()).
	 */
	bool frame_pending = false;

	/**
	 * @brief True while a frame rendered due to a dirty GUI has been submitted for
	 * presentation through the X11 Present extension, but the PresentCompleteNotify
	 * event for it has not been received yet.
	 *
	 * The Present extension makes the frame presentation non-blocking, so the main loop
	 * can keep running (updating the GUI) while the frame is being presented. This flag
	 * is used to avoid submitting a new frame before the previous one is presented.
	 * It is cleared when the PresentCompleteNotify event is received (see the main loop).
	 */
	bool present_frame_pending = false;
};
} // namespace

namespace {
class application_glue : public utki::destructable
{
public:
	const utki::shared_ref<display_wrapper> display = utki::make_shared<display_wrapper>();

private:
#ifdef RUISAPP_RENDER_VULKAN
	// The Vulkan device is shared between the factory (resource creation) and the windows (surface creation).
	// Surface extensions are needed for creating Vulkan surfaces (one per window) for presenting frames.
	const utki::shared_ref<ruis::render::vulkan::device> device;
#endif
	utki::version_duplet gl_version;

	utki::shared_ref<native_window_type> shared_gl_context_native_window;

	// concrete factory type, #ifdef by renderer
#ifdef RUISAPP_RENDER_VULKAN
	const utki::shared_ref<const ruis::render::vulkan::factory> render_factory;
#elif defined(RUISAPP_RENDER_OPENGL)
	const utki::shared_ref<const ruis::render::opengl::factory> render_factory;
#elif defined(RUISAPP_RENDER_OPENGLES)
	const utki::shared_ref<const ruis::render::opengles::factory> render_factory;
#endif

	const utki::shared_ref<const ruis::render::factory::shaders> common_shaders;
	utki::shared_ref<const ruis::render::renderer::objects> common_render_objects;
	utki::shared_ref<ruis::resource_loader> ruis_resource_loader;

public:
	utki::shared_ref<ruis::style_provider> ruis_style_provider;

private:
	// std::vector is used instead of std::map to preserve the order in which
	// the windows were created, so that application::get_windows() returns the
	// windows in a stable order. The number of windows is small (2-3), so
	// linear lookup by window id is fast enough.
	std::vector<std::pair<native_window_type::window_id_type, utki::shared_ref<app_window>>> windows;

public:
	const auto& get_windows()
	{
		return this->windows;
	}

	auto find_window(native_window_type::window_id_type id)
	{
		return std::ranges::find_if(
			this->windows, //
			[id](const auto& wp) {
				return wp.first == id;
			}
		);
	}

	std::vector<utki::shared_ref<app_window>> windows_to_destroy;

	application_glue(const utki::version_duplet& gl_version) :
#ifdef RUISAPP_RENDER_VULKAN
		device(make_device()),
#endif
		gl_version(gl_version),
		shared_gl_context_native_window( //
			utki::make_shared<native_window_type>(
				this->display, //
				this->gl_version,
				ruisapp::window_parameters{
					.dims = {1, 1},
					.title = {},
					.fullscreen = false,
					.taskbar = false
    },
				nullptr
			)
		),
		// one shared render factory per application
		render_factory(
#ifdef RUISAPP_RENDER_VULKAN
			// Vulkan has no "current context" — all GPU resources live on the VkDevice and
			// are inherently shareable. No surface is needed for the shared factory.
			utki::make_shared<ruis::render::vulkan::factory>(
				utki::make_shared<ruis::render::vulkan::surface>(this->device.get(), VK_NULL_HANDLE)
			)
#elif defined(RUISAPP_RENDER_OPENGL)
			utki::make_shared<ruis::render::opengl::factory>(this->shared_gl_context_native_window)
#elif defined(RUISAPP_RENDER_OPENGLES)
			utki::make_shared<ruis::render::opengles::factory>(this->shared_gl_context_native_window)
#else
#	error "Unknown graphics API"
#endif
		),
		common_shaders( //
			[&]() {
				utki::assert(this->render_factory.to_shared_ptr(), SL);
				return this->render_factory.get().make_shaders();
			}()
		),
		common_render_objects( //
			utki::make_shared<ruis::render::renderer::objects>(this->render_factory.get())
		),
		ruis_resource_loader( //
			utki::make_shared<ruis::resource_loader>(
				this->render_factory, //
				this->common_render_objects
			)
		),
		ruis_style_provider( //
			utki::make_shared<ruis::style_provider>(this->ruis_resource_loader)
		)
	{}

	nitki::queue ui_queue;

	std::atomic_bool quit_flag = false;

	utki::shared_ref<ruis::updater> updater = utki::make_shared<ruis::updater>();

	app_window& make_window(ruisapp::window_parameters window_params)
	{
		auto ruis_native_window = utki::make_shared<native_window_type>(
			this->display, //
			this->gl_version,
			window_params,
			&this->shared_gl_context_native_window.get()
		);

		// create the render context before the ruis::context so we can save a pointer
		// to it without a static_cast later (needed for Vulkan swap_frame_buffers)
#ifdef RUISAPP_RENDER_VULKAN
		auto win_surface = utki::make_shared<ruis::render::vulkan::surface>(this->device.get(), [&]() {
			VkXlibSurfaceCreateInfoKHR ci{};
			ci.sType = VK_STRUCTURE_TYPE_XLIB_SURFACE_CREATE_INFO_KHR;
			ci.dpy = this->display.get().xorg_display.display;
			ci.window = ruis_native_window.get().get_id();
			VkSurfaceKHR surface = VK_NULL_HANDLE;

			::ruis::render::vulkan::check_vk_result(
				vkCreateXlibSurfaceKHR(this->device.get().get_instance(), &ci, nullptr, &surface),
				"vkCreateXlibSurfaceKHR"
			);
			return surface;
		}());
		auto render_context = utki::make_shared<ruis::render::vulkan::context>(
			ruis_native_window, //
			std::move(win_surface), //
			this->render_factory
		);
#elif defined(RUISAPP_RENDER_OPENGL)
		auto render_context = utki::make_shared<ruis::render::opengl::context>(
			ruis_native_window, //
			this->render_factory
		);
#elif defined(RUISAPP_RENDER_OPENGLES)
		auto render_context = utki::make_shared<ruis::render::opengles::context>(
			ruis_native_window, //
			this->render_factory
		);
#else
#	error "Unknown graphics API"
#endif

		auto ruis_context = utki::make_shared<ruis::context>(ruis::context::parameters{
			.post_to_ui_thread_function =
				[this](std::function<void()> proc) {
					this->ui_queue.push_back(std::move(proc));
				},
			.updater = this->updater,
			.renderer = utki::make_shared<ruis::render::renderer>(
				std::move(render_context),
				this->common_shaders,
				this->common_render_objects
			),
			.style_provider =
				[&]() {
					if (!window_params.style_provider) {
						return this->ruis_style_provider;
					}

					// resource loader must be the same
					utki::assert(
						&this->ruis_style_provider.get().res_loader.get() ==
						&window_params.style_provider->res_loader.get()
					);

					return utki::shared_ref(window_params.style_provider);
				}(),
			.units =
				[this]() {
					return ruis::units(
						this->display.get().get_dots_per_inch(), //
						this->display.get().get_dots_per_pp()
					);
				}()
		});

		auto ruisapp_window = utki::make_shared<app_window>(
			std::move(ruis_context), //
			std::move(ruis_native_window)
		);

		auto& nw = ruisapp_window.get().ruis_native_window.get();

		ruisapp_window.get().gui.set_viewport( //
			ruis::rect(
				0, //
				0,
				ruis::real(window_params.dims.x()),
				ruis::real(window_params.dims.y())
			)
		);

		auto id = nw.get_id();
		// assert that the window with this id is not already in the list
		utki::assert(this->find_window(id) == this->windows.end(), SL);
		this->windows.emplace_back(id, std::move(ruisapp_window));

		return this->windows.back().second.get();
	}

	void destroy_window(app_window& w)
	{
		auto id = w.ruis_native_window.get().get_id();
		auto i = this->find_window(id);
		if (i == this->windows.end()) {
			return;
		}

		// Defer actual window object destruction until next main loop cycle,
		// for that put the window to the list of windows to destroy.
		this->windows_to_destroy.push_back(i->second);

		this->windows.erase(i);
	}

	app_window* get_window(native_window_type::window_id_type id)
	{
		auto i = this->find_window(id);
		if (i == this->windows.end()) {
			return nullptr;
		}
		return &i->second.get();
	}

	/**
	 * @brief Render the windows of the application in the main loop.
	 *
	 * Only the windows with a dirty GUI (see ruis::gui::is_dirty()) are rendered - the GUI
	 * components mark the GUI dirty when they change something that affects the rendering.
	 *
	 * When the window's renderer supports frame completion detection (see
	 * native_window::is_frame_completion_supported()), rendering is additionally paced
	 * with the display refresh rate:
	 * - if a frame of the window has been rendered but its presentation is not done yet
	 *   (see app_window::frame_pending), rendering is skipped for the window to avoid
	 *   queuing the new frame behind the pending present;
	 * - the frame buffers are swapped only when the previous frame is done, otherwise
	 *   the render call would block on the vsync wait inside the swap;
	 * - if the previous present of a window is not done at the end of the loop cycle,
	 *   the wait below is limited to the expected refresh period, so that the loop
	 *   resumes close to the refresh boundary to present the next frame.
	 */
	void render()
	{
		for (const auto& w : this->windows) {
			auto& win = w.second.get();
			auto& nat_win = win.ruis_native_window.get();

			if (this->display.get().present_supported) {
				// The X11 Present extension is available: the presentation of the rendered
				// frames is non-blocking and the X server emits a PresentCompleteNotify event
				// when a frame is presented on the screen. Render and submit the frame only
				// when the previous frame has been presented, so that the main loop can keep
				// running (updating the GUI) while the frame is being presented.
				if (!win.gui.is_dirty()) {
					continue;
				}

				if (win.present_frame_pending) {
					// the previous frame is not presented yet, skip rendering
					continue;
				}

				win.render();
				win.swap_frame_buffers();
				win.present_frame_pending = true;
				continue;
			}

			if (nat_win.is_render_pacing_enabled() && nat_win.is_frame_completion_supported() &&
				nat_win.is_vsync_enabled())
			{
				if (!win.gui.is_dirty()) {
					continue;
				}

				// query the frame completion with the rendering context bound
				win.gui.ctx().ren().ctx().apply([&]() {
					if (nat_win.is_frame_done()) {
						// previous frame is presented, the pending render request can be served
						win.frame_pending = false;
					}
				});

				if (win.frame_pending) {
					// skip rendering, the frame requested is not done yet
					continue;
				}

				// render the GUI content only, defer the presentation (the buffer swap)
				// until the frame is done below, to sync the rendering with the refresh rate
				win.render();
				win.frame_pending = true;
			} else {
				// no frame completion detection (or no VSYNC), render and present (swap) now;
				// the render and swap calls are no-ops if the GUI is not dirty
				win.render();
				win.swap_frame_buffers();
			}
		}

		// present the frames that were rendered earlier and whose frame is done now
		for (const auto& w : this->windows) {
			auto& win = w.second.get();
			auto& nat_win = win.ruis_native_window.get();

			if (!nat_win.is_render_pacing_enabled() || !nat_win.is_frame_completion_supported() ||
				!nat_win.is_vsync_enabled() || !win.frame_pending)
			{
				continue;
			}

			win.gui.ctx().ren().ctx().apply([&]() {
				if (nat_win.is_frame_done()) {
					// the previously submitted frame is done, present the new frame.
					// The swap may still block on the vsync wait, it is done here
					// only when the previous present is done, so the block is short.
					win.swap_frame_buffers();
					win.frame_pending = false;
				}
			});
		}
	}

	/**
	 * @brief Time to wait until the next expected refresh of the display the window is on.
	 *
	 * Only windows with the render pacing enabled are taken into account.
	 *
	 * @return time in milliseconds, 0 means no wait limit is needed.
	 */
	uint32_t get_wait_ms()
	{
		constexpr uint32_t max_wait_ms = 100;

		uint32_t to_wait_ms = 0;

		for (const auto& w : this->windows) {
			auto& win = w.second.get();
			auto& nat_win = win.ruis_native_window.get();

			if (!nat_win.is_render_pacing_enabled() || !nat_win.is_frame_completion_supported() ||
				!nat_win.is_vsync_enabled() || !win.frame_pending)
			{
				continue;
			}

			// A present submitted right after a vertical blank takes about one refresh
			// period to complete. This is an approximation: the present may be queued
			// a bit after the refresh boundary, in which case this wait will expire
			// a bit early, that is fine, the loop will just check again.
			const uint32_t refresh_period_ms = nat_win.get_refresh_period_ms();

			if (refresh_period_ms == 0 || refresh_period_ms >= max_wait_ms) {
				// unknown or very slow refresh rate, do not limit the wait
				return 0;
			}

			if (to_wait_ms == 0 || refresh_period_ms < to_wait_ms) {
				to_wait_ms = refresh_period_ms;
			}
		}

		return std::min(to_wait_ms, max_wait_ms);
	}

	void apply_new_win_dims()
	{
		for (auto& win : this->windows) {
			auto& w = win.second.get();
			if (w.new_win_dims.is_positive_or_zero()) {
				w.gui.set_viewport(ruis::rect(0, w.new_win_dims));
				// the resize changes the GUI layout, so the GUI needs rendering
				w.gui.set_dirty();
			}
			w.new_win_dims = {-1, -1};
		}
	}
};
} // namespace

namespace {
application_glue& get_glue(ruisapp::application& app)
{
	// NOLINTNEXTLINE(cppcoreguidelines-pro-type-static-cast-downcast, "false-positive")
	return static_cast<application_glue&>(app.pimpl.get());
}
} // namespace

application::application(parameters params) :
	application(
		{.pimpl = utki::make_unique<application_glue>(params.graphics_api_version), //
		 .directories = get_application_directories(params.name),
		 .params = std::move(params)}
	)
{}

namespace {

class xevent_waitable : public opros::waitable
{
public:
	xevent_waitable(Display* d) :
		opros::waitable(XConnectionNumber(d))
	{}
};

ruis::mouse_button button_number_to_enum(unsigned number)
{
	switch (number) {
		case 1: // NOLINT(cppcoreguidelines-avoid-magic-numbers)
			return ruis::mouse_button::left;
		default:
		case 2: // NOLINT(cppcoreguidelines-avoid-magic-numbers)
			return ruis::mouse_button::middle;
		case 3: // NOLINT(cppcoreguidelines-avoid-magic-numbers)
			return ruis::mouse_button::right;
		case 4: // NOLINT(cppcoreguidelines-avoid-magic-numbers)
			return ruis::mouse_button::wheel_up;
		case 5: // NOLINT(cppcoreguidelines-avoid-magic-numbers)
			return ruis::mouse_button::wheel_down;
		case 6: // NOLINT(cppcoreguidelines-avoid-magic-numbers)
			return ruis::mouse_button::wheel_left;
		case 7: // NOLINT(cppcoreguidelines-avoid-magic-numbers)
			return ruis::mouse_button::wheel_right;
	}
}

class key_event_unicode_provider : public ruis::gui::input_string_provider
{
	const native_window_type& window;
	// NOLINTNEXTLINE(clang-analyzer-webkit.NoUncountedMemberChecker, "false-positive")
	XKeyEvent& event;

public:
	key_event_unicode_provider(
		const native_window_type& window, //
		XKeyEvent& event
	) :
		window(window),
		event(event)
	{}

	std::u32string get() const override
	{
		return this->window.get_string(this->event);
	}
};

} // namespace

void application::quit() noexcept
{
	auto& glue = get_glue(*this);
	glue.quit_flag.store(true);
	// need to make sure the thread wakes up and checks the flag
	this->poke();
}

void application::poke() noexcept
{
	auto& glue = get_glue(*this);
	// static_cast converts the captureless lambda to a function pointer: a
	// function pointer is guaranteed to fit in the std::function small buffer
	// (no heap allocation), whereas a lambda object passed by value is not
	glue.ui_queue.push_back(static_cast<void (*)()>([]() {}));
}

ruisapp::window& application::make_window_internal(window_parameters window_params)
{
	auto& glue = get_glue(*this);
	return glue.make_window(std::move(window_params));
}

void application::destroy_window(ruisapp::window& w)
{
	auto& glue = get_glue(*this);

	utki::assert(dynamic_cast<app_window*>(&w), SL);
	glue.destroy_window(
		// NOLINTNEXTLINE(cppcoreguidelines-pro-type-static-cast-downcast, "assert(dynamic_cast) done")
		static_cast<app_window&>(w)
	);
}

std::vector<std::reference_wrapper<ruisapp::window>> application::get_windows()
{
	auto& glue = get_glue(*this);
	const auto& windows = glue.get_windows();

	std::vector<std::reference_wrapper<ruisapp::window>> ret;
	ret.reserve(windows.size());

	for (auto& w : windows) {
		ret.emplace_back(w.second.get());
	}

	return ret;
}

const std::shared_ptr<ruis::style_provider>& application::get_shared_style_provider()
{
	auto& glue = get_glue(*this);
	return glue.ruis_style_provider.to_shared_ptr();
}

int main(int argc, const char** argv)
{
	auto app = ruisapp::application_factory::make_application(argc, argv);
	if (!app) {
		// Not an error. The app just did not show any GUI to the user.
		return 0;
	}
	utki::assert(app, SL);

	auto& glue = get_glue(*app);

	xevent_waitable xew(glue.display.get().xorg_display.display);

	opros::wait_set wait_set(2);

	wait_set.add(xew, {opros::ready::read}, &xew);
	utki::scope_exit xew_wait_set_scope_exit([&]() {
		wait_set.remove(xew);
	});

	wait_set.add(glue.ui_queue, {opros::ready::read}, &glue.ui_queue);
	utki::scope_exit ui_queue_wait_set_scope_exit([&]() {
		wait_set.remove(glue.ui_queue);
	});

	while (!glue.quit_flag.load()) {
		glue.windows_to_destroy.clear();

		// main loop cycle sequence as required by ruis:
		// - call application::on_loop()
		// - update updateables
		// - render
		// - wait for events and handle them

		app->on_loop();

		auto to_wait_ms = glue.updater.get().update();

		glue.render();

		if (auto paced_wait_ms = glue.get_wait_ms(); paced_wait_ms != 0) {
			// limit the wait to the expected refresh period, so that the loop
			// resumes close to the vertical blank boundary to present the next frame
			to_wait_ms = std::min(to_wait_ms, paced_wait_ms);
		}

		wait_set.wait(to_wait_ms);

		auto triggered_events = wait_set.get_triggered();

		bool ui_queue_ready_to_read = false;

		for (auto& ei : triggered_events) {
			if (ei.user_data == &glue.ui_queue) {
				ui_queue_ready_to_read = true;
			}
		}

		if (ui_queue_ready_to_read) {
			while (auto m = glue.ui_queue.pop_front()) {
				utki::log_debug([](auto& o) {
					o << "loop message" << std::endl;
				});
				m();
			}
		}

		// NOTE: do not check 'read' flag for X event, for some reason when waiting
		//       with 0 timeout it will never be set.
		//       Maybe some bug in XWindows.
		while (XPending(glue.display.get().xorg_display.display) > 0) {
			XEvent event;
			XNextEvent(
				glue.display.get().xorg_display.display, //
				&event
			);

			if (event.type == GenericEvent) {
				// The Present extension events are delivered as generic events. For generic
				// events the event.xany.window field overlaps with the extension opcode, so
				// the window can not be looked up via get_window(event.xany.window), it must
				// be taken from the Present event itself.
				// Present events are XGE cookie events: their data is not part of the XEvent
				// structure, it must be retrieved via XGetEventData() and released via
				// XFreeEventData().
				if (event.xgeneric.extension == glue.display.get().present_opcode) {
					// NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast, "the XEvent structure overlaps with the XGenericEventCookie structure")
					auto* cookie = reinterpret_cast<XGenericEventCookie*>(&event);
					if (XGetEventData(glue.display.get().xorg_display.display, cookie)) {
						if (cookie->evtype == PresentCompleteNotify) {
							// NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast, "the cookie data is laid out as the Present event structure")
							auto* complete_notify = reinterpret_cast<const XPresentCompleteNotifyEvent*>(cookie->data);
							if (auto* complete_win = glue.get_window(complete_notify->window)) {
								complete_win->present_frame_pending = false;
							}
						}
						XFreeEventData(glue.display.get().xorg_display.display, cookie);
					}
				}
				continue;
			}

			// get the window the event is sent to
			auto window = glue.get_window(event.xany.window);
			if (!window) {
				continue;
			}

			auto& w = *window;

			switch (event.type) {
				case Expose:
					if (event.xexpose.count != 0) {
						break;
					}
					// the exposed region needs rendering, mark the GUI dirty so that it is
					// rendered and presented again on the next render() call
					w.gui.set_dirty();
					break;
				case ConfigureNotify:
					// squash all window resize events into one, for that store the new
					// window dimensions and update the viewport later only once
					w.new_win_dims.x() = ruis::real(event.xconfigure.width);
					w.new_win_dims.y() = ruis::real(event.xconfigure.height);
					break;
				case KeyPress:
					{
						// NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-constant-array-index)
						ruis::key key = key_code_map[std::uint8_t(event.xkey.keycode)];

						w.gui.send_key(
							ruis::button_action::press, //
							key
						);

						key_event_unicode_provider string_provider(
							w.ruis_native_window, //
							event.xkey
						);

						w.gui.send_character_input(
							string_provider, //
							key
						);
					}
					break;
				case KeyRelease:
					{
						// NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-constant-array-index)
						ruis::key key = key_code_map[std::uint8_t(event.xkey.keycode)];

						// detect auto-repeated key events
						if (XEventsQueued(
								glue.display.get().xorg_display.display, //
								QueuedAfterReading
							))
						{
							// there are other events queued

							XEvent nev;
							XPeekEvent(
								glue.display.get().xorg_display.display, //
								&nev
							);

							if (nev.type == KeyPress && nev.xkey.time == event.xkey.time &&
								nev.xkey.keycode == event.xkey.keycode)
							{
								// key wasn't actually released
								w.gui.send_character_input(
									key_event_unicode_provider(w.ruis_native_window, nev.xkey), //
									key
								);

								// remove the key down event from queue
								XNextEvent(glue.display.get().xorg_display.display, &nev);
								break;
							}
						}

						w.gui.send_key(
							ruis::button_action::release, //
							key
						);
					}
					break;
				case ButtonPress:
					w.gui.send_mouse_button(
						ruis::button_action::press, //
						ruis::vec2(event.xbutton.x, event.xbutton.y),
						button_number_to_enum(event.xbutton.button),
						0 // pointer_id
					);
					break;
				case ButtonRelease:
					w.gui.send_mouse_button(
						ruis::button_action::release, //
						ruis::vec2(event.xbutton.x, event.xbutton.y),
						button_number_to_enum(event.xbutton.button),
						0 // pointer_id
					);
					break;
				case MotionNotify:
					w.gui.send_mouse_move(
						ruis::vec2(
							event.xmotion.x, //
							event.xmotion.y
						), //
						0 // pointer_id
					);
					break;
				case EnterNotify:
					w.gui.send_mouse_hover(
						true, //
						0 // pointer_id
					);
					break;
				case LeaveNotify:
					w.gui.send_mouse_hover(
						false, //
						0 // pointer_id
					);
					break;
				case ClientMessage:
					// probably a WM_DELETE_WINDOW event
					{
						// NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg)
						char* name = XGetAtomName(
							glue.display.get().xorg_display.display, //
							event.xclient.message_type
						);
						if ("WM_PROTOCOLS"sv == name) {
							auto& nw = w.ruis_native_window.get();
							if (nw.close_handler) {
								nw.close_handler();
							}
						}
						XFree(name);
					}
					break;
				default:
					// ignore
					break;
			}
		}

		glue.apply_new_win_dims();
	}

	return 0;
}
