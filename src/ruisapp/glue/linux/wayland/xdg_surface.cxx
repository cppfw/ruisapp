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

	// The configure callback is invoked by Wayland after initial toplevel configure has been invoked.
	// Right after creating a Wayland surface, according to the Wayland protocol, it
	// should do the initial configure call, after which one is supposed to do the
	// initial surface commit. In case of EGL we have to call eglSwapBuffers(), which will do the
	// surface commit for us. This makes the surface to be mapped to the screen and become visible.
	// If this sequence is not honored the surface will not appear on the screen.

	auto& glue = get_glue();

	auto window = glue.get_window(self.wayland_surface.surface);
	if (!window) {
		utki::logcat_debug("  could not find window object, perhaps called for shared gl context window", '\n');
		utki::assert(self.wayland_surface.surface == glue.get_shared_gl_context_window_id(), SL);
		return;
	}

	auto& win = *window;

#if defined(RUISAPP_RENDER_OPENGL) || defined(RUISAPP_RENDER_OPENGLES)
	auto& natwin = win.ruis_native_window.get();
	// The configure event can come several times for the same xdg_surface
	// because we do several surface commits during the initial configuration,
	// and each commit can trigger a configure event.
	// So, check if the EGL surface is already created, and if not, then create it and do the initial surface commit.
	// Otherwise, if the EGL surface is already created, then just do the surface commit.
	if (!natwin.is_egl_surface_created()) {
		natwin.create_egl_surface();
	}
#endif

	// After initial configure event we need to do the initial surface commit,
	// otherwise the surface will not be mapped to the screen.
	// For EGL this calls eglSwapBuffers() which does the surface commit for us.
	// For Vulkan this presents a frame (the compositor fires the frame callback
	// only after compositing a surface that has a buffer).
	//
	// NOTE: skip the swap if the surface is not currently on any output but has been on one before
	// (i.e. the window is minimized). On a minimized surface the compositor does not consume/release
	// the buffers, so eglSwapBuffers() would block forever waiting for a buffer release that never
	// comes, which freezes the whole application. The surface will be committed and mapped again when
	// the window is restored. The swap must NOT be skipped while the surface has never been on an
	// output yet (the initial map/commit sequence), otherwise the surface would never become mapped.
	if (self.wayland_surface.is_on_output() || !self.wayland_surface.has_ever_been_on_output()) {
		win.gui.context.get().ren().ctx().apply([&]() {
			win.gui.context.get().ren().ctx().swap_frame_buffers();
		});
	} else {
		utki::logcat_debug(
			"xdg_surface configure: skipping buffer swap because the surface is not on any output (window is minimized?)",
			'\n'
		);
	}

	// on some Wayland implementations just swapping EGL buffers is not enough and surface commit is needed
	self.wayland_surface.commit();
}
