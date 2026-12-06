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

// Vulkan-specific content view. All input event handling is inherited from
// ruis_view; this only adds the CAMetalLayer used for rendering. The Vulkan
// surface is created from this layer by the glue (VK_EXT_metal_surface) and the
// renderer presents the swapchain into it via MoltenVK, which configures the
// layer (device, pixel format, drawable size) when the swapchain is created.
//
// Unlike the Metal backend, vsync is not controlled via the layer's
// displaySyncEnabled property: the renderer selects the swapchain present mode
// according to the vsync state and MoltenVK configures the layer (including
// displaySyncEnabled) when (re)creating the swapchain, so there is no need to
// override set_vsync_enabled_internal().
@interface VulkanView : ruis_view {
@public
	CAMetalLayer* metalLayer;
}

- (id)initWithFrame:(NSRect)rect;

@end

namespace {
class native_window : public cocoa_window
{
public:
	native_window(
		const utki::version_duplet& gl_version, //
		const ruisapp::window_parameters& window_params
	);

	CAMetalLayer* current_metal_layer() const noexcept
	{
		auto* view = this->win.window != nil ? this->win.window->view : nil;
		return view != nil ? static_cast<VulkanView*>(view)->metalLayer : nil;
	}

	void bind_rendering_context() override
	{
		// Vulkan has no global "current context": nothing to bind
	}

	void swap_frame_buffers() override
	{
		// The Vulkan renderer presents the swapchain into the CAMetalLayer
		// itself (via MoltenVK); the window has no own swap to perform.
	}

	void resize(const ruis::vec2& dims) override;
};
} // namespace