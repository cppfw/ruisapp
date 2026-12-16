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

#include "cocoa_window.hxx"

#include <stdexcept>

#include "key_code.map.hxx"

namespace {
void handle_mouse_button(
	NSEvent* e, //
	ruis::button_action action,
	ruis::mouse_button button,
	app_window& w
)
{
	auto& natwin = w.ruis_native_window.get();

	NSPoint win_pos = [e locationInWindow];
	using std::round;
	auto pos = ruis::vec2(win_pos.x, win_pos.y);
	pos.y() = natwin.dims().y() - pos.y();
	pos *= natwin.get_scale();
	pos = round(pos);

	utki::logcat_debug("mouse down pos = ", pos, '\n');

	w.gui.send_mouse_button(
		action, //
		pos,
		button,
		0
	);
}

void handle_mouse_move(
	NSEvent* e, //
	app_window& w
)
{
	auto& natwin = w.ruis_native_window.get();

	NSPoint win_pos = [e locationInWindow];

	using std::round;
	auto pos = round(ruis::vec2(win_pos.x, win_pos.y));
	pos.y() = natwin.dims().y() - pos.y();
	pos *= natwin.get_scale();
	pos = round(pos);

	w.gui.send_mouse_move(
		pos, //
		0 // pointer id
	);
}

void handle_mouse_hover(
	bool is_hovered, //
	app_window& w
)
{
	if (!w.ruis_native_window.get().is_mouse_cursor_visible()) {
		if (is_hovered) {
			[NSCursor hide];
		} else {
			[NSCursor unhide];
		}
	}

	w.gui.send_mouse_hover(
		is_hovered, //
		0 // pointer id
	);
}

void handle_key_event(
	ruis::button_action action, //
	ruis::key key_code,
	app_window& w
)
{
	w.gui.send_key(
		action, //
		key_code
	);
}

void handle_character_input(
	NSEvent* e, //
	ruis::key key,
	app_window& w
)
{
	class macos_input_string_provider : public ruis::gui::input_string_provider
	{
		const NSString* nsStr;

	public:
		macos_input_string_provider(const NSString* nsStr = nullptr) :
			nsStr(nsStr)
		{}

		std::u32string get() const override
		{
			if (!this->nsStr) {
				return std::u32string();
			}

			NSUInteger len = [this->nsStr length];

			std::u32string ret(len, 0);
			for (unsigned i = 0; i != len; ++i) {
				ret[i] = [this->nsStr characterAtIndex:i];
			}

			return ret;
		}
	};

	const void* nsstring = [e characters];

	w.gui.send_character_input(
		macos_input_string_provider(static_cast<const NSString*>(nsstring)), //
		key
	);
}
} // namespace

@implementation ruis_view

- (id)initWithFrame:(NSRect)rect
{
	self = [super initWithFrame:rect];
	if (!self) {
		return nil;
	}
	self->window = nullptr;

	self->ta = [[NSTrackingArea alloc] initWithRect:rect
											options:(NSTrackingActiveAlways | NSTrackingInVisibleRect |
													 NSTrackingMouseEnteredAndExited | NSTrackingMouseMoved)
											  owner:self
										   userInfo:nil];
	[self addTrackingArea:self->ta];
	return self;
}

- (void)dealloc
{
	[self->ta release];
	[super dealloc];
}

- (void)mouseDown:(NSEvent*)e
{
	if (!self->window) {
		return;
	}

	handle_mouse_button(e, ruis::button_action::press, ruis::mouse_button::left, *self->window);
}

- (void)mouseUp:(NSEvent*)e
{
	if (!self->window) {
		return;
	}

	handle_mouse_button(e, ruis::button_action::release, ruis::mouse_button::left, *self->window);
}

- (void)rightMouseDown:(NSEvent*)e
{
	if (!self->window) {
		return;
	}

	handle_mouse_button(e, ruis::button_action::press, ruis::mouse_button::right, *self->window);
}

- (void)rightMouseUp:(NSEvent*)e
{
	if (!self->window) {
		return;
	}

	handle_mouse_button(e, ruis::button_action::release, ruis::mouse_button::right, *self->window);
}

- (void)otherMouseDown:(NSEvent*)e
{
	if (!self->window) {
		return;
	}

	handle_mouse_button(e, ruis::button_action::press, ruis::mouse_button::middle, *self->window);
}

- (void)otherMouseUp:(NSEvent*)e
{
	if (!self->window) {
		return;
	}

	handle_mouse_button(e, ruis::button_action::release, ruis::mouse_button::middle, *self->window);
}

- (void)scrollWheel:(NSEvent*)e
{
	if (!self->window) {
		return;
	}

	if ([e hasPreciseScrollingDeltas] == NO) {
		ruis::mouse_button button;
		if ([e scrollingDeltaY] < 0) {
			button = ruis::mouse_button::wheel_down;
		} else if ([e scrollingDeltaY] > 0) {
			button = ruis::mouse_button::wheel_up;
		} else if ([e scrollingDeltaX] < 0) {
			button = ruis::mouse_button::wheel_left;
		} else if ([e scrollingDeltaX] > 0) {
			button = ruis::mouse_button::wheel_right;
		} else {
			return;
		}

		handle_mouse_button(e, ruis::button_action::press, button, *self->window);
		handle_mouse_button(e, ruis::button_action::release, button, *self->window);
	}
}

- (void)mouseMoved:(NSEvent*)e
{
	if (!self->window) {
		return;
	}

	handle_mouse_move(e, *self->window);
}

- (void)mouseDragged:(NSEvent*)e
{
	[self mouseMoved:e];
}

- (void)rightMouseDragged:(NSEvent*)e
{
	[self mouseMoved:e];
}

- (void)otherMouseDragged:(NSEvent*)e
{
	[self mouseMoved:e];
}

- (void)mouseEntered:(NSEvent*)e
{
	[[self window] setAcceptsMouseMovedEvents:YES];

	if (!self->window) {
		return;
	}

	handle_mouse_hover(true, *self->window);
}

- (void)mouseExited:(NSEvent*)e
{
	[[self window] setAcceptsMouseMovedEvents:NO];

	if (!self->window) {
		return;
	}

	handle_mouse_hover(false, *self->window);
}

- (void)keyDown:(NSEvent*)e
{
	if (!self->window) {
		return;
	}

	std::uint8_t kc = [e keyCode];
	ruis::key key = key_code_map[kc];

	if ([e isARepeat] == YES) {
		handle_character_input(e, key, *self->window);
		return;
	}

	handle_key_event(ruis::button_action::press, key, *self->window);
	handle_character_input(e, key, *self->window);
}

- (void)keyUp:(NSEvent*)e
{
	if (!self->window) {
		return;
	}

	std::uint8_t kc = [e keyCode];
	ruis::key key = key_code_map[kc];

	handle_key_event(ruis::button_action::release, key, *self->window);
}

@end

@implementation CocoaWindow

- (id)initWithContentRect:(NSRect)contentRect
				styleMask:(NSUInteger)windowStyle
				  backing:(NSBackingStoreType)bufferingType
					defer:(BOOL)deferCreation
				viewClass:(Class)viewClass
{
	self = [super initWithContentRect:contentRect styleMask:windowStyle backing:bufferingType defer:deferCreation];
	if (!self) {
		return nil;
	}

	[self setLevel:NSNormalWindowLevel];

	self->view = [[viewClass alloc] initWithFrame:[self frameRectForContentRect:contentRect]];
	[self setContentView:self->view];

	[self init_stuff];

	[self setShowsResizeIndicator:YES];
	[self setMinSize:NSMakeSize(0, 0)];
	[self setMaxSize:NSMakeSize(1000000000, 1000000000)];
	[self setIgnoresMouseEvents:NO];

	return self;
}

- (void)init_stuff
{
	[self makeFirstResponder:self->view];
	// windowDidResize: and windowDidChangeScreen: are NSWindowDelegate methods:
	// AppKit calls them as soon as the delegate is set, so there is no need to
	// register for these notifications manually. Doing so would accumulate
	// duplicate observers, as init_stuff is also called on every fullscreen toggle.
	[self setDelegate:self];
	[self makeKeyWindow];
	[self makeMainWindow];
}

- (void)dealloc
{
	[self->view release];
	[super dealloc];
}

- (void)windowDidResize:(NSNotification*)n
{
	auto* w = self->view->window;

	if (!w) {
		return;
	}

	NSWindow* nsw = [n object];
	NSRect frame = [nsw frame];
	NSRect rect = [nsw contentRectForFrameRect:frame];

	ruis::vec2 new_win_dims(rect.size.width, rect.size.height);

	w->resize(new_win_dims);
}

- (void)windowDidMiniaturize:(NSNotification*)n
{
	auto* w = self->view->window;

	if (!w) {
		return;
	}

	// all the macos native windows derive from cocoa_window, so the downcast is safe;
	// notify_minimized() updates the state without re-miniaturizing the window
	static_cast<cocoa_window&>(w->ruis_native_window.get()).notify_minimized(true);
}

- (void)windowDidDeminiaturize:(NSNotification*)n
{
	auto* w = self->view->window;

	if (!w) {
		return;
	}

	static_cast<cocoa_window&>(w->ruis_native_window.get()).notify_minimized(false);
}

- (void)windowDidChangeScreen:(NSNotification*)n
{
	auto* w = self->view->window;

	if (!w) {
		return;
	}

	// Recalculate viewport with new scale factor
	NSWindow* nsw = [n object];
	NSRect frame = [nsw frame];
	NSRect rect = [nsw contentRectForFrameRect:frame];

	ruis::vec2 new_win_dims(rect.size.width, rect.size.height);

	w->resize(new_win_dims);
}

- (NSSize)windowWillResize:(NSWindow*)sender toSize:(NSSize)frameSize
{
	return frameSize;
}

- (BOOL)windowShouldClose:(id)sender
{
	auto* w = self->view->window;

	if (!w) {
		return NO;
	}

	auto& natwin = w->ruis_native_window.get();

	if (natwin.close_handler) {
		natwin.close_handler();
	}

	return NO;
}

- (BOOL)canBecomeKeyWindow
{
	return YES;
}

- (BOOL)canBecomeMainWindow
{
	return YES;
}

- (BOOL)acceptsFirstResponder
{
	return YES;
}

@end

namespace {
cocoa_window_wrapper::cocoa_window_wrapper(
	const ruisapp::window_parameters& window_params, //
	Class viewClass, //
	bool visible
) :
	window([&]() {
		auto w =
			[[CocoaWindow alloc] initWithContentRect:NSMakeRect(
														 0, //
														 0,
														 window_params.dims.x(),
														 window_params.dims.y()
													 )
										   styleMask:(NSWindowStyleMaskResizable | NSWindowStyleMaskMiniaturizable |
													  NSWindowStyleMaskClosable | NSWindowStyleMaskTitled)
											 backing:NSBackingStoreBuffered
											   defer:NO
										   viewClass:viewClass];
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

cocoa_window_wrapper::~cocoa_window_wrapper()
{
	// after releasing the cocoa window object, it still can be referenced from somewhere else,
	// so to prevent forwarding input events to a destroyed ruisapp window, set the pointer to nullptr
	this->window->view->window = nullptr;

	// Remove window from screen
	[this->window orderOut:nil];

	[this->window release];
}

cocoa_window::cocoa_window(
	const ruisapp::window_parameters& window_params, //
	Class viewClass, //
	bool visible
) :
	win(window_params, //
		viewClass, //
		visible),
	cur_win_dims(window_params.dims.to<ruis::real>())
{}

void cocoa_window::set_app_window(app_window* w)
{
	utki::assert(!this->win.window->view->window, SL);
	this->win.window->view->window = w;
}

r4::vector2<unsigned> cocoa_window::get_dims() const noexcept
{
	auto scale = this->get_scale();
	using std::round;
	return {
		uint(round(this->cur_win_dims.x() * scale)), //
		uint(round(this->cur_win_dims.y() * scale))
	};
}

ruis::real cocoa_window::get_scale() const noexcept
{
	NSScreen* screen = [this->win.window screen];
	return ruis::real([screen backingScaleFactor]);
}

ruis::real cocoa_window::get_dpi() const noexcept
{
	NSScreen* screen = [NSScreen mainScreen];
	NSDictionary* description = [screen deviceDescription];
	NSSize display_pixel_size = [[description objectForKey:NSDeviceSize] sizeValue];
	CGSize display_physical_size = CGDisplayScreenSize([[description objectForKey:@"NSScreenNumber"] unsignedIntValue]);

	ruis::real value = ruis::real(
		((display_pixel_size.width * 10.0f / display_physical_size.width) +
		 (display_pixel_size.height * 10.0f / display_physical_size.height)) /
		2.0f
	);
	value *= 2.54f;
	return value;
}

void cocoa_window::set_mouse_cursor_visible(bool visible)
{
	if (visible) {
		[NSCursor unhide];
	} else {
		[NSCursor hide];
	}
	this->mouse_cursor_currently_visible = visible;
}

void cocoa_window::set_minimized(bool minimized) noexcept
{
	if (minimized) {
		[this->win.window miniaturize:nil];
	} else {
		[this->win.window deminiaturize:nil];
	}

	// updates is_minimized_v in the base class
	this->ruis::render::native_window::set_minimized(minimized);
}

void cocoa_window::set_maximized(bool maximized) noexcept
{
	if (maximized) {
		if ([this->win.window isZoomed] == NO) {
			// save the window frame to restore it on unmaximize (AppKit provides no way to
			// un-zoom a window directly)
			NSRect rect = [this->win.window frame];
			this->before_maximized_window_rect.p.x() = rect.origin.x;
			this->before_maximized_window_rect.p.y() = rect.origin.y;
			this->before_maximized_window_rect.d.x() = rect.size.width;
			this->before_maximized_window_rect.d.y() = rect.size.height;

			// zooms the window to the standard frame (the same action the maximize button performs)
			[this->win.window zoom:nil];
		}
	} else {
		if ([this->win.window isZoomed] == YES) {
			NSRect rect;
			rect.origin.x = this->before_maximized_window_rect.p.x();
			rect.origin.y = this->before_maximized_window_rect.p.y();
			rect.size.width = this->before_maximized_window_rect.d.x();
			rect.size.height = this->before_maximized_window_rect.d.y();

			[this->win.window setFrame:rect display:YES animate:NO];
		}
	}

	// updates is_maximized_v in the base class
	this->ruis::render::native_window::set_maximized(maximized);
}

void cocoa_window::set_dims(const r4::vector2<unsigned> dims) const noexcept
{
	// the requested dims are in physical pixels (see get_dims()), so convert them to points
	auto scale = this->get_scale();

	[this->win.window setContentSize:NSMakeSize(
										 ruis::real(dims.x()) / scale, //
										 ruis::real(dims.y()) / scale
									 )];
}

void cocoa_window::set_fullscreen_internal(bool enable)
{
	if (enable) {
		// save old window size
		NSRect rect = [this->win.window frame];
		this->before_fullscreen_window_rect.p.x() = rect.origin.x;
		this->before_fullscreen_window_rect.p.y() = rect.origin.y;
		this->before_fullscreen_window_rect.d.x() = rect.size.width;
		this->before_fullscreen_window_rect.d.y() = rect.size.height;

		[this->win.window
			setStyleMask:([this->win.window styleMask] & (~(NSWindowStyleMaskTitled | NSWindowStyleMaskResizable)))];

		[this->win.window //
			setFrame:[[NSScreen mainScreen] frame]
			 display:YES
			 animate:NO];
		[this->win.window setLevel:NSScreenSaverWindowLevel];
	} else {
		[this->win.window
			setStyleMask:([this->win.window styleMask] | NSWindowStyleMaskTitled | NSWindowStyleMaskResizable)];

		NSRect oldFrame;
		oldFrame.origin.x = this->before_fullscreen_window_rect.p.x();
		oldFrame.origin.y = this->before_fullscreen_window_rect.p.y();
		oldFrame.size.width = this->before_fullscreen_window_rect.d.x();
		oldFrame.size.height = this->before_fullscreen_window_rect.d.y();

		[this->win.window //
			setFrame:oldFrame
			 display:YES
			 animate:NO];
		[this->win.window setLevel:NSNormalWindowLevel];
	}

	[this->win.window init_stuff];
}

void cocoa_window::resize(const ruis::vec2& dims)
{
	this->cur_win_dims = dims;
}
} // namespace