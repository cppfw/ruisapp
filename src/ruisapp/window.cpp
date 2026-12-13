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

#include "window.hpp"

using namespace ruisapp;

window::window(utki::shared_ref<ruis::context> ruis_context) :
	gui(std::move(ruis_context))
{}

void window::render()
{
	// Render only if needed: when the GUI tree has changed (the GUI's dirty flag is set).
	// A pending re-layout implies the dirty flag as well. Otherwise the framebuffer is left
	// untouched and keeps the previously rendered frame, so it must not be cleared.
	this->dirty = this->gui.is_dirty();

	if (!this->dirty) {
		return;
	}

	this->gui.context.get().ren().ctx().apply([this]() {
		this->gui.context.get().ren().ctx().clear_framebuffer_color();

		// no clear of depth and stencil buffers, it will be done by individual widgets if needed

		this->gui.render(this->gui.context.get().ren().ctx().initial_matrix);
	});
}

void window::swap_frame_buffers()
{
	if (!this->dirty) {
		// render() did not render anything, so there is nothing to present
		return;
	}

	this->dirty = false;

	auto& ctx = this->gui.context.get().ren().ctx();

	// apply() binds the window's rendering context, as some graphics APIs
	// (e.g. OpenGL) require the context to be current for the buffer swap.
	ctx.apply([&ctx]() {
		ctx.swap_frame_buffers();
	});
}

ruis::sides<ruis::styled<ruis::length>> window::get_insets()
{
	// No system decorations overlap the window on this platform.
	return {};
}
