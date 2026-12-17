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

#include <optional>

#include <ruis/render/native_window.hpp>

#include "display.hxx"
#include "wayland_egl_window.hxx"
#include "wayland_surface.hxx"
#include "xdg_surface.hxx"
#include "xdg_toplevel.hxx"

namespace {
// Base class for the Wayland native window. Contains the common Wayland
// surface, xdg-toplevel, and cursor handling. The graphics-specific code
// (EGL or Vulkan) is in the derived leaf classes.
class wayland_window : public ruis::render::native_window
{
protected:
	const utki::shared_ref<display_wrapper> display;
	wayland_surface_wrapper wayland_surface;
	// xdg_surface and xdg_toplevel are only created for windows that should be mapped on the
	// screen, i.e. for windows created with visible == true. Wayland has no protocol request
	// to hide a window from the taskbar while keeping it mapped (unlike X11's
	// _NET_WM_STATE_SKIP_TASKBAR), so a window that must not show up in the taskbar
	// (e.g. the offscreen factory context window, see ruisapp#81) is not mapped at all:
	// no xdg_surface/xdg_toplevel is created and the surface is never committed, so the
	// compositor never sees the window.
	std::optional<xdg_surface_wrapper> xdg_surface;
	std::optional<xdg_toplevel_wrapper> xdg_toplevel;
	wayland_egl_window_wrapper wayland_egl_window;
	wayland_surface_wrapper::scale_and_dpi scale_and_dpi;
	ruis::mouse_cursor cur_mouse_cursor = ruis::mouse_cursor::arrow;
	bool mouse_cursor_visible = true;

public:
	// keep track of current window dimensions for restoring them after fullscreen mode
	r4::vector2<uint32_t> cur_window_dims;

	// save window dimentions before makeing it fullscreen to restore the dimentsions
	// when window is made non-fullscreen again
	r4::vector2<uint32_t> pre_fullscreen_win_dims = this->cur_window_dims;

	using window_id_type = const wl_surface*;

	const unsigned sequence_number = []() {
		static unsigned next_sequence_number = 0;
		auto ret = next_sequence_number;
		++next_sequence_number;
		return ret;
	}();

	wayland_window(
		utki::shared_ref<display_wrapper> display,
		const ruisapp::window_parameters& window_params,
		bool visible
	) :
		display(std::move(display)),
		wayland_surface(this->display.get().wayland_compositor),
		xdg_surface([&]() -> std::optional<xdg_surface_wrapper> {
			if (!visible) {
				return std::nullopt;
			}
			// NOTE: the wrappers are neither copyable nor movable, so they must be constructed
			// in place via the std::in_place std::optional constructor, not returned by value.
			return std::optional<xdg_surface_wrapper>(
				std::in_place, //
				this->wayland_surface, //
				this->display.get().xdg_wm_base
			);
		}()),
		xdg_toplevel([&]() -> std::optional<xdg_toplevel_wrapper> {
			if (!this->xdg_surface.has_value()) {
				return std::nullopt;
			}
			return std::optional<xdg_toplevel_wrapper>(
				std::in_place, //
				this->wayland_surface, //
				*this->xdg_surface,
				window_params
			);
		}()),
		wayland_egl_window(
			this->wayland_surface, //
			window_params.dims
		),
		cur_window_dims(window_params.dims)
	{
		utki::log_debug([](auto& o) {
			o << "wayland_window constructed" << std::endl;
		});
	}

	/**
	 * @brief Check whether the window is mapped on the screen.
	 *
	 * The window is not mapped if it was created with visible == false, in which case no
	 * xdg_surface/xdg_toplevel is created and the surface is never committed, so the
	 * compositor never sees the window (see ruisapp#81).
	 */
	bool is_mapped() const noexcept
	{
		return this->xdg_toplevel.has_value();
	}

	void resize(const r4::vector2<uint32_t>& dims);

	ruis::real get_scale() const noexcept
	{
		return ruis::real(this->scale_and_dpi.scale);
	}

	ruis::real get_dpi() const noexcept
	{
		return this->scale_and_dpi.dpi;
	}

	window_id_type get_id() const noexcept
	{
		return this->wayland_surface.surface;
	}

	// get the raw wl_surface pointer for Vulkan surface creation
	wl_surface* get_wl_surface() const noexcept
	{
		return this->wayland_surface.surface;
	}

	// get the raw wl_display pointer for Vulkan surface creation
	wl_display* get_wl_display() const noexcept
	{
		return this->display.get().wayland_display.display;
	}

	r4::vector2<unsigned> get_dims() const noexcept override
	{
		return this->cur_window_dims * this->scale_and_dpi.scale;
	}

	/**
	 * @brief Adjust the window dimensions reported by the compositor if they appear to be in physical pixels.
	 *
	 * Normally, the compositor reports window dimensions in logical pixels, and the window buffer
	 * dimensions are computed by multiplying them by the output scale factor.
	 *
	 * However, some compositors (e.g. mutter) have a bug where they report window dimensions in
	 * physical pixels instead of logical ones in certain situations (e.g. right after the window is
	 * restored from the minimized state). This happens because mutter assigns the window to
	 * another monitor when restoring the window (see ruisapp#71), and the scale on that
	 * other monitor can be 1 instead of the scale of the previous monitor (e.g. 2), so
	 * mutter computes and reports the window dimensions using the wrong scale factor.
	 * This can be detected when the reported dimensions are exactly equal to the current logical
	 * window dimensions multiplied by the output scale factor.
	 * In such case, the reported dimensions are divided by the scale factor, so that they are used
	 * as is, i.e. the window buffer will end up having exactly the reported dimensions.
	 *
	 * @param compositor_dims - window dimensions reported by the compositor.
	 * @return window dimensions in logical pixels to be used for the window resize.
	 */
	r4::vector2<uint32_t> adjust_compositor_dims(r4::vector2<uint32_t> compositor_dims)
	{
		auto scale = this->wayland_surface //
						 .find_scale_and_dpi(this->display.get().wayland_registry.outputs) //
						 .scale;

		if (scale > 1 && //
			compositor_dims.x() == this->cur_window_dims.x() * scale && //
			compositor_dims.y() == this->cur_window_dims.y() * scale)
		{
			utki::logcat_debug(
				"wayland_window::adjust_compositor_dims(): the compositor reported the window dimensions in physical pixels: ",
				compositor_dims, //
				"; using them as is",
				'\n'
			);

			return {
				compositor_dims.x() / scale, //
				compositor_dims.y() / scale
			};
		}

		return compositor_dims;
	}

	void set_fullscreen_internal(bool enable) override
	{
		if (!this->xdg_toplevel.has_value()) {
			// the window is not mapped (visible == false), so there is no toplevel to set fullscreen on
			return;
		}

		if (enable) {
			this->pre_fullscreen_win_dims = this->cur_window_dims;
			utki::log_debug([&](auto& o) {
				o << " old win dims = " << std::dec << this->pre_fullscreen_win_dims << std::endl;
			});
			xdg_toplevel_set_fullscreen(
				this->xdg_toplevel->toplevel, //
				nullptr // output
			);
		} else {
			xdg_toplevel_unset_fullscreen(this->xdg_toplevel->toplevel);
		}
	}

	void set_maximized(bool maximized) noexcept override
	{
		if (!this->xdg_toplevel.has_value() || !this->xdg_toplevel->can_maximize) {
			// either the window is not mapped (visible == false, see ruisapp#81), so there is no
			// toplevel to set the state on, or the compositor did not advertise the maximize
			// capability via the wm_capabilities event, so it would ignore the set_maximized request
			if (this->xdg_toplevel.has_value()) {
				utki::logcat_debug("wayland_window::set_maximized(): the compositor does not support maximizing", '\n');
			}
			return;
		}

		// updates is_maximized_v in the base class; the compositor confirms the state change
		// in the configure event, which is picked up by notify_maximized()
		this->ruis::render::native_window::set_maximized(maximized);

		if (maximized) {
			xdg_toplevel_set_maximized(this->xdg_toplevel->toplevel);
		} else {
			xdg_toplevel_unset_maximized(this->xdg_toplevel->toplevel);
		}
	}

	void set_minimized(bool minimized) noexcept override
	{
		if (!minimized) {
			// xdg-shell has no protocol request to un-minimize a window, so the window can only be
			// restored by the user (e.g. via the desktop environment's taskbar). Therefore the state
			// is not updated here - it should remain minimized until the window is actually restored;
			// when the window is restored, its surface enters an output again, at which point
			// notify_surface_entered() updates the state.
			utki::logcat_debug("wayland_window::set_minimized(): xdg-shell has no way to un-minimize the window", '\n');
			return;
		}

		if (!this->xdg_toplevel.has_value() || !this->xdg_toplevel->can_minimize) {
			// the compositor did not advertise the minimize capability via the wm_capabilities event,
			// so it would ignore the set_minimized request
			utki::logcat_debug("wayland_window::set_minimized(): the compositor does not support minimizing", '\n');
			return;
		}

		// updates is_minimized_v in the base class
		this->ruis::render::native_window::set_minimized(true);

		xdg_toplevel_set_minimized(this->xdg_toplevel->toplevel);
	}

	/**
	 * @brief Notify that the window's surface has entered an output.
	 *
	 * xdg-shell does not notify the client when a minimized window is un-minimized (restored)
	 * by the user, so entering an output is used as the signal that the window has been restored,
	 * and the minimized state is updated accordingly.
	 */
	void notify_surface_entered() noexcept
	{
		if (this->is_minimized()) {
			// qualified call to the base class to update the state without going through the
			// set_minimized() override, which ignores un-minimize requests (see above)
			this->ruis::render::native_window::set_minimized(false);
		}
	}

	void update_mouse_cursor()
	{
		auto& wayland_pointer = this->display.get().wayland_seat.wayland_pointer;

		if (this->mouse_cursor_visible) {
			wayland_pointer.set_cursor(this->cur_mouse_cursor);
		} else {
			wayland_pointer.set_cursor(ruis::mouse_cursor::none);
		}
	}

	void set_mouse_cursor_visible(bool visible) override
	{
		this->mouse_cursor_visible = visible;
		this->update_mouse_cursor();
	}

	void set_mouse_cursor(ruis::mouse_cursor cursor) override
	{
		this->cur_mouse_cursor = cursor;
		this->update_mouse_cursor();
	}

	wl_callback* make_frame_callback()
	{
		return wl_surface_frame(this->wayland_surface.surface);
	}

	void mark_dirty()
	{
		this->wayland_surface.damage(this->cur_window_dims.to<int32_t>());
	}
};
} // namespace
