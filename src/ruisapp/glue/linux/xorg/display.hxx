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

#include <X11/extensions/Xpresent.h>
#include <gtk/gtk.h>

#ifdef RUISAPP_RENDER_OPENGL
#	include <GL/glx.h>

#elif defined(RUISAPP_RENDER_OPENGLES)
#	include "../../egl_utils.hxx"
#endif

#include "cursor.hxx"
#include "xorg_display_wrapper.hxx"

namespace {
class display_wrapper
{
public:
	xorg_display_wrapper xorg_display;

	// X11 Presentation extension (https://www.x.org/releases/X11R7.7/doc/xextproto/present.html).
	// When it is supported by the X server, the presentation of the rendered frames is done
	// asynchronously by the X server and it emits a PresentCompleteNotify event when the
	// frame is presented on the screen, which is used to pace the rendering.
	bool present_supported = false;
	// The X11 extension major request opcode of the Presentation extension, returned
	// by XPresentQueryExtension(). X11 delivers the extension's cookie events (such as
	// PresentCompleteNotify) as GenericEvents, and the event's xgeneric.extension field
	// carries this opcode, so it is used in the event loop to recognize the events of
	// the Presentation extension before retrieving their data via XGetEventData().
	int present_opcode = 0;

	struct xorg_input_method_wrapper {
		const XIM xim;

		xorg_input_method_wrapper(const xorg_display_wrapper& display) :
			xim([&]() {
				auto xim = XOpenIM(
					display.display, //
					nullptr,
					nullptr,
					nullptr
				);
				if (xim == nullptr) {
					throw std::runtime_error("XOpenIM() failed");
				}
				return xim;
			}())
		{}

		xorg_input_method_wrapper(const xorg_input_method_wrapper&) = delete;
		xorg_input_method_wrapper& operator=(const xorg_input_method_wrapper&) = delete;

		xorg_input_method_wrapper(xorg_input_method_wrapper&&) = delete;
		xorg_input_method_wrapper& operator=(xorg_input_method_wrapper&&) = delete;

		~xorg_input_method_wrapper()
		{
			XCloseIM(this->xim);
		}
	} xorg_input_method;

#if defined(RUISAPP_RENDER_OPENGLES)
	egl_display_wrapper egl_display;
#endif

	const ruis::real scale_factor;

	display_wrapper() :
		xorg_input_method(this->xorg_display),
#if defined(RUISAPP_RENDER_OPENGLES)
		// The window and its visual are created on the X11 display, so the EGL
		// display has to be created on the X11 platform as well. eglGetDisplay()
		// alone auto-selects the platform from the environment (e.g. it picks the
		// Wayland platform when WAYLAND_DISPLAY is set, whose
		// EGL_NATIVE_VISUAL_ID is not a valid X11 visual id, causing
		// XGetVisualInfo() to fail, or it may crash inside the Wayland EGL
		// driver). Requesting the X11 platform explicitly is independent of the
		// environment, which is why the same binary could work in one environment
		// and fail in another.
		egl_display(this->xorg_display.display, EGL_PLATFORM_X11_EXT),
#endif
		scale_factor([]() {
			gtk_init();

			auto disp = gdk_display_open(
				// We have to use nullptr here because on Wayland it cannot connect to :0 X display even if XWayland is enabled,
				// because the display name in that case is 'wayland-0'.
				// Using nullptr here makes it detect the correct display automatically.
				nullptr
			);
			utki::assert(disp, SL);
			std::cout << "gdk display name = " << gdk_display_get_name(disp) << std::endl;
			auto surf = gdk_surface_new_toplevel(disp);
			utki::assert(surf, SL);
			auto mon = gdk_display_get_monitor_at_surface(disp, surf);
			if (!mon) {
				// Fallback: use the first monitor
				auto monitors = gdk_display_get_monitors(disp);
				mon = GDK_MONITOR(g_list_model_get_item(monitors, 0));
				g_object_unref(monitors);
			}
			utki::assert(mon, SL);
			int sf = gdk_monitor_get_scale_factor(mon);

			auto scale_factor = ruis::real(sf);

			std::cout << "display scale factor = " << scale_factor << std::endl;
			return scale_factor;
		}())
	{
#if defined(RUISAPP_RENDER_OPENGL)
		{
			int glx_ver_major = 0;
			int glx_ver_minor = 0;
			if (!glXQueryVersion(
					this->xorg_display.display, //
					&glx_ver_major,
					&glx_ver_minor
				))
			{
				throw std::runtime_error("glXQueryVersion() failed");
			}

			// we need the following:
			// - glXQueryExtensionsString(), availabale starting from GLX version 1.1
			// - FBConfigs, availabale starting from GLX version 1.3
			// minimum GLX version needed is 1.3
			if (glx_ver_major < 1 || (glx_ver_major == 1 && glx_ver_minor < 3)) {
				throw std::runtime_error("GLX version 1.3 or above is required");
			}
		}
#endif

		{
			// Query the X11 Presentation extension, it is renderer agnostic. When it is
			// available, the presentation of the rendered frames is non-blocking and the
			// X server emits a PresentCompleteNotify event when a frame is presented.
			int major_opcode = 0;
			int event_base = 0;
			int error_base = 0;
			this->present_supported = XPresentQueryExtension(
				this->xorg_display.display, //
				&major_opcode,
				&event_base,
				&error_base
			);
			if (this->present_supported) {
				this->present_opcode = major_opcode;
				std::cout << "X11 Present extension is supported, opcode: " << major_opcode << std::endl;
			} else {
				std::cout << "X11 Present extension is not supported, frame completion detection is unavailable"
						  << std::endl;
			}
		}
	}

	display_wrapper(const xorg_display_wrapper&) = delete;
	display_wrapper& operator=(const xorg_display_wrapper&) = delete;

	display_wrapper(xorg_display_wrapper&&) = delete;
	display_wrapper& operator=(xorg_display_wrapper&&) = delete;

	ruis::real get_dots_per_inch()
	{
		int src_num = 0;

		constexpr auto mm_per_cm = 10;

		ruis::real value =
			// NOLINTNEXTLINE(cppcoreguidelines-pro-type-cstyle-cast, cppcoreguidelines-pro-bounds-pointer-arithmetic)
			((ruis::real(DisplayWidth(this->xorg_display.display, src_num))
			  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-cstyle-cast, cppcoreguidelines-pro-bounds-pointer-arithmetic)
			  / (ruis::real(DisplayWidthMM(this->xorg_display.display, src_num)) / ruis::real(mm_per_cm)))
			 // NOLINTNEXTLINE(cppcoreguidelines-pro-type-cstyle-cast, cppcoreguidelines-pro-bounds-pointer-arithmetic)
			 +
			 // NOLINTNEXTLINE(cppcoreguidelines-pro-type-cstyle-cast, cppcoreguidelines-pro-bounds-pointer-arithmetic)
			 (ruis::real(DisplayHeight(this->xorg_display.display, src_num))
			  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-cstyle-cast, cppcoreguidelines-pro-bounds-pointer-arithmetic)
			  / (ruis::real(DisplayHeightMM(this->xorg_display.display, src_num)) / ruis::real(mm_per_cm)))) /
			2;
		value *= ruis::real(utki::cm_per_inch);
		return value;
	}

	ruis::real get_dots_per_pp()
	{
		return this->scale_factor;
	}

	cursor_wrapper& get_cursor(ruis::mouse_cursor c)
	{
		auto& p = this->cursors[c];
		if (!p) {
			p = std::make_unique<cursor_wrapper>(this->xorg_display, c);
		}
		return *p;
	}

private:
	utki::enum_array<std::unique_ptr<cursor_wrapper>, ruis::mouse_cursor> cursors;
};
} // namespace
