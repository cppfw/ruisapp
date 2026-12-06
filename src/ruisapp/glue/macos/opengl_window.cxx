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

#include "opengl_window.hxx"

#include <GL/glew.h>

namespace {
native_window::native_window(
	const utki::version_duplet& gl_version, //
	const ruisapp::window_parameters& window_params,
	native_window* shared_gl_context_native_window
) :
	cocoa_window(
		window_params, //
		[ruis_view class], //
		shared_gl_context_native_window != nullptr
	),
	opengl_context(
		window_params, //
		shared_gl_context_native_window ? shared_gl_context_native_window->opengl_context.context
										: nullptr // no shared context
	)
{
	[this->opengl_context.context setView:[this->win.window contentView]];

	// if there are no any GL contexts current, then set this one
	if ([NSOpenGLContext currentContext] == nil) {
		[this->opengl_context.context makeCurrentContext];
	}
	if (glewInit() != GLEW_OK) {
		throw std::runtime_error("GLEW initialization failed");
	}
}

void native_window::resize(const ruis::vec2& dims)
{
	cocoa_window::resize(dims);

	// after resizing window we need to update the OpenGL context
	[this->opengl_context.context update];
}
} // namespace