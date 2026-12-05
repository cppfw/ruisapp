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

// Metal-specific content view. All input event handling is inherited from
// ruis_view; this only adds the CAMetalLayer used for rendering.
@interface MetalView : ruis_view {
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
		return view != nil ? static_cast<MetalView*>(view)->metalLayer : nil;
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

	void resize(const ruis::vec2& dims) override;
};
} // namespace