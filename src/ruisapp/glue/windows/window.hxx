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

#include <cstdint>
#include <string>

#include <ruis/render/native_window.hpp>
#include <utki/version.hpp>
#include <utki/windows.hpp>

#include "../../window.hpp"

#ifdef RUISAPP_RENDER_OPENGL
#	include <GL/glew.h>
#endif

#ifdef RUISAPP_RENDER_OPENGLES
#	include "../egl_utils.hxx"
#endif

#include "display.hxx"

namespace {
class native_window : public ruis::render::native_window
{
	utki::shared_ref<display_wrapper> display;

	struct window_wrapper {
		const HWND handle;

		window_wrapper(
			const display_wrapper::window_class_wrapper& window_class,
			const ruisapp::window_parameters& window_params,
			bool visible
		);

		window_wrapper(const window_wrapper&) = delete;
		window_wrapper& operator=(const window_wrapper&) = delete;

		window_wrapper(window_wrapper&&) = delete;
		window_wrapper& operator=(window_wrapper&&) = delete;

		~window_wrapper();
	} window;

	struct device_context_wrapper {
		const window_wrapper& window;

		const HDC context;

		device_context_wrapper(const window_wrapper& window);

		device_context_wrapper(const device_context_wrapper&) = delete;
		device_context_wrapper& operator=(const device_context_wrapper&) = delete;

		device_context_wrapper(device_context_wrapper&&) = delete;
		device_context_wrapper& operator=(device_context_wrapper&&) = delete;

		~device_context_wrapper();
	} device_context;

#ifdef RUISAPP_RENDER_OPENGL
	struct opengl_context_wrapper {
		const HGLRC context;

		opengl_context_wrapper(
			const display_wrapper& display, //
			const device_context_wrapper& device_context,
			const ruisapp::window_parameters& window_params,
			const utki::version_duplet& gl_version,
			HGLRC shared_context
		);

		opengl_context_wrapper(const opengl_context_wrapper&) = delete;
		opengl_context_wrapper& operator=(const opengl_context_wrapper&) = delete;

		opengl_context_wrapper(opengl_context_wrapper&&) = delete;
		opengl_context_wrapper& operator=(opengl_context_wrapper&&) = delete;

		~opengl_context_wrapper();
	} opengl_context;
#elif defined(RUISAPP_RENDER_OPENGLES)
	egl_config_wrapper egl_config;
	egl_surface_wrapper egl_surface;
	egl_context_wrapper egl_context;
#endif

	bool mouse_cursor_visible = true;

	r4::rectangle<int> before_fullscreen_window_rect{0, 0, 0, 0};

#ifdef RUISAPP_RENDER_OPENGL
	// True if the OpenGL renderer supports sync objects (core since GL 3.2), used for
	// the non-blocking frame completion detection (see is_frame_done()).
	bool gl_sync_supported = false;

	// Fence of the most recently submitted frame, used to detect non-blockingly when
	// the presentation of that frame is done (see is_frame_done()).
	// nullptr if no frame is pending.
	GLsync present_fence = nullptr;
#endif

	// Cached refresh period (in milliseconds) of the monitor the window is currently on;
	// recomputed when the window is moved to another monitor. 0 means the refresh rate is unknown.
	HMONITOR cached_refresh_period_monitor = nullptr;
	uint32_t cached_refresh_period_ms = 0;

public:
	using window_id_type = HWND;

	window_id_type get_id() const noexcept
	{
		return this->window.handle;
	}

	/**
	 * @brief The native window handle.
	 * Used by the Vulkan renderer to create a VK_KHR_win32_surface for presenting frames.
	 */
	HWND get_hwnd() const noexcept
	{
		return this->window.handle;
	}

	/**
	 * @brief Get the current window dimensions in physical pixels (the client area).
	 * The OpenGL/OpenGL ES renderers use this to convert scissor/viewport rects between
	 * the framework's top-left origin convention and the renderers' bottom-left origin.
	 */
	r4::vector2<unsigned> get_dims() const noexcept override
	{
		RECT client_rect;
		if (GetClientRect(this->window.handle, &client_rect) != 0) {
			return {unsigned(client_rect.right - client_rect.left), unsigned(client_rect.bottom - client_rect.top)};
		}
		return {0, 0};
	}

#if defined(RUISAPP_RENDER_VULKAN) || defined(RUISAPP_RENDER_DIRECTX)
	// The Vulkan and DirectX 12 renderers do not create any GL context, so the
	// constructor does not take a GL version or a shared GL context window.
	native_window(utki::shared_ref<display_wrapper> display, const ruisapp::window_parameters& window_params);
#else
	native_window(
		utki::shared_ref<display_wrapper> display,
		const utki::version_duplet& gl_version,
		const ruisapp::window_parameters& window_params,
		native_window* shared_gl_context_native_window
	);
#endif

	void bind_rendering_context() override;

	void swap_frame_buffers() override;

	ruis::real get_dots_per_inch();
	ruis::real get_dots_per_pp();

	void set_mouse_cursor_visible(bool visible) override
	{
		if (visible) {
			if (!this->mouse_cursor_visible) {
				ShowCursor(TRUE);
			}
		} else {
			if (this->mouse_cursor_visible) {
				ShowCursor(FALSE);
			}
		}
		this->mouse_cursor_visible = visible;
	}

	bool is_mouse_cursor_visible() const noexcept
	{
		return this->mouse_cursor_visible;
	}

	void set_fullscreen_internal(bool enable) override;

	void set_vsync_enabled_internal(bool enable) override;

	/**
	 * @brief Check whether the most recently submitted frame is done.
	 *
	 * Used to implement the deferred presentation: the buffer swap is deferred until
	 * the presentation of the previously submitted frame is done, so that the next frame
	 * is not queued behind the pending present (which would add a frame of latency).
	 *
	 * The non-OpenGL renderers do not provide a way to detect the frame completion and
	 * they synchronize internally, so for them this returns true always.
	 * The rendering context must be bound when calling this method.
	 */
	bool is_frame_done();

	/**
	 * @brief Get the refresh period of the monitor the window is currently on, in milliseconds.
	 *
	 * Returns 0 if the refresh rate is unknown. Used by the glue layer to pace the main
	 * loop with the display refresh rate (see application_glue::get_wait_ms()).
	 */
	uint32_t get_refresh_period_ms();

	/**
	 * @brief Check whether the renderer is able to detect when a submitted frame is done.
	 *
	 * When this returns true, the glue layer paces the rendering with the display refresh
	 * rate and defers the presentation of each frame until the frame is done.
	 */
	bool is_frame_completion_supported() const;

	/**
	 * @brief Check whether the render pacing is enabled for this window.
	 *
	 * Returns false for the renderers that can not detect the frame completion (e.g. the
	 * OpenGL ES renderers over EGL), in which case the render call blocks on the vsync
	 * wait inside the swap as it used to.
	 */
	bool is_render_pacing_enabled() const;
};
} // namespace
