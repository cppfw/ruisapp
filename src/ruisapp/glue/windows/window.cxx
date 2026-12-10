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

#include "window.hxx"

#include <cstdint>
#include <stdexcept>

#include <utki/windows.hpp>

#include "application.hxx"

namespace {
std::wstring utf8_to_utf16(std::string_view s)
{
	if (s.empty())
		return {};
	int size = MultiByteToWideChar(
		CP_UTF8, //
		0,
		s.data(),
		(int)s.size(),
		nullptr,
		0
	);
	std::wstring ws(size, 0);
	MultiByteToWideChar(
		CP_UTF8, //
		0,
		s.data(),
		(int)s.size(),
		ws.data(),
		size
	);
	return ws;
}
} // namespace

native_window::window_wrapper::window_wrapper(
	const display_wrapper::window_class_wrapper& window_class,
	const ruisapp::window_parameters& window_params,
	bool visible
) :
	handle([&]() {
		DWORD style = WS_OVERLAPPEDWINDOW | WS_CLIPSIBLINGS | WS_CLIPCHILDREN;
		DWORD exStyle = WS_EX_APPWINDOW | WS_EX_WINDOWEDGE;

		RECT rc{
			0, //
			0,
			int(window_params.dims.x()),
			int(window_params.dims.y())
		};

		AdjustWindowRectEx(
			&rc, //
			style,
			FALSE,
			exStyle
		);

		auto hwnd = CreateWindowExW(
			WS_EX_APPWINDOW | WS_EX_WINDOWEDGE, // extended style
			window_class.window_class_name,
			utf8_to_utf16(window_params.title).c_str(),
			WS_OVERLAPPEDWINDOW | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
			CW_USEDEFAULT, // x
			CW_USEDEFAULT, // y
			rc.right - rc.left, // width
			rc.bottom - rc.top, // height
			nullptr, // no parent window
			nullptr, // no menu
			GetModuleHandle(nullptr),
			nullptr // do not pass anything to WM_CREATE
		);

		if (hwnd == NULL) {
			// TODO: add error information to the exception message using GetLastError() and FormatMessage()
			throw std::runtime_error("Failed to create a window");
		}

		return hwnd;
	}())
{
	if (visible) {
		ShowWindow(
			this->handle, //
			SW_SHOW
		);
	}
}

native_window::window_wrapper::~window_wrapper()
{
	auto res = DestroyWindow(this->handle);
	utki::assert(
		res,
		[&](auto& o) {
			o << "Failed to destroy window";
		},
		SL
	);
}

native_window::device_context_wrapper::device_context_wrapper(const window_wrapper& window) :
	window(window),
	context([&]() {
		auto hdc = GetDC(this->window.handle);
		if (hdc == NULL) {
			throw std::runtime_error("Failed to create a OpenGL device context");
		}
		return hdc;
	}())
{}

native_window::device_context_wrapper::~device_context_wrapper()
{
	auto res = ReleaseDC(
		this->window.handle, //
		this->context
	);
	utki::assert(
		res,
		[&](auto& o) {
			o << "Failed to release device context";
		},
		SL
	);
}

#ifdef RUISAPP_RENDER_OPENGL
native_window::opengl_context_wrapper::opengl_context_wrapper(
	const display_wrapper& display,
	const device_context_wrapper& device_context,
	const ruisapp::window_parameters& window_params,
	const utki::version_duplet& gl_version,
	HGLRC shared_context
) :
	context([&]() {
		std::array<int, 15> pixel_format_attributes = {
			// Can draw to a window
			WGL_DRAW_TO_WINDOW_ARB,
			GL_TRUE,
			// Supports OpenGL rendering
			WGL_SUPPORT_OPENGL_ARB,
			GL_TRUE,
			// Use double buffering
			WGL_DOUBLE_BUFFER_ARB,
			GL_TRUE,
			// Use RGBA pixel type
			WGL_PIXEL_TYPE_ARB,
			WGL_TYPE_RGBA_ARB,
			// 32 bit color depth
			WGL_COLOR_BITS_ARB,
			32,
			// depth buffer (use 16 bit depth)
			WGL_DEPTH_BITS_ARB,
			window_params.buffers.get(ruisapp::buffer::depth) ? BYTE(utki::byte_bits * 2) : BYTE(0),
			// stencil buffer (use 8 bit depth)
			WGL_STENCIL_BITS_ARB,
			window_params.buffers.get(ruisapp::buffer::stencil) ? BYTE(utki::byte_bits) : BYTE(0),
			// terminating zero for the list
			0
		};

		int format_index = 0;
		UINT num_formats = 0;

		if (!display.wgl_procedures.wgl_choose_pixel_format_arb(
				device_context.context, //
				pixel_format_attributes.data(), // int attributes
				NULL, // no float attributes
				1, // max num formats to return
				&format_index, // return index of the chosen format
				&num_formats // number of matching formats
			))
		{
			throw std::runtime_error("wglChoosePixelFormatARB() failed");
		}

		if (num_formats == 0) {
			throw std::runtime_error("no suitable pixel formats found");
		}

		PIXELFORMATDESCRIPTOR pfd;
		if (DescribePixelFormat(
				device_context.context, //
				format_index,
				sizeof(pfd),
				&pfd
			) == 0)
		{
			throw std::runtime_error("DescribePixelFormat() failed");
		}

		if (!SetPixelFormat(
				device_context.context, //
				format_index,
				&pfd
			))
		{
			throw std::runtime_error("SetPixelFormat() failed");
		}

		auto graphics_api_version = [&ver = gl_version]() {
			if (ver.to_uint32_t() == 0) {
				// default OpenGL version is 2.0
				return utki::version_duplet{
					.major = 2, //
					.minor = 0
				};
			}

			if (ver.major < 2) {
				throw std::invalid_argument(utki::cat("minimal supported OpenGL version is 2.0, requested: ", ver));
			}
			return ver;
		}();

		std::array<int, 7> rendering_context_attribs = {
			WGL_CONTEXT_MAJOR_VERSION_ARB,
			graphics_api_version.major,
			WGL_CONTEXT_MINOR_VERSION_ARB,
			graphics_api_version.minor,
			WGL_CONTEXT_PROFILE_MASK_ARB,
			WGL_CONTEXT_CORE_PROFILE_BIT_ARB,
			0 // terminate the list
		};

		HGLRC hrc = display.wgl_procedures.wgl_create_context_attribs_arb(
			device_context.context, //
			shared_context,
			rendering_context_attribs.data()
		);

		if (hrc == NULL) {
			DWORD error_code = GetLastError();

			std::string error_message;
			switch (error_code) {
				case ERROR_INVALID_VERSION_ARB:
					error_message = "ERROR_INVALID_VERSION_ARB";
					break;
				case ERROR_INVALID_PROFILE_ARB:
					error_message = "ERROR_INVALID_PROFILE_ARB";
					break;
				case ERROR_INVALID_OPERATION:
					error_message = "ERROR_INVALID_OPERATION ";
					break;
				case ERROR_DC_NOT_FOUND:
					error_message = "ERROR_DC_NOT_FOUND";
					break;
				case ERROR_INVALID_PIXEL_FORMAT:
					error_message = "ERROR_INVALID_PIXEL_FORMAT";
					break;
				case ERROR_NO_SYSTEM_RESOURCES:
					error_message = "ERROR_NO_SYSTEM_RESOURCES";
					break;
				case ERROR_INVALID_PARAMETER:
					error_message = "ERROR_INVALID_PARAMETER";
					break;
				case ERROR_INCOMPATIBLE_DEVICE_CONTEXTS_ARB:
					error_message = "ERROR_INCOMPATIBLE_DEVICE_CONTEXTS_ARB";
					break;
				default:
					error_message = "unknown error";
					break;
			}

			auto message = utki::cat(
				"Failed to create OpenGL rendering context, error = ", //
				error_code,
				": ",
				error_message
			);
			throw std::runtime_error(std::move(message));
		}

		return hrc;
	}())
{}

native_window::opengl_context_wrapper::~opengl_context_wrapper()
{
	if (wglGetCurrentContext() == this->context) {
		// unbind context
		auto res = wglMakeCurrent(NULL, NULL);
		utki::assert(
			res,
			[&](auto& o) {
				o << "Deactivating OpenGL rendering context failed";
			},
			SL
		);
	}

	auto res = wglDeleteContext(this->context);
	utki::assert(
		res,
		[&](auto& o) {
			o << "Releasing OpenGL rendering context failed";
		},
		SL
	);
}
#endif

#if defined(RUISAPP_RENDER_VULKAN) || defined(RUISAPP_RENDER_DIRECTX)
native_window::native_window(
	utki::shared_ref<display_wrapper> display,
	const ruisapp::window_parameters& window_params
) :
	display(std::move(display)),
	window(
		this->display.get().regular_window_class, //
		window_params,
		true // visible
	),
	device_context(this->window)
{
	// No rendering context is created here: the Vulkan renderer creates a
	// VkSurfaceKHR from the window handle (see application.cxx) and presentation
	// is handled by the Vulkan render context (vkQueuePresentKHR); the DirectX 12
	// renderer creates the DXGI swapchain from the window handle (see application.cxx)
	// and presentation is handled by the render context (IDXGISwapChain::Present).
}
#else
native_window::native_window(
	utki::shared_ref<display_wrapper> display,
	const utki::version_duplet& gl_version,
	const ruisapp::window_parameters& window_params,
	native_window* shared_gl_context_native_window
) :
	display(std::move(display)),
	window(
		shared_gl_context_native_window ? this->display.get().regular_window_class
										: this->display.get().dummy_window_class, //
		window_params,
		shared_gl_context_native_window != nullptr
	),
	device_context(this->window),
#	ifdef RUISAPP_RENDER_OPENGL
	opengl_context(
		this->display,
		this->device_context, //
		window_params,
		gl_version,
		shared_gl_context_native_window ? shared_gl_context_native_window->opengl_context.context : NULL
	)
#	elif defined(RUISAPP_RENDER_OPENGLES)
	egl_config(
		this->display.get().egl_display, //
		gl_version,
		window_params
	),
	egl_surface(
		this->display.get().egl_display, //
		this->egl_config,
		EGLNativeWindowType(this->window.handle)
	),
	egl_context(
		this->display.get().egl_display, //
		gl_version,
		this->egl_config,
		shared_gl_context_native_window ? shared_gl_context_native_window->egl_context.context : EGL_NO_CONTEXT
	)
#	endif
{
#	ifdef RUISAPP_RENDER_OPENGL
	if (wglGetCurrentContext() == NULL) {
		auto res = wglMakeCurrent(
			this->device_context.context, //
			this->opengl_context.context
		);

		if (!res) {
			throw std::runtime_error("Failed to activate OpenGL rendering context");
		}

		if (glewInit() != GLEW_OK) {
			throw std::runtime_error("GLEW initialization failed");
		}
	}

	// GL sync objects are core since GL 3.2, they are used for the non-blocking
	// frame completion detection (see is_frame_done()).
	this->gl_sync_supported = glewIsSupported("GL_VERSION_3_2") == GL_TRUE;
#	endif
}
#endif

void native_window::bind_rendering_context()
{
#if defined(RUISAPP_RENDER_VULKAN) || defined(RUISAPP_RENDER_DIRECTX)
	// For Vulkan and DirectX 12 there's no concept of binding a rendering context.
	// The render contexts don't need to be made current.
#elif defined(RUISAPP_RENDER_OPENGL)
	auto res = wglMakeCurrent(
		this->device_context.context, //
		this->opengl_context.context
	);
	if (!res) {
		throw std::runtime_error("Failed to activate OpenGL rendering context");
	}
#elif defined(RUISAPP_RENDER_OPENGLES)
	if (eglMakeCurrent(
			this->display.get().egl_display.display,
			this->egl_surface.surface,
			this->egl_surface.surface,
			this->egl_context.context
		) == EGL_FALSE)
	{
		throw std::runtime_error("eglMakeCurrent() failed");
	}
#else
#	error "Unknown graphics API"
#endif
}

void native_window::swap_frame_buffers()
{
#if defined(RUISAPP_RENDER_VULKAN) || defined(RUISAPP_RENDER_DIRECTX)
	// Not used by the Vulkan and DirectX 12 renderers: presentation is handled
	// by the render context itself (vkQueuePresentKHR / IDXGISwapChain::Present).
#elif defined(RUISAPP_RENDER_OPENGL)
	SwapBuffers(this->device_context.context);
	if (this->is_vsync_enabled()) {
		if (this->gl_sync_supported) {
			// Delete the previous frame's fence first, otherwise the fences would
			// accumulate when they are not polled by the glue layer in time
			// (e.g. no render pacing or the loop is busy).
			if (this->present_fence) {
				glDeleteSync(this->present_fence);
				this->present_fence = nullptr;
			}

			// Record a fence on the submitted frame so that the glue layer can detect
			// non-blockingly when its presentation is done (see is_frame_done()).
			//
			// With VSYNC on, SwapBuffers() only queues the present and returns
			// immediately, so the glue layer must not submit the next frame until the
			// queued present is done, otherwise the new frame latches to a later vsync
			// boundary, adding a frame or two of visible lag (it is noticeable when an
			// app renders a mouse cursor itself).
			//
			// The fence signals when all previously submitted GPU work, including the
			// presentation just queued by SwapBuffers(), is done, which is equivalent to
			// what glFinish() used to provide, but without blocking the UI thread.
			this->present_fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
		} else {
			// Fallback for GL < 3.2: blocking wait for the submitted frame to be done.
			glFinish();
		}
	}
#elif defined(RUISAPP_RENDER_OPENGLES)
	this->egl_surface.swap_frame_buffers();
#else
#	error "Unknown graphics API"
#endif
}

ruis::real native_window::get_dots_per_inch()
{
	constexpr auto num_dimensions = 2;
	// average dots per cm over device dimensions
	ruis::real dots_per_cm = (ruis::real(GetDeviceCaps(this->device_context.context, HORZRES)) * std::deci::den /
								  ruis::real(GetDeviceCaps(this->device_context.context, HORZSIZE)) +
							  ruis::real(GetDeviceCaps(this->device_context.context, VERTRES)) * std::deci::den /
								  ruis::real(GetDeviceCaps(this->device_context.context, VERTSIZE))) /
		ruis::real(num_dimensions);

	return ruis::real(dots_per_cm) * ruis::real(utki::cm_per_inch);
}

ruis::real native_window::get_dots_per_pp()
{
	// Return the screen scale factor reported by the system for the monitor the window is
	// currently on, e.g. 1.5 for 150% scaling. The process is made (per-monitor) DPI aware,
	// so this reflects the actual scale of the monitor the window is placed on.
	return get_scale_factor(this->window.handle);
}

void native_window::set_fullscreen_internal(bool enable)
{
	if (enable) {
		// save original window size
		RECT rect;
		if (GetWindowRect(
				this->window.handle, //
				&rect
			) == 0)
		{
			throw std::runtime_error("Failed to get window rect");
		}
		this->before_fullscreen_window_rect.p.x() = rect.left;
		this->before_fullscreen_window_rect.p.y() = rect.top;
		this->before_fullscreen_window_rect.d.x() = rect.right - rect.left;
		this->before_fullscreen_window_rect.d.y() = rect.bottom - rect.top;

		// Set new window style
		SetWindowLong(
			this->window.handle, //
			GWL_STYLE,
			GetWindowLong(this->window.handle, GWL_STYLE) & ~(WS_CAPTION | WS_THICKFRAME)
		);
		SetWindowLong(
			this->window.handle, //
			GWL_EXSTYLE,
			GetWindowLong(this->window.handle, GWL_EXSTYLE) &
				~(WS_EX_DLGMODALFRAME | WS_EX_WINDOWEDGE | WS_EX_CLIENTEDGE | WS_EX_STATICEDGE)
		);

		// set new window size and position
		MONITORINFO mi;
		mi.cbSize = sizeof(mi);
		GetMonitorInfo(MonitorFromWindow(this->window.handle, MONITOR_DEFAULTTONEAREST), &mi);
		SetWindowPos(
			this->window.handle,
			nullptr,
			mi.rcMonitor.left,
			mi.rcMonitor.top,
			mi.rcMonitor.right - mi.rcMonitor.left,
			mi.rcMonitor.bottom - mi.rcMonitor.top,
			SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED
		);
	} else {
		// Reset original window style
		SetWindowLong(
			this->window.handle, //
			GWL_STYLE,
			GetWindowLong(this->window.handle, GWL_STYLE) | (WS_CAPTION | WS_THICKFRAME)
		);
		SetWindowLong(
			this->window.handle, //
			GWL_EXSTYLE,
			GetWindowLong(this->window.handle, GWL_EXSTYLE) |
				(WS_EX_DLGMODALFRAME | WS_EX_WINDOWEDGE | WS_EX_CLIENTEDGE | WS_EX_STATICEDGE)
		);

		SetWindowPos(
			this->window.handle,
			nullptr, // no z-order change
			this->before_fullscreen_window_rect.p.x(),
			this->before_fullscreen_window_rect.p.y(),
			this->before_fullscreen_window_rect.d.x(),
			this->before_fullscreen_window_rect.d.y(),
			SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED
		);
	}
}

bool native_window::is_frame_done()
{
#ifdef RUISAPP_RENDER_OPENGL
	if (!this->present_fence) {
		return true;
	}

	auto res = glClientWaitSync(this->present_fence, GL_SYNC_FLUSH_COMMANDS_BIT, 0);
	if (res == GL_ALREADY_SIGNALED || res == GL_CONDITION_SATISFIED ||
		// on error do not stall the main loop, treat the frame as done
		res == GL_WAIT_FAILED)
	{
		glDeleteSync(this->present_fence);
		this->present_fence = nullptr;
		return true;
	}

	// GL_TIMEOUT_EXPIRED: the frame is not presented yet.
	return false;
#else
	// renderers other than OpenGL do not provide a way to detect the frame completion
	// and they synchronize internally, so the frame is always reported as done
	return true;
#endif
}

bool native_window::is_frame_completion_supported() const
{
#ifdef RUISAPP_RENDER_OPENGL
	return this->gl_sync_supported;
#else
	return false;
#endif
}

bool native_window::is_render_pacing_enabled() const
{
#ifdef RUISAPP_RENDER_OPENGL
	return true;
#else
	// renderers other than OpenGL (Vulkan, DirectX 12, OpenGL ES) either handle the
	// presentation inside the render context (so the glue layer can not defer it) or
	// can not detect the frame completion, so they keep the blocking behaviour
	return false;
#endif
}

void native_window::set_vsync_enabled_internal(bool enable)
{
#ifdef RUISAPP_RENDER_OPENGL
	utki::assert(
		[this]() {
			// wglSwapIntervalEXT() affects the rendering context that is current on this
			// thread, so the rendering context must be bound when this is called
			// (ruis::render::context::set_vsync_enabled() binds it before calling this).
			return wglGetCurrentContext() == this->opengl_context.context;
		},
		SL
	);

	// set the number of frames SwapBuffers() waits for (v-sync) via WGL_EXT_swap_control,
	// if the extension is not available, the v-sync state is tracked by the ruis layer only
	if (this->display.get().wgl_procedures.wgl_swap_interval_ext != nullptr) {
		this->display.get().wgl_procedures.wgl_swap_interval_ext(enable ? 1 : 0);
	}
#else
	static_cast<void>(enable);
#endif
}

uint32_t native_window::get_refresh_period_ms()
{
	const HMONITOR monitor = MonitorFromWindow(this->window.handle, MONITOR_DEFAULTTONEAREST);
	if (monitor == nullptr) {
		return 0;
	}

	if (monitor == this->cached_refresh_period_monitor) {
		// the window is still on the same monitor, return the cached refresh period
		return this->cached_refresh_period_ms;
	}

	// the window was moved to another monitor (or nothing is cached yet),
	// query the refresh rate of that monitor

	MONITORINFOEXW mi{};
	mi.cbSize = sizeof(mi);
	if (GetMonitorInfoW(monitor, &mi) == 0) {
		this->cached_refresh_period_monitor = monitor;
		this->cached_refresh_period_ms = 0;
		return 0;
	}

	DEVMODEW dm{};
	dm.dmSize = sizeof(dm);
	if (EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm) == 0) {
		this->cached_refresh_period_monitor = monitor;
		this->cached_refresh_period_ms = 0;
		return 0;
	}

	uint32_t refresh_period_ms = 0;
	const uint32_t display_frequency_hz = dm.dmDisplayFrequency;
	if (display_frequency_hz > 0) {
		refresh_period_ms = 1000u / display_frequency_hz;
	}

	this->cached_refresh_period_monitor = monitor;
	this->cached_refresh_period_ms = refresh_period_ms;

	return refresh_period_ms;
}
