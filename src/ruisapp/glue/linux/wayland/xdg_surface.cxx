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

#include "xdg_surface.hxx"

#include "application.hxx"

xdg_surface_wrapper::xdg_surface_wrapper(
	wayland_surface_wrapper& wayland_surface, //
	xdg_wm_base_wrapper& xdg_wm_base
) :
	wayland_surface(wayland_surface),
	surface(xdg_wm_base_get_xdg_surface(
		xdg_wm_base.wm_base, //
		wayland_surface.surface
	))
{
	if (!this->surface) {
		throw std::runtime_error("could not create wayland xdg surface");
	}

	utki::log_debug([&](auto& o) {
		// NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast, "using C API")
		auto id = wl_proxy_get_id(reinterpret_cast<wl_proxy*>(this->surface));
		o << "xgd_surface " << std::dec << id << ": CREATED" << std::endl;
	});

	xdg_surface_add_listener(
		this->surface, //
		&listener,
		this // user data
	);
}

void xdg_surface_wrapper::xdg_surface_configure(
	void* data, //
	xdg_surface* surface,
	uint32_t serial
)
{
	utki::assert(data, SL);
	auto& self = *static_cast<xdg_surface_wrapper*>(data);

	utki::log_debug([&](auto& o) {
		// NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast, "using C API")
		auto id = wl_proxy_get_id(reinterpret_cast<wl_proxy*>(surface));
		o << "xgd_surface " << id << ": CONFIGURE" << std::endl;
	});

	// Wayland protocol requires to acknowledge the configure event
	xdg_surface_ack_configure(
		surface, //
		serial
	);

	auto& glue = get_glue();

	auto window = glue.get_window(self.wayland_surface.surface);
	if (!window) {
		utki::logcat_debug("  could not find window object, perhaps called for shared gl context window", '\n');
		utki::assert(self.wayland_surface.surface == glue.get_shared_gl_context_window_id(), SL);
		return;
	}

	auto& win = *window;

	// The EGL surface must be created only once, by the first configure event, before the buffers
	// can be swapped into the surface below.
#ifdef RUISAPP_RENDER_OPENGLES
	auto& natwin = win.ruis_native_window.get();
	if (!natwin.is_egl_surface_created()) {
		natwin.create_egl_surface();
	}
#endif

	// A Wayland surface gets mapped when a buffer is committed to it, so the initial configure
	// event requires a surface commit, otherwise the surface will never be mapped to the screen.
	// For EGL this calls eglSwapBuffers() which does the surface commit for us, for Vulkan it
	// presents a frame (the compositor fires the frame callback for a surface only once the
	// surface has a buffer).
	//
	// NOTE: the commit must be done for the initial configure event only. A configure event can
	// come several times for the same xdg_surface, because a surface commit triggers a configure
	// event. Swapping the buffers submits the buffer which was rendered into, so committing on
	// every configure event submits a buffer which was not rendered into - a previously presented
	// one, or, before the first render, an empty (black) one - and leaves the freshly rendered
	// buffer uncommitted. This presents a stale frame and, worse, it presents a frame on behalf of
	// the render loop, whose own swap (invoked from the frame callback handler
	// app_window::wl_surface_frame_done()) then submits the stale buffer, so the window remains
	// displaying an empty or stale frame (ruisapp#88). All the frames after the initial one are
	// presented by the render loop only: it renders into the back buffer and swaps it out from the
	// frame callback handler.
	//
	// NOTE: skip the commit if the surface is not currently on any output but has been on one
	// before (i.e. the window is minimized). On a minimized surface the compositor does not
	// consume/release the buffers, so the swap would block forever waiting for a buffer release
	// that never comes, which freezes the whole application. The surface will be committed and
	// mapped when the window is restored. The commit must NOT be skipped while the surface has
	// never been on an output yet (the initial map/commit sequence), otherwise the surface would
	// never become mapped.
	if (!win.buffer_committed) {
		if (self.wayland_surface.is_on_output() || !self.wayland_surface.has_ever_been_on_output()) {
			win.gui.context.get().ren().ctx().apply([&]() {
				win.gui.context.get().ren().ctx().swap_frame_buffers();
			});
			win.buffer_committed = true;
		} else {
			utki::logcat_debug(
				"xdg_surface configure: skipping the initial buffer swap because the surface is not on any "
				"output (window is minimized?)",
				'\n'
			);
		}
	}

	// on some Wayland implementations just swapping EGL buffers is not enough and surface commit is needed
	self.wayland_surface.commit();
}
