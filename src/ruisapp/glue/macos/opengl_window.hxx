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

#include "cocoa_window.hxx"

namespace {
class app_window;
} // namespace

namespace {
class native_window : public cocoa_window
{
	struct opengl_context_wrapper {
		NSOpenGLContext* const context;

		opengl_context_wrapper(
			const ruisapp::window_parameters& window_params, //
			NSOpenGLContext* shared_context
		) :
			context([&]() {
				std::vector<NSOpenGLPixelFormatAttribute> attributes;
				attributes.push_back(NSOpenGLPFAAccelerated);
				attributes.push_back(NSOpenGLPFAColorSize);
				attributes.push_back(24);
				if (window_params.buffers.get(ruisapp::buffer::depth)) {
					attributes.push_back(NSOpenGLPFADepthSize);
					attributes.push_back(16);
				}
				if (window_params.buffers.get(ruisapp::buffer::stencil)) {
					attributes.push_back(NSOpenGLPFAStencilSize);
					attributes.push_back(8);
				}
				attributes.push_back(NSOpenGLPFADoubleBuffer);
				attributes.push_back(NSOpenGLPFASupersample);
				attributes.push_back(0);

				NSOpenGLPixelFormat* pixel_format = [[NSOpenGLPixelFormat alloc] initWithAttributes:attributes.data()];
				if (pixel_format == nil) {
					throw std::runtime_error(
						"opengl_context_wrapper::opengl_context_wrapper(): failed to create pixel format"
					);
				}

				utki::scope_exit pixel_format_scope_exit([&]() {
					[pixel_format release];
				});

				auto c = [[NSOpenGLContext alloc] initWithFormat:pixel_format shareContext:shared_context];

				if (!c) {
					throw std::runtime_error(
						"opengl_context_wrapper::opengl_context_wrapper(): failed to create OpenGL context"
					);
				}

				return c;
			}())
		{}

		opengl_context_wrapper(const opengl_context_wrapper&) = delete;
		opengl_context_wrapper& operator=(const opengl_context_wrapper&) = delete;

		opengl_context_wrapper(opengl_context_wrapper&&) = delete;
		opengl_context_wrapper& operator=(opengl_context_wrapper&&) = delete;

		~opengl_context_wrapper()
		{
			if ([NSOpenGLContext currentContext] == this->context) {
				[NSOpenGLContext clearCurrentContext];
			}
			[this->context release];
		}
	} opengl_context;

public:
	native_window(
		const utki::version_duplet& gl_version, //
		const ruisapp::window_parameters& window_params,
		native_window* shared_gl_context_native_window
	);

	void bind_rendering_context() override
	{
		[this->opengl_context.context makeCurrentContext];
	}

	void swap_frame_buffers() override
	{
		[this->opengl_context.context flushBuffer];
	}

	void set_vsync_enabled_internal(bool enabled) override
	{
		GLint sync = enabled ? 1 : 0;
		[this->opengl_context.context setValues:&sync forParameter:NSOpenGLCPSwapInterval];

		// TODO: set swap interval to 1 if vsync has just been enabled? To make sure it is 1?
		// GLint swapInt = enabled ? 1 : 0;
		// [this->opengl_context.context setValues:&swapInt forParameter:NSOpenGLContextParameterSwapInterval];
	}

	void resize(const ruis::vec2& dims) override;
};
} // namespace