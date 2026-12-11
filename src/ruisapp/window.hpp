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

#include <functional>

#include <r4/vector.hpp>
#include <ruis/gui.hpp>
#include <ruis/style/styled.hpp>
#include <ruis/util/length.hpp>
#include <ruis/util/sides.hpp>
#include <utki/flags.hpp>

namespace ruisapp {

/**
 * @brief Widnow orientation policy.
 */
enum class orientation {
	/**
	 * @brief Switch orientation when screen orientation changes.
	 */
	dynamic,

	/**
	 * @brief Stay always in landscape orientation.
	 */
	landscape,

	/**
	 * @brief Stay always in portrait orientation.
	 */
	portrait,

	enum_size
};

/**
 * @brief Graphics buffer kind.
 * Color buffer is always present, so no enum entry for color buffer is needed.
 */
enum class buffer {
	depth,
	stencil,

	enum_size
};

/**
 * @brief Desired window parameters.
 */
struct window_parameters {
	constexpr const static auto default_window_width = 300;
	constexpr const static auto default_window_height = 150;

	/**
	 * @brief Desired dimensions of the window
	 */
	r4::vector2<unsigned> dims = {default_window_width, default_window_height};

	/**
	 * @brief Window title.
	 */
	std::string title = "ruisapp";

	/**
	 * @brief Monitor index to place the window on.
	 * Index of the monitor to initially place the window on.
	 * The indexing starts from 1.
	 * Value of 0 means to pick monitor automatically.
	 * If the index exceeds the number of monitors the system actually has then
	 * the window is placed to a monitor picked automatically as if the index was 0.
	 */
	unsigned monitor = 0;

	/**
	 * @brief Orientation policy.
	 */
	ruisapp::orientation orientation = ruisapp::orientation::dynamic;

	/**
	 * @brief Indicates that the window should be created initially fullscreen.
	 */
	// TODO: implement support for all backends (done: wayland, android, ios)
	bool fullscreen = false;

	/**
	 * @brief Indicates that the window is added to the taskbar.
	 */
	bool taskbar = true;

	/**
	 * @brief Flags describing desired buffers for rendering context.
	 * Color buffer is always there implicitly.
	 */
	utki::flags<ruisapp::buffer> buffers = false;

	/**
	 * @brief Style provider to use for the window.
	 * If nullptr the ruisapp will use default style provider for the new window.
	 * The style provider should use the same resource_loader as all the other windows,
	 * otherwise it is an error. If no other windows exist yet, then this parameter must
	 * be nullptr.
	 */
	std::shared_ptr<ruis::style_provider> style_provider;
};

class window
{
public:
	ruis::gui gui;

	window(utki::shared_ref<ruis::context> ruis_context);

	window(const window&) = delete;
	window& operator=(const window&) = delete;

	window(window&&) = delete;
	window& operator=(window&&) = delete;

	virtual ~window() = default;

	/**
	 * @brief Render the GUI content into the window's frame buffer without swapping the buffers.
	 *
	 * Only submits the rendering commands to the graphics API, the rendering may still be
	 * in progress on the GPU when this method returns.
	 * This can be used by the platform glue code to start the rendering of all the windows
	 * early and swap the buffers of all the windows later, e.g. when the compositor signals
	 * that it is a good time to present the frames.
	 *
	 * The rendering is performed only if needed: when the GUI tree has changed (the root
	 * widget's dirty flag is set) or a re-layout is needed. Otherwise nothing is rendered
	 * and the frame buffer keeps the previously rendered frame.
	 *
	 * Note that the frame buffers are not swapped by this method, use swap_frame_buffers()
	 * for that. Use is_frame_rendered() after this method to check whether the frame buffer
	 * has been actually rendered into, so that the caller can skip the buffer swap when
	 * there is nothing to present.
	 */
	void render();

	/**
	 * @brief Check whether the window's frame buffer has been rendered into.
	 *
	 * The flag is set by render() when it actually performs the rendering and cleared
	 * at the beginning of render() before the check. It lets the platform glue code skip
	 * the frame buffer swap when the previous render() call did not render anything
	 * (the GUI was not dirty), so no new frame needs to be presented.
	 */
	bool is_frame_rendered() const noexcept
	{
		return this->frame_rendered;
	}

	/**
	 * @brief Swap the frame buffers of the window.
	 *
	 * Binds the window's rendering context if needed and swaps the buffers.
	 * Note that on some platforms (e.g. Linux/X11 with VSYNC enabled) this call may block
	 * until the next vertical blank.
	 */
	void swap_frame_buffers();

	/**
	 * @brief Get the content insets of the window.
	 *
	 * Per side (left / top / right / bottom), how far the *minimal visible content
	 * rectangle* is inset from the window edges. The content rectangle is the
	 * region of the window within which the application's content is not covered by
	 * the system decorations (e.g. the status bar and the navigation bar on Android)
	 * or by the input method editor (on-screen keyboard). On each side the returned
	 * value is the biggest of the system-bar inset and the keyboard inset, so applying
	 * these as padding keeps the content out of the whole region that is not visible.
	 *
	 * On Android, when the window draws edge-to-edge behind the translucent system
	 * bars, the system-bar component is the bar size; when the window does not extend
	 * behind the bars, and on desktop platforms, it is zero. The keyboard component is
	 * the on-screen keyboard size when it is shown (zero otherwise); in edge-to-edge
	 * mode the window is not resized when the keyboard is shown, so it is observed via
	 * a WindowInsets listener on the Java side rather than from the content rectangle.
	 *
	 * The returned values are live where supported: on Android they reference values
	 * owned by ruisapp that are refreshed as the window is resized or the keyboard is
	 * shown/hidden, so a widget that uses them (e.g. a padding) picks up changes on
	 * the next layout pass without re-querying.
	 *
	 * @return the current content insets, in pixels.
	 */
	virtual ruis::sides<ruis::styled<ruis::length>> get_insets();

private:
	/**
	 * @brief Set by render() when it actually renders into the frame buffer.
	 */
	bool frame_rendered = false;
};

} // namespace ruisapp
