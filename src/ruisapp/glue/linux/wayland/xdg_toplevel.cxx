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

#include "xdg_toplevel.hxx"

#include "application.hxx"

xdg_toplevel_wrapper::xdg_toplevel_wrapper(
	wayland_surface_wrapper& wayland_surface, //
	xdg_surface_wrapper& xdg_surface,
	const ruisapp::window_parameters& window_params
) :
	wayland_surface(wayland_surface),
	toplevel(xdg_surface_get_toplevel(xdg_surface.surface))
{
	if (!this->toplevel) {
		throw std::runtime_error("could not get wayland xdg toplevel");
	}

	utki::log_debug([&](auto& o) {
		// NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast, "using C API")
		auto id = wl_proxy_get_id(reinterpret_cast<wl_proxy*>(this->toplevel));
		o << "xgd_toplevel " << std::dec << id << ": CREATED" << std::endl;
	});

	// utki::logcat_debug("xdg_toplevel_wrapper::xdg_toplevel_wrapper(): add listener", '\n');
	xdg_toplevel_add_listener(
		this->toplevel, //
		&listener,
		this
	);
	// utki::logcat_debug("xdg_toplevel_wrapper::xdg_toplevel_wrapper(): listener added", '\n');

	xdg_toplevel_set_title(
		this->toplevel, //
		window_params.title.c_str()
	);

	if (window_params.fullscreen) {
		xdg_toplevel_set_fullscreen(
			this->toplevel, //
			nullptr // TODO: set output
		);
	}

	// This initial surface commit will trigger the initial configure event.
	// The handler of that configure event will create the EGL surface and
	// do the initial surface commit with the buffer attached.
	this->wayland_surface.commit();

	// utki::logcat_debug("xdg_toplevel_wrapper::xdg_toplevel_wrapper(): wayland surface committed", '\n');
}

void xdg_toplevel_wrapper::xdg_toplevel_configure(
	void* data, //
	xdg_toplevel* toplevel,
	int32_t width,
	int32_t height,
	wl_array* states
)
{
	utki::log_debug([&](auto& o) {
		// NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast, "using C API")
		auto id = wl_proxy_get_id(reinterpret_cast<wl_proxy*>(toplevel));
		o << "xgd_toplevel " << std::dec << id << ": CONFIGURE" << std::endl;
	});

	utki::log_debug([&](auto& o) {
		o << "  width = " << std::dec << width << ", height = " << height << std::endl;
	});

	app_window::window_state state;

	utki::assert(states, SL);
	utki::assert(states->size % sizeof(uint32_t) == 0, SL);
	auto states_span = utki::make_span(
		static_cast<uint32_t*>(states->data), //
		states->size / sizeof(uint32_t)
	);

	utki::log_debug([&](auto& o) {
		o << "  states(" << states_span.size() << "):" << std::endl;
	});
	for (uint32_t s : states_span) {
		switch (s) {
			case XDG_TOPLEVEL_STATE_FULLSCREEN:
				utki::log_debug([](auto& o) {
					o << "    fullscreen" << std::endl;
				});
				state.fullscreen = true;
				break;
			case XDG_TOPLEVEL_STATE_MAXIMIZED:
				utki::log_debug([](auto& o) {
					o << "    maximized" << std::endl;
				});
				state.maximized = true;
				break;
			default:
				utki::log_debug([&](auto& o) {
					o << "    " <<
						[&s]() {
							switch (s) {
								case XDG_TOPLEVEL_STATE_RESIZING:
									return "resizing";
								case XDG_TOPLEVEL_STATE_ACTIVATED:
									return "activated";
								case XDG_TOPLEVEL_STATE_TILED_LEFT:
									return "tiled left";
								case XDG_TOPLEVEL_STATE_TILED_RIGHT:
									return "tiled right";
								case XDG_TOPLEVEL_STATE_TILED_TOP:
									return "tiled top";
								case XDG_TOPLEVEL_STATE_TILED_BOTTOM:
									return "tiled bottom";

									// TODO: these are not supported in Debian bookworm and Ubuntu Noble, though supported in Debian trixie. Enagle these when support becomes more common.
									// case XDG_TOPLEVEL_STATE_SUSPENDED:
									// 	return "suspended";
									// case XDG_TOPLEVEL_STATE_CONSTRAINED_LEFT:
									// 	return "constrained left";
									// case XDG_TOPLEVEL_STATE_CONSTRAINED_RIGHT:
									// 	return "constrained right";
									// case XDG_TOPLEVEL_STATE_CONSTRAINED_TOP:
									// 	return "constrained top";
									// case XDG_TOPLEVEL_STATE_CONSTRAINED_BOTTOM:
									// 	return "constrained bottom";

								default:
									return "unknown";
							}
						}()
					  << std::endl;
				});
				break;
		}
	}

	utki::assert(data, SL);
	auto& self = *static_cast<xdg_toplevel_wrapper*>(data);

	auto& glue = get_glue();

	auto window = glue.get_window(self.wayland_surface.surface);
	if (!window) {
		utki::logcat_debug("  could not find window object, perhaps called for shared gl context window", '\n');
		utki::assert(self.wayland_surface.surface == glue.get_shared_gl_context_window_id(), SL);
		return;
	}
	auto& win = *window;
	auto& natwin = win.ruis_native_window.get();

	utki::logcat_debug("  window sequence_number: ", natwin.sequence_number, '\n');

	utki::scope_exit save_actual_state_scope_exit([&]() {
		win.actual_state = state;
	});

	if (win.actual_state.maximized != state.maximized) {
		// the compositor reported a change of the maximized state, which can happen both when the
		// client requested it (via xdg_toplevel.set_maximized/unset_maximized) and when the user
		// changed it via the desktop environment (e.g. clicked the maximize button)
		win.notify_maximized(state.maximized);
	}

	// TODO: refactor. Figure out what is the actual protocol about configure calls with zero/non-zero window size,
	// states reported etc.

	// if both width and height are zero, then it is a state change
	if (width == 0 && height == 0) {
		if (states_span.empty()) {
			utki::logcat_debug("  initial configure call", '\n');

			// Just in case Wayland protocol requires it, do the initial surface commit without a buffer attached
			// (i.e. before calling eglSwapBuffers() for the first time) to signal to the compositor that it's ready for the configuration.
			self.wayland_surface.commit();
			return;
		}

		if (win.actual_state.fullscreen != state.fullscreen) {
			if (!state.fullscreen) {
				// exited fullscreen mode
				win.resize(natwin.pre_fullscreen_win_dims);
			} else {
				// entered fullscreen mode
				utki::logcat_debug(
					"xdg_toplevel_wrapper::xdg_toplevel_configure(): window(", //
					natwin.sequence_number,
					") ",
					"enter fullscreen, cur_window_dims = ",
					natwin.cur_window_dims
				);
			}
		}

		return;
	}

	utki::assert(width >= 0, SL);
	utki::assert(height >= 0, SL);

	if (!self.wayland_surface.is_on_output() && self.wayland_surface.has_ever_been_on_output()) {
		// The surface is currently not on any output, but has been on one before, i.e. the window is
		// minimized or is in the middle of a minimize/restore transition. In this state the configure
		// dimensions reported by the compositor can not be trusted: e.g. mutter computes the configure
		// size as the window rect divided by the geometry scale, and the geometry scale falls back to 1
		// when the window has no monitor assigned (which is the case while the window is minimized).
		// As a result the compositor reports the size in physical pixels instead of logical ones, and
		// applying it here would corrupt the logical window size (cur_window_dims) and double the
		// window size once the window is restored.
		// The window dimensions are refreshed when the surface (re-)enters an output, so it is safe to
		// ignore the configure event in this state.
		utki::logcat_debug(
			"xdg_toplevel_configure(): ignoring configure size ", //
			width, //
			" x ", //
			height, //
			" because the surface is not on any output (window is minimized?)",
			'\n'
		);
		return;
	}

	win.resize(natwin.adjust_compositor_dims(
		{uint32_t(width), //
		 uint32_t(height)}
	));
}

void xdg_toplevel_wrapper::xdg_toplevel_close(
	void* data, //
	xdg_toplevel* toplevel
)
{
	// user requested to close the window

	utki::assert(data, SL);
	auto& self = *static_cast<xdg_toplevel_wrapper*>(data);

	auto& glue = get_glue();

	auto window = glue.get_window(self.wayland_surface.surface);
	if (!window) {
		utki::logcat_debug("xdg_toplevel_wrapper::xdg_toplevel_close(): could not find window object", '\n');
		utki::assert(false, SL);
		return;
	}

	auto& natwin = window->ruis_native_window.get();

	if (natwin.close_handler) {
		natwin.close_handler();
	}
}

void xdg_toplevel_wrapper::xdg_toplevel_wm_capabilities(
	void* data, //
	xdg_toplevel* toplevel,
	wl_array* capabilities
)
{
	// the compositor advertises the window manager capabilities it supports;
	// this event is sent once before the first xdg_surface.configure event

	utki::assert(data, SL);
	auto& self = *static_cast<xdg_toplevel_wrapper*>(data);

	self.can_minimize = false;
	self.can_maximize = false;

	auto caps = static_cast<const uint32_t*>(capabilities->data);
	const size_t num_caps = capabilities->size / sizeof(uint32_t);

	for (size_t i = 0; i < num_caps; ++i) {
		switch (*caps) {
			case XDG_TOPLEVEL_WM_CAPABILITIES_MINIMIZE:
				self.can_minimize = true;
				break;
			case XDG_TOPLEVEL_WM_CAPABILITIES_MAXIMIZE:
				self.can_maximize = true;
				break;
			default:
				break;
		}
		++caps;
	}

	utki::log_debug([&](auto& o) {
		o << "xdg_toplevel wm_capabilities: can_minimize = " << std::boolalpha << self.can_minimize
		  << ", can_maximize = " << self.can_maximize << std::endl;
	});
}

void xdg_toplevel_wrapper::xdg_toplevel_configure_bounds(
	void*, //
	xdg_toplevel*,
	int32_t,
	int32_t
)
{
	// ruisapp does not constrain its window size, so the bounds advertised by the
	// compositor are ignored; this handler exists only because libwayland-client aborts
	// if an event is received for a listener function that is NULL.
}
