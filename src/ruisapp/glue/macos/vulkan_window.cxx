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

#include "vulkan_window.hxx"

@implementation VulkanView

- (id)initWithFrame:(NSRect)rect
{
	self = [super initWithFrame:rect];
	if (!self) {
		return nil;
	}

	// Replace the default view layer with a CAMetalLayer used for rendering.
	// The glue creates the Vulkan surface from this layer (VK_EXT_metal_surface)
	// and MoltenVK configures the layer (device, pixel format, drawable size,
	// displaySyncEnabled) when the swapchain is created.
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
		[VulkanView class] //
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

		// The Vulkan swapchain extent is taken from the surface, whose current
		// extent equals the CAMetalLayer's drawableSize (MoltenVK), so the
		// drawable size must track the window size: otherwise the renderer keeps
		// presenting with the old extent and the content gets
		// stretched/squeezed to fit the new window size on resize. MoltenVK also
		// updates the drawableSize when (re)creating the swapchain, to the same
		// value. drawableSize is in pixels, hence the content size (in points)
		// is multiplied by the layer's contentsScale.
		layer.drawableSize = NSMakeSize(
			dims.x() * layer.contentsScale, //
			dims.y() * layer.contentsScale
		);
	}
}
} // namespace