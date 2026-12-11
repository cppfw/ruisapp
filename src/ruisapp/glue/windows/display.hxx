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

#include <utki/windows.hpp>

#ifdef RUISAPP_RENDER_OPENGL
#	include <GL/wglext.h>
#elif defined(RUISAPP_RENDER_OPENGLES)
#	include "../egl_utils.hxx"
#endif

namespace {
class display_wrapper
{
public:
	struct window_class_wrapper {
		const wchar_t* const window_class_name;

		window_class_wrapper(
			const wchar_t* window_class_name, //
			WNDPROC window_procedure
		);

		window_class_wrapper(const window_class_wrapper&) = delete;
		window_class_wrapper& operator=(const window_class_wrapper) = delete;

		window_class_wrapper(window_class_wrapper&&) = delete;
		window_class_wrapper& operator=(window_class_wrapper&&) = delete;

		~window_class_wrapper();
	};

	window_class_wrapper dummy_window_class;
	window_class_wrapper regular_window_class;

#ifdef RUISAPP_RENDER_OPENGL
	struct wgl_procedures_wrapper {
		PFNWGLCHOOSEPIXELFORMATARBPROC wgl_choose_pixel_format_arb = nullptr;
		PFNWGLCREATECONTEXTATTRIBSARBPROC wgl_create_context_attribs_arb = nullptr;
		// WGL_EXT_swap_control is used for the vsync control (see native_window::set_vsync_enabled_internal()).
		PFNWGLSWAPINTERVALEXTPROC wgl_swap_interval_ext = nullptr;

		wgl_procedures_wrapper();

		wgl_procedures_wrapper(const wgl_procedures_wrapper&) = delete;
		wgl_procedures_wrapper& operator=(const wgl_procedures_wrapper&) = delete;

		wgl_procedures_wrapper(wgl_procedures_wrapper&&) = delete;
		wgl_procedures_wrapper& operator=(wgl_procedures_wrapper&&) = delete;

		~wgl_procedures_wrapper() = default;
	} wgl_procedures;
#elif defined(RUISAPP_RENDER_OPENGLES)
	egl_display_wrapper egl_display;
#endif

	display_wrapper();
};
} // namespace
