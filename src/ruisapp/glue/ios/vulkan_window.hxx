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

#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>
#import <UIKit/UIKit.h>

#ifdef assert
#	undef assert
#endif

#include <ruis/render/native_window.hpp>

namespace {
class app_window;
} // namespace

// Vulkan-specific view. All input event handling is implemented here (the same
// way as in the Metal view); this view only adds the CAMetalLayer used for
// rendering. The Vulkan surface is created from this layer by the glue
// (VK_EXT_metal_surface) and the renderer presents the swapchain into it via
// MoltenVK, which configures the layer (device, pixel format, drawable size)
// when the swapchain is created.
@interface VulkanView : UIView {
@public
	CAMetalLayer* metalLayer;
}

- (id)initWithFrame:(CGRect)frame;
@end

// The view controller drives the render loop with a CADisplayLink and forwards
// the touch events to the ruis GUI, exactly like the Metal one.
@interface RuisappVulkanViewController : UIViewController {
@public
	CAMetalLayer* metalLayer;
	app_window* window;
	CADisplayLink* displayLink;
}

- (id)init;
- (void)update;
@end

namespace {
class native_window : public ruis::render::native_window
{
	struct ios_vulkan_view_controller_wrapper {
		RuisappVulkanViewController* const view_controller;

		ios_vulkan_view_controller_wrapper();

		ios_vulkan_view_controller_wrapper(const ios_vulkan_view_controller_wrapper&) = delete;
		ios_vulkan_view_controller_wrapper& operator=(const ios_vulkan_view_controller_wrapper&) = delete;

		ios_vulkan_view_controller_wrapper(ios_vulkan_view_controller_wrapper&&) = delete;
		ios_vulkan_view_controller_wrapper& operator=(ios_vulkan_view_controller_wrapper&&) = delete;

		~ios_vulkan_view_controller_wrapper();
	} ios_view_controller;

	struct ios_window_wrapper {
		UIWindow* const window;

		ios_window_wrapper(ios_vulkan_view_controller_wrapper& ios_view_controller);

		ios_window_wrapper(const ios_window_wrapper&) = delete;
		ios_window_wrapper& operator=(const ios_window_wrapper&) = delete;

		ios_window_wrapper(ios_window_wrapper&&) = delete;
		ios_window_wrapper& operator=(ios_window_wrapper&&) = delete;

		~ios_window_wrapper();
	} ios_window;

public:
	native_window(
		const utki::version_duplet& gl_version, //
		ruisapp::window_parameters window_params
	);

	void set_app_window(app_window* w);

	void swap_frame_buffers() override;

	void bind_rendering_context() override;

	void set_fullscreen_internal(bool enable) override;

	r4::vector2<unsigned> get_dims() const noexcept override;

	ruis::rect get_content_rect() const;

	CAMetalLayer* current_metal_layer() const noexcept
	{
		return this->ios_view_controller.view_controller->metalLayer;
	}
};
} // namespace