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

#include "application.hxx"

#include <algorithm>

#include <Shlobj.h> // needed for SHGetFolderPathA()
#include <utki/debug.hpp>

namespace {
void app_window::send_mouse_button_event(
	ruis::button_action action, //
	ruis::vec2 pos,
	ruis::mouse_button button,
	uint32_t pointer_id
)
{
	// WORKAROUND: Windows does not send mouse events when the mouse curosr is outside of the window.
	// So, when the mouse cursor leaves the window, then we send release events for all the pressed
	// buttons as a workaround.
	// So, if the mouse curosr is back to window and then the physical mouse button is released then
	// it would result in double mouse button release event.
	// Thus, we need to check if the button is already up and ignore the release event if it is already up.
	if (!this->mouse_button_state.get(button) && action == ruis::button_action::release) {
		// The button was not up, so ignore the button release event.
		return;
	}

	this->mouse_button_state.set(button);
	this->gui.send_mouse_button(
		action, //
		pos,
		button,
		pointer_id
	);
}

void app_window::update_units_from_system()
{
	auto& units = this->gui.context.get().units;
	auto& natwin = this->ruis_native_window.get();
	units.set_dots_per_pp(natwin.get_dots_per_pp());
	units.set_dots_per_inch(natwin.get_dots_per_inch());
}
} // namespace

namespace {
ruisapp::application::directories get_application_directories(std::string_view app_name)
{
	// the variable is initialized via output argument, so no need
	// to initialize it here
	// NOLINTNEXTLINE(cppcoreguidelines-pro-type-member-init)
	std::array<CHAR, MAX_PATH> path;
	if (SHGetFolderPathA(nullptr, CSIDL_PROFILE, nullptr, 0, path.data()) != S_OK) {
		throw std::runtime_error("failed to get user's profile directory.");
	}

	path.back() = '\0'; // null-terminate the string just in case

	std::string home_dir(path.data(), strlen(path.data()));
	utki::assert(!home_dir.empty(), SL);

	std::replace(
		home_dir.begin(), //
		home_dir.end(),
		'\\',
		'/'
	);

	home_dir = fsif::as_dir(home_dir);

	home_dir.append(1, '.').append(app_name).append(1, '/');

	ruisapp::application::directories dirs;

	dirs.cache = utki::cat(home_dir, "cache/");
	dirs.data = utki::cat(home_dir, "data/");
	dirs.config = utki::cat(home_dir, "config/");
	dirs.state = utki::cat(home_dir, "state/");

	return dirs;
}
} // namespace

application_glue::application_glue(const utki::version_duplet& gl_version) :
	gl_version(gl_version),
#if defined(RUISAPP_RENDER_VULKAN)
	device(make_vulkan_device()),
#elif defined(RUISAPP_RENDER_DIRECTX)
	device(utki::make_shared<ruis::render::directx::device>()),
#elif defined(RUISAPP_RENDER_OPENGL) || defined(RUISAPP_RENDER_OPENGLES)
	shared_gl_context_native_window(utki::make_shared<native_window>(
		this->display,
		this->gl_version,
		ruisapp::window_parameters{
			.dims = {1, 1},
			.fullscreen = false
},
		nullptr // no shared gl context
	)),
#endif
	render_factory([&]() {
#ifdef RUISAPP_RENDER_VULKAN
		// Vulkan has no "current context" — a null surface is sufficient for the factory (resource creation)
		return utki::make_shared<ruis::render::vulkan::factory>(
			utki::make_shared<ruis::render::vulkan::surface>(this->device.get(), VK_NULL_HANDLE)
		);
#elif defined(RUISAPP_RENDER_DIRECTX)
		// DirectX 12 has no "current context" — a null surface (no window) is sufficient
		// for the factory (resource creation); the swapchains are created by the render contexts.
		return utki::make_shared<ruis::render::directx::factory>(
			utki::make_shared<const ruis::render::directx::surface>(this->device.get(), nullptr)
		);
#else
		utki::logcat_debug("application_glue::application_glue(): creating shared gl context", '\n');
#	ifdef RUISAPP_RENDER_OPENGL
		using factory_type = ruis::render::opengl::factory;
#	elif defined(RUISAPP_RENDER_OPENGLES)
		using factory_type = ruis::render::opengles::factory;
#	else
#		error "Unknown graphics API"
#	endif
		auto c = utki::make_shared<factory_type>(this->shared_gl_context_native_window);
		utki::logcat_debug("application_glue::application_glue(): shared gl context created", '\n');
		return c;
#endif
	}()),
	common_shaders(this->render_factory.get().make_shaders()),
	common_render_objects(utki::make_shared<ruis::render::renderer::objects>(this->render_factory.get())),
	ruis_resource_loader( //
		utki::make_shared<ruis::resource_loader>(
			this->render_factory, //
			this->common_render_objects
		)
	),
	ruis_style_provider( //
		utki::make_shared<ruis::style_provider>(this->ruis_resource_loader)
	),
	// the glue is created on the UI thread (the thread running the main loop);
	// post_to_ui_thread() uses this id to post procedures to the UI thread's
	// message queue
	ui_thread_id(::GetCurrentThreadId())
{}

void application_glue::render()
{
	for (const auto& w : this->windows) {
		auto& win = w.second.get();
		auto& nw = win.ruis_native_window.get();

		if (nw.is_render_pacing_enabled() && nw.is_frame_completion_supported() && nw.is_vsync_enabled()) {
			if (!win.render_needed) {
				continue;
			}

			// query the frame completion with the rendering context bound
			win.gui.ctx().ren().ctx().apply([&]() {
				if (nw.is_frame_done()) {
					// previous frame is presented, the pending render request can be served
					win.frame_pending = false;
				}
			});

			if (win.frame_pending) {
				// skip rendering, the frame requested is not done yet
				continue;
			}

			// render the GUI content only, defer the presentation (the buffer swap)
			// until the frame is done below, to sync the rendering with the refresh rate.
			// Only request the deferred presentation if a frame is actually rendered,
			// otherwise there is nothing to present.
			if (win.gui.is_dirty()) {
				win.render();
				win.frame_pending = true;
			}
			win.render_needed = false;
		} else {
			// no frame completion detection (or no VSYNC), render and present (swap) now;
			// the swap is skipped inside window::swap_frame_buffers() if nothing was rendered
			if (win.render_needed) {
				win.render();
				win.swap_frame_buffers();
				win.render_needed = false;
			}
		}
	}

	// present the frames that were rendered earlier and whose frame is done now
	for (const auto& w : this->windows) {
		auto& win = w.second.get();
		auto& nw = win.ruis_native_window.get();

		if (!nw.is_render_pacing_enabled() || !nw.is_frame_completion_supported() || !nw.is_vsync_enabled() ||
			!win.frame_pending)
		{
			continue;
		}

		win.gui.ctx().ren().ctx().apply([&]() {
			if (nw.is_frame_done()) {
				// the previously submitted frame is done, present the new frame.
				// The swap may still block on the vsync wait, it is done here
				// only when the previous present is done, so the block is short.
				win.swap_frame_buffers();
				win.frame_pending = false;
			}
		});
	}
}

uint32_t application_glue::get_wait_ms()
{
	constexpr uint32_t max_wait_ms = 100;

	uint32_t to_wait_ms = 0;

	for (const auto& w : this->windows) {
		auto& win = w.second.get();
		auto& nw = win.ruis_native_window.get();

		if (!nw.is_render_pacing_enabled() || !nw.is_frame_completion_supported() || !nw.is_vsync_enabled() ||
			!win.frame_pending)
		{
			continue;
		}

		// A present submitted right after a vertical blank takes about one refresh
		// period to complete. This is an approximation: the present may be queued
		// a bit after the refresh boundary, in which case this wait will expire
		// a bit early, that is fine, the loop will just check again.
		const uint32_t refresh_period_ms = nw.get_refresh_period_ms();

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

void application_glue::post_to_ui_thread(std::function<void()> procedure)
{
	if ( //
		PostThreadMessage( //
			this->ui_thread_id, // post message to the UI thread's message queue
			WM_USER,
			0, // no wParam
			// NOLINTNEXTLINE(cppcoreguidelines-owning-memory, cppcoreguidelines-pro-type-reinterpret-cast)
			reinterpret_cast<LPARAM>(new std::function<void()>(std::move(procedure)))
		) == 0)
	{
		throw std::runtime_error("PostThreadMessage(): failed");
	}
}

auto application_glue::find_window(native_window::window_id_type id)
{
	return std::ranges::find_if(
		this->windows, //
		[id](const auto& wp) {
			return wp.first == id;
		}
	);
}

app_window* application_glue::get_window(native_window::window_id_type id)
{
	auto i = this->find_window(id);
	if (i == this->windows.end()) {
		return nullptr;
	}

	return &i->second.get();
}

ruisapp::window& application_glue::make_window(ruisapp::window_parameters window_params)
{
#if defined(RUISAPP_RENDER_VULKAN) || defined(RUISAPP_RENDER_DIRECTX)
	auto ruis_native_window = utki::make_shared<native_window>(this->display, window_params);
#else
	auto ruis_native_window = utki::make_shared<native_window>(
		this->display,
		this->gl_version,
		window_params,
		&this->shared_gl_context_native_window.get()
	);
#endif

	auto ruis_context = utki::make_shared<ruis::context>(ruis::context::parameters{
		.post_to_ui_thread_function =
			[this, nw_id = ruis_native_window.get().get_id()](std::function<void()> a) {
				// GUI modifications need rendering
				if (auto* w = this->get_window(nw_id)) {
					w->render_needed = true;
				}
				this->post_to_ui_thread(std::move(a));
			},
		.updater = this->updater,
		.renderer = utki::make_shared<ruis::render::renderer>(
#ifdef RUISAPP_RENDER_VULKAN
			utki::make_shared<ruis::render::vulkan::context>(
				ruis_native_window,
				[&]() {
					// Create a VK_KHR_win32_surface from the window handle. The surface is owned
					// by the surface provider (destroyed together with the render context).
					VkWin32SurfaceCreateInfoKHR sci{};
					sci.sType = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR;
					sci.hinstance = GetModuleHandle(nullptr);
					sci.hwnd = ruis_native_window.get().get_hwnd();
					VkSurfaceKHR vk_surface = VK_NULL_HANDLE;
					vkCreateWin32SurfaceKHR(
						this->device.get().get_instance(), //
						&sci,
						nullptr,
						&vk_surface
					);
					return utki::make_shared<const ruis::render::vulkan::surface>(this->device.get(), vk_surface);
				}(),
				this->render_factory
			),
#elif defined(RUISAPP_RENDER_DIRECTX)
			utki::make_shared<ruis::render::directx::context>(
				ruis_native_window,
				// The surface just holds the window handle; the render context creates
				// the DXGI swapchain from it (owned by the context, destroyed with it).
				utki::make_shared<const ruis::render::directx::surface>(
					this->device.get(), //
					ruis_native_window.get().get_hwnd()
				),
				this->render_factory
			),
#elif defined(RUISAPP_RENDER_OPENGL)
			utki::make_shared<ruis::render::opengl::context>(ruis_native_window, this->render_factory),
#elif defined(RUISAPP_RENDER_OPENGLES)
			utki::make_shared<ruis::render::opengles::context>(ruis_native_window, this->render_factory),
#else
#	error "Unknown graphics API"
#endif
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
					&this->ruis_style_provider.get().res_loader.get() == &window_params.style_provider->res_loader.get()
				);

				return utki::shared_ref(window_params.style_provider);
			}(),
		.units = ruis::units(
			ruis_native_window.get().get_dots_per_inch(), //
			ruis_native_window.get().get_dots_per_pp()
		)
	});

	auto ruisapp_window = utki::make_shared<app_window>(
		std::move(ruis_context), //
		std::move(ruis_native_window)
	);

	ruisapp_window.get().gui.set_viewport( //
		ruis::rect(
			0, //
			0,
			ruis::real(window_params.dims.x()),
			ruis::real(window_params.dims.y())
		)
	);

	auto id = ruisapp_window.get().ruis_native_window.get().get_id();
	// assert that the window with this id is not already in the list
	utki::assert(this->find_window(id) == this->windows.end(), SL);
	this->windows.emplace_back(id, std::move(ruisapp_window));

	return this->windows.back().second.get();
}

void application_glue::destroy_window(native_window::window_id_type id)
{
	auto i = this->find_window(id);
	utki::assert(i != this->windows.end(), SL);

	this->windows_to_destroy.push_back(std::move(i->second));
	this->windows.erase(i);
}

ruisapp::application::application(parameters params) :
	application(
		{utki::make_unique<application_glue>(params.graphics_api_version), //
		 get_application_directories(params.name),
		 std::move(params)}
	)
{}

void ruisapp::application::quit() noexcept
{
	PostQuitMessage( //
		0 // exit code
	);
}

void ruisapp::application::poke() noexcept
{
	// post an empty procedure to the UI thread's message queue; its only
	// purpose is to wake up the main loop
	// static_cast converts the captureless lambda to a function pointer: a
	// function pointer is guaranteed to fit in the std::function small buffer
	// (no heap allocation), whereas a lambda object passed by value is not
	// this function is nothrow, so catch and ignore any exceptions thrown by
	// post_to_ui_thread
	try {
		get_glue().post_to_ui_thread(static_cast<void (*)()>([]() {}));
	} catch (...) {
		utki::log_debug([](auto& o) {
			o << "application::poke(): exception thrown by post_to_ui_thread()" << std::endl;
		});
	}
}

ruisapp::window& ruisapp::application::make_window_internal(ruisapp::window_parameters window_params)
{
	auto& glue = get_glue(*this);
	return glue.make_window(std::move(window_params));
}

void ruisapp::application::destroy_window(ruisapp::window& w)
{
	auto& glue = get_glue(*this);

	utki::assert(dynamic_cast<app_window*>(&w), SL);
	auto& app_win = static_cast<app_window&>(w);
	glue.destroy_window(app_win.ruis_native_window.get().get_id());
}

std::vector<std::reference_wrapper<ruisapp::window>> ruisapp::application::get_windows()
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

const std::shared_ptr<ruis::style_provider>& ruisapp::application::get_shared_style_provider()
{
	auto& glue = get_glue(*this);
	return glue.ruis_style_provider.to_shared_ptr();
}
