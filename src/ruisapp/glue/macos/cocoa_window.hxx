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

#include "cocoa.hxx"

#ifdef assert
#	undef assert
#endif

#include <ruis/render/native_window.hpp>
#include <utki/debug.hpp>

namespace {
class app_window;
} // namespace

// Base AppKit view shared by all render backends. It owns the pointer to the
// ruisapp window that receives input events and the mouse tracking area, and it
// implements all the event-forwarding handlers. Backend-specific views (e.g.
// MetalView) derive from this and only add what they need (e.g. a CAMetalLayer).
@interface ruis_view : NSView {
@public
	app_window* window;
	NSTrackingArea* ta;
}

- (id)initWithFrame:(NSRect)rect;

- (void)mouseDown:(NSEvent*)e;
- (void)mouseUp:(NSEvent*)e;
- (void)rightMouseDown:(NSEvent*)e;
- (void)rightMouseUp:(NSEvent*)e;
- (void)otherMouseDown:(NSEvent*)e;
- (void)otherMouseUp:(NSEvent*)e;
- (void)scrollWheel:(NSEvent*)e;
- (void)mouseMoved:(NSEvent*)e;
- (void)mouseDragged:(NSEvent*)e;
- (void)rightMouseDragged:(NSEvent*)e;
- (void)otherMouseDragged:(NSEvent*)e;
- (void)mouseEntered:(NSEvent*)e;
- (void)mouseExited:(NSEvent*)e;
- (void)keyDown:(NSEvent*)e;
- (void)keyUp:(NSEvent*)e;

@end

// Shared NSWindow subclass used by all render backends. Its delegate methods are
// backend-agnostic. The content view is created from the view class supplied at
// construction time (e.g. MetalView for the Metal backend, ruis_view otherwise),
// so a single window class serves both backends.
@interface CocoaWindow : NSWindow <NSWindowDelegate> {
@public
	ruis_view* view;
}

- (id)initWithContentRect:(NSRect)contentRect //
				styleMask:(NSUInteger)windowStyle //
				  backing:(NSBackingStoreType)bufferingType //
					defer:(BOOL)deferCreation //
				viewClass:(Class)viewClass;

- (void)init_stuff;

@end

namespace {
// Owns the Obj-C CocoaWindow and releases it on destruction.
class cocoa_window_wrapper
{
public:
	CocoaWindow* const window;

	cocoa_window_wrapper(
		const ruisapp::window_parameters& window_params, //
		Class viewClass, //
		bool visible
	);

	cocoa_window_wrapper(const cocoa_window_wrapper&) = delete;
	cocoa_window_wrapper& operator=(const cocoa_window_wrapper&) = delete;

	cocoa_window_wrapper(cocoa_window_wrapper&&) = delete;
	cocoa_window_wrapper& operator=(cocoa_window_wrapper&&) = delete;

	~cocoa_window_wrapper();
};

// Base class for the per-backend native window implementations. It holds
// everything that is common to the OpenGL and Metal backends (window wrapper,
// cursor state, current window dimensions and the common native_window
// overrides); the derived classes only implement the backend-specific hooks.
class cocoa_window : public ruis::render::native_window
{
protected:
	// Wrapper around the Obj-C CocoaWindow instance.
	cocoa_window_wrapper win;

	// Frame of the window (points) at the time of fullscreen entry, used for fullscreen toggle.
	r4::rectangle<int> before_fullscreen_window_rect{0, 0, 0, 0};

	// Frame of the window (points) at the time of maximize, used to restore it on unmaximize.
	r4::rectangle<int> before_maximized_window_rect{0, 0, 0, 0};

	bool mouse_cursor_currently_visible = true;

	ruis::vec2 cur_win_dims;

	// Creates the window. The derived class supplies the content view class.
	cocoa_window(
		const ruisapp::window_parameters& window_params, //
		Class viewClass, //
		bool visible
	);

public:
	cocoa_window(
		const ruisapp::window_parameters& window_params, //
		Class viewClass
	) :
		cocoa_window(
			window_params, //
			viewClass, //
			true // visible
		)
	{}

	cocoa_window(const cocoa_window&) = delete;
	cocoa_window& operator=(const cocoa_window&) = delete;

	cocoa_window(cocoa_window&&) = delete;
	cocoa_window& operator=(cocoa_window&&) = delete;

	virtual ~cocoa_window() = default;

	void set_app_window(app_window* w);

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

	void set_mouse_cursor_visible(bool visible) override;

	void set_minimized(bool minimized) noexcept override;

	void set_maximized(bool maximized) noexcept override;

	void set_dims(const r4::vector2<unsigned> dims) const noexcept override;

	void set_fullscreen_internal(bool enable) override;

	/**
	 * @brief Update the minimized state stored in the native_window base class without performing
	 * any actual window action.
	 * Called by the window delegate when the window is miniaturized/restored by the user
	 * (e.g. via the Dock or the miniaturize button in the window's title bar).
	 */
	void notify_minimized(bool minimized) noexcept
	{
		// qualified call to the base class to update the state without going through the
		// set_minimized() override, which would miniaturize/deminiaturize the window again
		this->ruis::render::native_window::set_minimized(minimized);
	}

	// Called by the window delegate on every resize. The base records the new
	// dimensions; the derived classes add the backend-specific surface update.
	virtual void resize(const ruis::vec2& dims);
};
} // namespace