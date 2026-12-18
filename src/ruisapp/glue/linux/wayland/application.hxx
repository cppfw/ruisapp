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

#pragma once

#include <atomic>
#include <cstdint>
#include <stdexcept>
#include <utility>

#include <nitki/queue.hpp>
#include <opros/wait_set.hpp>

#include "../../../application.hpp"
#include "../../../window.hpp"
#include "../../unix_common.hxx"

#ifdef RUISAPP_RENDER_VULKAN
#	include "vulkan_window.hxx"
using native_window_type = vulkan_native_window;
#else
#	include "opengles_window.hxx"
using native_window_type = opengles_native_window;
#endif

namespace {
class app_window : public ruisapp::window
{
	bool outputs_changed_message_pending = false;

public:
	// keep track of window state as notified by Wayland
	struct window_state {
		bool fullscreen = false;
		bool maximized = false;
		bool activated = false;
	} actual_state;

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

	app_window(const app_window&) = delete;
	app_window& operator=(const app_window&) = delete;

	app_window(app_window&&) = delete;
	app_window& operator=(app_window&&) = delete;

	~app_window() override
	{
		// If we have a pending frame callback, then destroy it in order to cancel the callback.
		// This is to avoid the callback being called after the window object has been destroyed.
		if (this->frame_callback) {
			wl_callback_destroy(this->frame_callback);
		}
	}

	void resize(const r4::vector2<uint32_t>& dims);

	/**
	 * @brief Notify that the window's maximized state has changed, as reported by the compositor
	 * in the xdg_toplevel.configure event.
	 *
	 * Updates the state stored in the native_window base class without requesting the state change
	 * from the compositor again (which the set_maximized() override would do).
	 */
	void notify_maximized(bool maximized) noexcept
	{
		// qualified call to the base class to update the state without going through the
		// set_maximized() override, which would request the state change from the compositor again
		this->ruis_native_window.get().ruis::render::native_window::set_maximized(maximized);
	}

	void refresh_dimensions();

	void notify_outputs_changed();

	/**
	 * @brief Request a frame from the compositor for this window.
	 *
	 * When the compositor is ready to present a frame, it invokes the
	 * app_window::wl_surface_frame_done() callback, which swaps the frame buffers of this window.
	 *
	 * The caller must ensure that a frame callback is not already pending for this window
	 * (see has_pending_frame_callback()), otherwise an assert is triggered.
	 */
	void schedule_present();

	/**
	 * @brief Check if a frame callback requested via schedule_present() is still pending.
	 */
	bool has_pending_frame_callback() const noexcept
	{
		return this->frame_callback != nullptr;
	}

	/**
	 * @brief Whether a buffer has been committed to the window's surface at least once.
	 *
	 * A Wayland surface is mapped only after a buffer has been committed to it, so the configure
	 * event handler has to commit a buffer - but only the initial one, because committing a buffer
	 * which was not rendered into presents an empty or stale frame (see the note in
	 * xdg_surface_configure). This flag tells the configure handler whether the initial buffer has
	 * been committed yet.
	 *
	 * Set by the configure handler which commits the buffer, and by the frame callback handler
	 * app_window::wl_surface_frame_done(), which presents the frames rendered by the render loop.
	 */
	bool buffer_committed = false;

private:
	wl_callback* frame_callback = nullptr;

	static void wl_surface_frame_done(
		void* data, //
		struct wl_callback* callback,
		uint32_t time
	);

	static const constexpr wl_callback_listener wl_surface_frame_listener = {.done = &wl_surface_frame_done};
};
} // namespace

namespace {
#ifdef RUISAPP_RENDER_VULKAN
const utki::shared_ref<ruis::render::vulkan::device> make_device()
{
	std::vector<std::string> instance_extensions = {
		VK_KHR_SURFACE_EXTENSION_NAME,
		VK_KHR_WAYLAND_SURFACE_EXTENSION_NAME
	};
	std::vector<std::string> device_extensions = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
	return utki::make_shared<ruis::render::vulkan::device>(
		instance_extensions, //
		device_extensions //
	);
}
#endif

class application_glue : public utki::destructable
{
public:
	const utki::shared_ref<display_wrapper> display = utki::make_shared<display_wrapper>();

	std::atomic_bool quit_flag = false;

	/**
	 * @brief Groups the waiting-related stuff of the main loop: the Wayland waitable, the UI
	 * queue, and the wait set over them.
	 *
	 * Registers the waitables in the wait set in the constructor and removes them from the
	 * wait set in the destructor.
	 */
	struct wait_kit {
		/**
		 * @brief Waitable for the Wayland display's file descriptor.
		 */
		class wayland_waitable : public opros::waitable
		{
		public:
			wayland_waitable(wayland_display_wrapper& wayland_display) :
				opros::waitable([&]() {
					auto fd = wl_display_get_fd(wayland_display.display);
					utki::assert(fd != 0, SL);
					return fd;
				}())
			{}
		};

		wayland_waitable waitable;

		nitki::queue ui_queue;

		/**
		 * @brief Set of events to wait for in the main loop: the Wayland display's file
		 * descriptor and the UI queue. Registered in the constructor.
		 */
		opros::wait_set wait_set{2};

		// the wait set holds references to the members of this struct, so it can neither be
		// copied nor moved.
		wait_kit(const wait_kit&) = delete;
		wait_kit(wait_kit&&) = delete;
		wait_kit& operator=(const wait_kit&) = delete;
		wait_kit& operator=(wait_kit&&) = delete;

		wait_kit(wayland_display_wrapper& wayland_display) :
			waitable(wayland_display)
		{
			this->wait_set.add(
				this->waitable, //
				{opros::ready::read},
				&this->waitable
			);
			this->wait_set.add(
				this->ui_queue, //
				{opros::ready::read},
				&this->ui_queue
			);
		}

		~wait_kit()
		{
			this->wait_set.remove(this->waitable);
			this->wait_set.remove(this->ui_queue);
		}

		/**
		 * @brief Sets whether to additionally wait for the Wayland display's file descriptor
		 * to be writable (needed when wl_display_flush() returns EAGAIN).
		 */
		void set_wait_for_write(bool wait_for_write)
		{
			utki::flags<opros::ready> wait_for{opros::ready::read};
			if (wait_for_write) {
				wait_for.set(opros::ready::write);
			}
			this->wait_set.change(
				this->waitable, //
				wait_for,
				&this->waitable
			);
		}

		/**
		 * @brief Result of waiting for events: which of the waitables are ready to read.
		 */
		struct wait_result {
			bool ui_queue_ready_to_read;
			bool wayland_queue_ready_to_read;
		};

		/**
		 * @brief Wait for events on the wait set and return which of the waitables are
		 * ready to read.
		 */
		wait_result wait(std::uint32_t to_wait_ms)
		{
			// std::cout << "wait for " << to_wait_ms << "ms" << std::endl;

			this->wait_set.wait(to_wait_ms);

			// std::cout << "waited" << std::endl;

			auto triggered_events = this->wait_set.get_triggered();

			// TODO: wayland queue is constantly ready to read. figure out why.
			// std::cout << "num triggered = " << triggered_events.size() << std::endl;

			// we want to first handle messages of ui queue,
			// but since we don't know the order of triggered objects,
			// first go through all of them and set readiness flags
			wait_result result{};

			for (auto& ei : triggered_events) {
				if (ei.user_data == &this->ui_queue) {
					if (ei.flags.get(opros::ready::error)) {
						throw std::runtime_error("waiting on ui queue errored");
					}
					if (ei.flags.get(opros::ready::read)) {
						// std::cout << "ui queue ready" << std::endl;
						result.ui_queue_ready_to_read = true;
					}
				} else if (ei.user_data == &this->waitable) {
					if (ei.flags.get(opros::ready::error)) {
						throw std::runtime_error("waiting on wayland file descriptor errored");
					}
					if (ei.flags.get(opros::ready::read)) {
						// std::cout << "wayland queue ready to read" << std::endl;
						result.wayland_queue_ready_to_read = true;
					}
				}
			}

			return result;
		}
	};

	/**
	 * @brief Groups the waiting-related stuff of the main loop.
	 */
	wait_kit wait_kit;

	utki::shared_ref<ruis::updater> updater = utki::make_shared<ruis::updater>();

	const utki::version_duplet gl_version;

	// TODO: make windowless shared egl context
	const utki::shared_ref<native_window_type> shared_gl_context_native_window;
#ifdef RUISAPP_RENDER_VULKAN
	// The Vulkan device is shared between the factory (resource creation) and the windows (surface creation).
	// Surface extensions are needed for creating Vulkan surfaces (one per window) for presenting frames.
	const utki::shared_ref<ruis::render::vulkan::device> device;
#endif
	// concrete factory type, #ifdef by renderer
#ifdef RUISAPP_RENDER_VULKAN
	const utki::shared_ref<const ruis::render::vulkan::factory> render_factory;
#elif defined(RUISAPP_RENDER_OPENGLES)
	const utki::shared_ref<const ruis::render::opengles::factory> render_factory;
#endif
	const utki::shared_ref<const ruis::render::factory::shaders> common_shaders;
	const utki::shared_ref<const ruis::render::renderer::objects> common_render_objects;
	const utki::shared_ref<ruis::resource_loader> ruis_resource_loader;
	const utki::shared_ref<ruis::style_provider> ruis_style_provider;

private:
	// std::vector is used instead of std::map to preserve the order in which
	// the windows were created, so that application::get_windows() returns the
	// windows in a stable order. The number of windows is small (2-3), so
	// linear lookup by window id is fast enough.
	std::vector<std::pair<native_window_type::window_id_type, utki::shared_ref<app_window>>> windows;

public:
	std::vector<utki::shared_ref<app_window>> windows_to_destroy;

	const auto& get_windows() const noexcept
	{
		return this->windows;
	}

	native_window_type::window_id_type get_shared_gl_context_window_id() const noexcept
	{
		return this->shared_gl_context_native_window.get().get_id();
	}

	application_glue(const utki::version_duplet& gl_version) :
		wait_kit(this->display.get().wayland_display),
		gl_version(gl_version),
		shared_gl_context_native_window(
	// create a 1x1 hidden window; for Vulkan it is not used by the factory,
	// but the member is a shared_ref which cannot be null
#ifdef RUISAPP_RENDER_VULKAN
			utki::make_shared<native_window_type>(
				this->display, //
				ruisapp::window_parameters{
					.dims = {1, 1},
					.title = {},
					.fullscreen = false,
					.taskbar = false
    },
				// do not map the window, so that it does not show up in the taskbar (ruisapp#81)
				false
			)
#else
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
#endif
		),
#ifdef RUISAPP_RENDER_VULKAN
		device(make_device()),
#endif
		render_factory(
#ifdef RUISAPP_RENDER_VULKAN
			// Vulkan has no "current context" — a null surface is sufficient for the factory (resource creation)
			utki::make_shared<ruis::render::vulkan::factory>(
				utki::make_shared<ruis::render::vulkan::surface>(this->device.get(), VK_NULL_HANDLE)
			)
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

	/**
	 * @brief Prepare the Wayland display queue for waiting for events on its file descriptor.
	 *
	 * Dispatches any pending Wayland events until wl_display_prepare_read() succeeds,
	 * as the queue must be empty when we start waiting for events on it.
	 */
	void prepare_wayland_queue_for_events_waiting();

	/**
	 * @brief Wait for events and dispatch them.
	 * @param to_wait_ms The maximum time in milliseconds to wait for events.
	 */
	void wait_and_dispatch(std::uint32_t to_wait_ms);

	ruisapp::window& make_window(ruisapp::window_parameters window_params);
	void destroy_window(app_window& w);

	auto find_window(native_window_type::window_id_type id)
	{
		return std::ranges::find_if(
			this->windows, //
			[id](const auto& wp) {
				return wp.first == id;
			}
		);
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
	 * @brief Render all windows and request a frame from the compositor for each of them.
	 *
	 * Windows that have a frame callback requested in a previous main loop cycle that the
	 * compositor has not delivered yet are skipped: they are still waiting for the previous
	 * present, so they are not rendered again and no new present is scheduled for them.
	 */
	void render();
};
} // namespace

namespace {
inline application_glue& get_glue(ruisapp::application& app)
{
	// NOLINTNEXTLINE(cppcoreguidelines-pro-type-static-cast-downcast, "false-positive")
	return static_cast<application_glue&>(app.pimpl.get());
}
} // namespace

namespace {
inline application_glue& get_glue()
{
	return get_glue(ruisapp::application::inst());
}
} // namespace
