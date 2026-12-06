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

#include "metal_window.hxx"

@implementation MetalView

- (id)initWithFrame:(NSRect)rect
{
	self = [super initWithFrame:rect];
	if (!self) {
		return nil;
	}

	// Replace the default view layer with a CAMetalLayer used for rendering.
	self->metalLayer = [CAMetalLayer layer];
	self->metalLayer.contentsScale = NSApp.mainWindow.backingScaleFactor;
	self.layer = self->metalLayer;

	return self;
}

- (void)dealloc
{
	// The view layer is owned by the view; nothing to release.
	[super dealloc];
}

@end

namespace {
native_window::native_window(
	const utki::version_duplet& gl_version, //
	const ruisapp::window_parameters& window_params
) :
	cocoa_window(
		window_params, //
		[MetalView class] //
	)
{
	// Take the Metal layer directly from the content view.
	// Frame/contentsScale are set in resize(); the window did not resize yet.
	this->resize(window_params.dims.to<ruis::real>());
}

void native_window::resize(const ruis::vec2& dims)
{
	cocoa_window::resize(dims);

	// Update the Metal layer to match the current content rect.
	if (auto* layer = this->current_metal_layer()) {
		NSWindow* nsw = this->win.window;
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
} // namespace