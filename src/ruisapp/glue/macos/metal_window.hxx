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

#include <ruis/render/native_window.hpp>
#include <utki/debug.hpp>

#include "cocoa.hxx"

#ifdef assert
#	undef assert
#endif

namespace {
class app_window;
} // namespace

@interface MetalView : NSView {
@public
	CAMetalLayer* metalLayer;
	app_window* window;
	NSTrackingArea* ta;
}

- (id)initWithFrame:(NSRect)rect;
- (void)dealloc;

- (void)mouseDown:(NSEvent*)e;
- (void)mouseUp:(NSEvent*)e;
- (void)rightMouseDown:(NSEvent*)e;
- (void)rightMouseUp:(NSEvent*)e;
- (void)otherMouseDown:(NSEvent*)e;
- (void)otherMouseUp:(NSEvent*)e;
- (void)scrollWheel:(NSEvent*)e;

- (void)mouseDragged:(NSEvent*)e;
- (void)rightMouseDragged:(NSEvent*)e;
- (void)otherMouseDragged:(NSEvent*)e;
- (void)mouseMoved:(NSEvent*)e;
- (void)mouseEntered:(NSEvent*)e;
- (void)mouseExited:(NSEvent*)e;

- (void)keyDown:(NSEvent*)e;
- (void)keyUp:(NSEvent*)e;

@end

@interface CocoaWindow : NSWindow <NSWindowDelegate> {
@public
	MetalView* view;
}

- (id)initWithContentRect:(NSRect)contentRect //
				styleMask:(NSUInteger)windowStyle
				  backing:(NSBackingStoreType)bufferingType
					defer:(BOOL)deferCreation;
- (void)dealloc;

- (BOOL)canBecomeKeyWindow;
- (BOOL)canBecomeMainWindow;
- (BOOL)acceptsFirstResponder;

- (void)windowDidResize:(NSNotification*)n;
- (void)windowDidChangeScreen:(NSNotification*)n;
- (BOOL)windowShouldClose:(id)sender;
- (NSSize)windowWillResize:(NSWindow*)sender toSize:(NSSize)frameSize;

- (void)init_stuff;

@end

namespace {
class native_window : public ruis::render::native_window
{
	struct cocoa_window_wrapper {
		CocoaWindow* const window;

		cocoa_window_wrapper(
			const ruisapp::window_parameters& window_params, //
			bool visible = true
		) :
			window([&]() {
				auto w = [[CocoaWindow alloc]
					initWithContentRect:NSMakeRect(
											0, //
											0,
											window_params.dims.x(),
											window_params.dims.y()
										)
							  styleMask:(NSWindowStyleMaskResizable | NSWindowStyleMaskMiniaturizable |
										 NSWindowStyleMaskClosable | NSWindowStyleMaskTitled)
								backing:NSBackingStoreBuffered
								  defer:NO];
				if (!w) {
					throw std::runtime_error(
						"cocoa_window_wrapper::cocoa_window_wrapper(): failed to create cocoa window object"
					);
				}
				return w;
			}())
		{
			[this->window setTitle:[NSString stringWithUTF8String:window_params.title.c_str()]];

			if (visible) {
				[this->window makeKeyAndOrderFront:nil];
				[this->window orderFrontRegardless];
			}
		}

		cocoa_window_wrapper(const cocoa_window_wrapper&) = delete;
		cocoa_window_wrapper& operator=(const cocoa_window_wrapper&) = delete;

		cocoa_window_wrapper(cocoa_window_wrapper&&) = delete;
		cocoa_window_wrapper& operator=(cocoa_window_wrapper&&) = delete;

		~cocoa_window_wrapper()
		{
			// after releasing the cocoa window object, it still can be referenced from somewhere else,
			// so to prevent forwarding input events to a destroyed ruisapp window, set the pointer to nullptr
			this->window->view->window = nullptr;

			// Remove window from screen
			[this->window orderOut:nil];

			[this->window release];
		}
	} cocoa_window;

	// Frame of the window (points) at the time of fullscreen entry, used for fullscreen toggle.
	r4::rectangle<int> before_fullscreen_window_rect{0, 0, 0, 0};

	bool mouse_cursor_currently_visible = true;

	ruis::vec2 cur_win_dims;

public:
	native_window(
		const utki::version_duplet& gl_version, //
		const ruisapp::window_parameters& window_params
	);

	CAMetalLayer* current_metal_layer() const noexcept
	{
		auto* view = this->cocoa_window.window != nil ? this->cocoa_window.window->view : nil;
		return view != nil ? view->metalLayer : nil;
	}

	void set_app_window(app_window* w)
	{
		utki::assert(!this->cocoa_window.window->view->window, SL);
		this->cocoa_window.window->view->window = w;
	}

	void bind_rendering_context() override
	{
		// Metal has no global "current context": draws are recorded by the
		// current Metal rendering context.
	}

	void swap_frame_buffers() override
	{
		// The Metal renderer presents the CAMetalDrawable itself in
		// context::swap_frame_buffers(); the window has no own swap to perform.
	}

	void set_vsync_enabled_internal(bool enabled) override
	{
		if (auto* layer = this->current_metal_layer()) {
			layer.displaySyncEnabled = enabled ? YES : NO;
		}
	}

	void set_mouse_cursor_visible(bool visible) override;

	bool is_mouse_cursor_visible() const noexcept
	{
		return this->mouse_cursor_currently_visible;
	}

	const ruis::vec2& dims() const noexcept
	{
		return this->cur_win_dims;
	}

	r4::vector2<unsigned> get_dims() const noexcept override;

	ruis::real get_scale() const noexcept;

	ruis::real get_dpi() const noexcept;

	void resize(const ruis::vec2& dims)
	{
		this->cur_win_dims = dims;

		// Update the Metal layer to match the current content rect.
		if (auto* layer = this->current_metal_layer()) {
			NSWindow* nsw = this->cocoa_window.window;
			// The view is layer-backed, so AppKit keeps the layer's geometry
			// (frame/bounds) in sync with the view's bounds. Do not set
			// layer.frame manually: it would be expressed in screen coordinates
			// and fight that sync, mispositioning the rendered content.
			layer.contentsScale = [nsw backingScaleFactor];

			// CAMetalLayer does not resize its drawable automatically when the layer
			// bounds change (unlike the OpenGL default framebuffer). The drawable size
			// must be set explicitly, otherwise the rendered content keeps the old size
			// and gets stretched/squeezed to fit the new window size on resize.
			// drawableSize is in pixels, hence the content size (in points) is
			// multiplied by the layer's contentsScale.
			layer.drawableSize = NSMakeSize(
				dims.x() * layer.contentsScale, //
				dims.y() * layer.contentsScale
			);
		}
	}

	void set_fullscreen_internal(bool enable) override;
};
} // namespace
