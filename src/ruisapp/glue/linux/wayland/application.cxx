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

#include <ruis/widget/widget.hpp>

#ifdef RUISAPP_RENDER_OPENGLES
#	include <ruis/render/opengles/context.hpp>

#elif defined(RUISAPP_RENDER_VULKAN)
#	include <ruis/render/vulkan/context.hpp>
#else
#	error "Unknown graphics API"
#endif

void app_window::resize(const r4::vector2<uint32_t>& dims)
{
	utki::log_debug([&](auto& o) {
		o << "resize window to " << std::dec << dims << std::endl;
	});

	auto& natwin = this->ruis_native_window.get();

	natwin.resize(dims);

	auto& units = this->gui.context.get().units;
	units.set_dots_per_pp(natwin.get_scale());
	units.set_dots_per_inch(natwin.get_dpi());

	this->gui.set_viewport( //
		ruis::rect(
			0, //
			dims.to<ruis::real>() * natwin.get_scale()
		)
	);
}

void app_window::refresh_dimensions()
{
	const auto& dims = this->ruis_native_window.get().cur_window_dims;
	utki::logcat_debug("app_window::refresh_dimensions(): resize to ", dims, '\n');
	this->resize(dims);
}

void app_window::notify_outputs_changed()
{
	if (this->outputs_changed_message_pending) {
		return;
	}

	this->outputs_changed_message_pending = true;

	auto& glue = get_glue();

	glue.wait_kit.ui_queue.push_back([this]() {
		this->outputs_changed_message_pending = false;

		// this call will update ruis::context::units values
		this->refresh_dimensions();

		// reload widgets hierarchy due to possible update of ruis::context::units values
		this->gui.get_root().reload();
	});
}

void app_window::wl_surface_frame_done(
	void* data, //
	wl_callback* callback,
	uint32_t time
)
{
	// utki::logcat_debug("app_window::wl_surface_frame_done(): invoked", '\n');

	utki::assert(data, SL);
	auto& win = *static_cast<app_window*>(data);

	utki::assert(win.frame_callback, SL);
	utki::assert(win.frame_callback == callback, SL);

	wl_callback_destroy(callback);
	win.frame_callback = nullptr;

	// Only swap the buffers here, do not submit the rendering commands: the rendering is
	// started from the main loop cycle by application_glue::render() (window::render()),
	// so by the time the frame callback arrives the GPU work is already submitted and
	// only the fast buffer swap is left to do. This keeps the rendering synchronized
	// with the main loop cycle and the updater.update() calls, so the main loop can not
	// run as a busy loop while there are active updateables.
	// A frame callback is requested only after the render loop has rendered a frame (see
	// application_glue::render()), so the swap below commits a buffer, which means that the
	// surface is mapped from this point on (see app_window::buffer_committed).
	win.buffer_committed = true;
	win.swap_frame_buffers();
}

void app_window::schedule_present()
{
	// the caller must check has_pending_frame_callback() before calling this function
	utki::assert(!this->frame_callback, SL);

	this->frame_callback = this->ruis_native_window.get().make_frame_callback();

	wl_callback_add_listener(
		this->frame_callback, //
		&app_window::wl_surface_frame_listener,
		this
	);

	// After requesting frame callback we need to tell Wayland that our window is dirty,
	// otherwise it will not call the frame callback.
	this->ruis_native_window.get().mark_dirty();

	// utki::logcat_debug("app_window::schedule_present(): scheduled", '\n');
}

ruisapp::application::application(parameters params) :
	application(
		{.pimpl = utki::make_unique<application_glue>(params.graphics_api_version), //
		 .directories = get_application_directories(params.name),
		 .params = std::move(params)}
	)
{}

void ruisapp::application::quit() noexcept
{
	auto& glue = get_glue(*this);
	glue.quit_flag.store(true);
	// need to make sure the thread wakes up and checks the flag
	this->poke();
}

void ruisapp::application::poke() noexcept
{
	auto& glue = get_glue(*this);
	// static_cast converts the captureless lambda to a function pointer: a
	// function pointer is guaranteed to fit in the std::function small buffer
	// (no heap allocation), whereas a lambda object passed by value is not
	glue.wait_kit.ui_queue.push_back(static_cast<void (*)()>([]() {}));
}

ruisapp::window& ruisapp::application::make_window_internal(window_parameters window_params)
{
	auto& glue = get_glue(*this);
	return glue.make_window(std::move(window_params));
}

void ruisapp::application::destroy_window(ruisapp::window& w)
{
	auto& glue = get_glue(*this);

	utki::assert(dynamic_cast<app_window*>(&w), SL);
	glue.destroy_window(
		// NOLINTNEXTLINE(cppcoreguidelines-pro-type-static-cast-downcast, "assert(dynamic_cast) done")
		static_cast<app_window&>(w)
	);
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

ruisapp::window& application_glue::make_window(ruisapp::window_parameters window_params)
{
	utki::logcat_debug("application_glue::make_window(): enter", '\n');

#ifdef RUISAPP_RENDER_VULKAN
	auto ruis_native_window = utki::make_shared<native_window_type>(
		this->display, //
		window_params,
		true // map the window so that it is visible and shows up in the taskbar
	);
#else
	auto ruis_native_window = utki::make_shared<native_window_type>(
		this->display, //
		this->gl_version,
		window_params,
		&this->shared_gl_context_native_window.get()
	);
#endif

	// create the render context before the ruis::context so we can save a pointer
	// to it without a static_cast later (needed for Vulkan swap_frame_buffers)
#ifdef RUISAPP_RENDER_VULKAN
	auto render_context = [this](auto&& win_ref) -> utki::shared_ref<ruis::render::vulkan::context> {
		auto wl_surf = win_ref.get().get_wl_surface();
		auto wl_disp = win_ref.get().get_wl_display();
		auto& vdev = this->device.get();
		VkWaylandSurfaceCreateInfoKHR sci{};
		sci.sType = VK_STRUCTURE_TYPE_WAYLAND_SURFACE_CREATE_INFO_KHR;
		sci.display = wl_disp;
		sci.surface = wl_surf;
		VkSurfaceKHR vk_surf = VK_NULL_HANDLE;
		vkCreateWaylandSurfaceKHR(vdev.get_instance(), &sci, nullptr, &vk_surf);
		auto sp = utki::make_shared<const ruis::render::vulkan::surface>(vdev, vk_surf);
		return utki::make_shared<ruis::render::vulkan::context>(win_ref, sp, this->render_factory);
	}(ruis_native_window);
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
				this->wait_kit.ui_queue.push_back(std::move(proc));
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
					&this->ruis_style_provider.get().res_loader.get() == &window_params.style_provider->res_loader.get()
				);

				return utki::shared_ref(window_params.style_provider);
			}()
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

	auto& ret_win = this->windows.back().second.get();

#ifdef RUISAPP_RENDER_OPENGLES
	// EGL surface for the window is not created yet at this point.
	// In Wayland the EGL surface is created asynchronously.
	// Some further calls (e.g. set_vsync_enabled()) rely on the EGL surface to be created,
	// so we need to block here and wait until the EGL surface is created before proceeding further.
	// We need to wait until Wayland events are handled and xdg_surface configure callback creates the EGL surface.
	// For that we run the wl_display_roundtrip() in a loop until the EGL surface is created.
	// NOTE: an unmapped window (created with visible == false, see ruisapp#81) never gets the
	// configure callback, so its EGL surface will never be created; do not wait for it.
	if (ret_win.ruis_native_window.get().is_mapped()) {
		while (!ret_win.ruis_native_window.get().is_egl_surface_created()) {
			if (wl_display_roundtrip(this->display.get().wayland_display.display) < 0) {
				throw std::runtime_error(
					utki::cat("wl_display_roundtrip() failed while waiting for EGL surface creation: ", strerror(errno))
				);
			}
		}

		utki::assert(ret_win.ruis_native_window.get().is_egl_surface_created(), SL);
	}
#elif defined(RUISAPP_RENDER_VULKAN)
	if (ret_win.ruis_native_window.get().is_mapped()) {
		// A roundtrip ensures the compositor has processed the toplevel and the
		// surface is mapped, so the Vulkan surface created from it is valid.
		wl_display_roundtrip(this->display.get().wayland_display.display);
	}
#endif

	return ret_win;
}

void application_glue::destroy_window(app_window& w)
{
	auto i = this->find_window(w.ruis_native_window.get().get_id());
	utki::assert(i != this->windows.end(), SL);

	// TODO: add comment explaining why deferring is needed, do it in all glue implementations
	// Defer actual window object destruction until next main loop cycle,
	// for that put the window to the list of windows to destroy.
	this->windows_to_destroy.push_back(std::move(i->second));

	this->windows.erase(i);
}

void application_glue::prepare_wayland_queue_for_events_waiting()
{
	auto& disp = this->display.get().wayland_display.display;

	// prepare wayland queue for waiting for events
	while (wl_display_prepare_read(disp) != 0) {
		// utki::log_debug([](auto&o){
		// 	static unsigned counter = 0;
		// 	o << "prepare wayland queue loop " << counter << std::endl;
		// 	++counter;
		// });

		// there are events in wayland queue, dispatch them, as we need empty queue
		// when we start waiting for events on the queue
		if (wl_display_dispatch_pending(disp) < 0) {
			throw std::runtime_error(utki::cat(
				"wl_display_dispatch_pending() failed: ", //
				strerror(errno)
			));
		}
	}
}

void application_glue::wait_and_dispatch(std::uint32_t to_wait_ms)
{
	// prepare wayland queue for waiting for events
	this->prepare_wayland_queue_for_events_waiting();

	auto& disp = this->display.get().wayland_display.display;

	utki::scope_exit scope_exit_wayland_prepare_read([&]() {
		wl_display_cancel_read(disp);
	});

	// send queued wayland requests to server
	if (wl_display_flush(disp) < 0) {
		if (errno == EAGAIN) {
			// std::cout << "wayland display more to flush" << std::endl;
			this->wait_kit.set_wait_for_write(true);
		} else {
			throw std::runtime_error(utki::cat(
				"wl_display_flush() failed: ", //
				strerror(errno)
			));
		}
	} else {
		// std::cout << "wayland display flushed" << std::endl;
		this->wait_kit.set_wait_for_write(false);
	}

	auto wait_result = this->wait_kit.wait(to_wait_ms);

	if (wait_result.ui_queue_ready_to_read) {
		while (auto m = this->wait_kit.ui_queue.pop_front()) {
			utki::log_debug([](auto& o) {
				o << "loop proc" << std::endl;
			});
			m();
		}
	}

	if (wait_result.wayland_queue_ready_to_read) {
		scope_exit_wayland_prepare_read.release();

		// std::cout << "read" << std::endl;
		if (wl_display_read_events(disp) < 0) {
			throw std::runtime_error(utki::cat(
				"wl_display_read_events() failed: ", //
				strerror(errno)
			));
		}

		// std::cout << "disppatch" << std::endl;
		if (wl_display_dispatch_pending(disp) < 0) {
			throw std::runtime_error(utki::cat(
				"wl_display_dispatch_pending() failed: ", //
				strerror(errno)
			));
		}
	}
}

void application_glue::render()
{
	for (const auto& w : this->windows) {
		auto& win = w.second.get();

		// skip the window if a frame callback requested in a previous main loop cycle is still
		// pending, i.e. the compositor has not delivered it yet: the window is still waiting
		// for the previous present, so do not render it again and do not schedule another
		// present for it.
		if (win.has_pending_frame_callback()) {
			continue;
		}

		// Wayland can block eglSwapBuffers() call in case the window (Wayland surface) is not visible,
		// e.g. minimized or fully obscured by another window. To avoid UI thread blockages we need to
		// make sure the Wayland does not block the eglSwapBuffers() call. To do that we need to request
		// a frame from Wayland using wl_surface_frame() call. In that case, Wayland will call a callback
		// when it is a good time to render a frame and then we can do the rendering. In that case Wayland
		// guarantees that the eglSwapBuffers() will not be blocked.
		// Submit the rendering commands here from the main loop cycle, so that the rendering is
		// synchronized with the main loop cycle and with the updater.update() calls. The buffers
		// are then swapped from the frame callback handler (app_window::wl_surface_frame_done())
		// when the compositor signals that it is a good time to present the frame; the swap is fast
		// and does not block, and the GPU work is already submitted by that time.
		// skip the window if the GUI is not dirty: there is nothing to render and nothing
		// to present, so no need to ask the compositor for a frame (the buffer swap is
		// done from the frame callback handler app_window::wl_surface_frame_done()).
		if (!win.gui.is_dirty()) {
			continue;
		}

		win.render();
		win.schedule_present();
	}
}