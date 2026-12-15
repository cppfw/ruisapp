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

#include <atomic>
#include <functional>

#include <utki/destructable.hpp>

#include "../../application.hpp"

#include "cocoa.hxx"
#ifdef RUISAPP_RENDER_METAL
#	include "metal_window.hxx"
#elif defined(RUISAPP_RENDER_OPENGL)
#	include "opengl_window.hxx"
#elif defined(RUISAPP_RENDER_VULKAN)
#	include "vulkan_window.hxx"
#else
#	error "Unknown graphics API"
#endif

#ifdef RUISAPP_RENDER_VULKAN
#	include <ruis/render/vulkan/device.hpp>
#	include <ruis/render/vulkan/factory.hpp>
#endif

namespace {
class app_window : public ruisapp::window
{
public:
	const utki::shared_ref<native_window> ruis_native_window;

	app_window(
		utki::shared_ref<ruis::context> ruis_context, //
		utki::shared_ref<native_window> ruis_native_window
	);

	void resize(const ruis::vec2& dims);
};
} // namespace

namespace {
class application_glue : public utki::destructable
{
	const utki::version_duplet gl_version;

#ifdef RUISAPP_RENDER_OPENGL
	// the opengl backend shares a single GL context between all the windows, the context
	// is created by this (hidden) window and passed to the other windows
	const utki::shared_ref<native_window> shared_gl_context_native_window;
#endif
#ifdef RUISAPP_RENDER_VULKAN
	// The Vulkan device is shared between the factory (resource creation) and the windows
	// (surface creation). It must outlive all the surfaces/contexts of all the windows.
	const utki::shared_ref<ruis::render::vulkan::device> device;
	// the vulkan render context requires the concrete factory type (it accesses the
	// vulkan-specific pipeline resources), so the member is declared with the concrete
	// type for the vulkan variant; for the other variants the base type is used
	const utki::shared_ref<const ruis::render::vulkan::factory> render_factory;
#else
	const utki::shared_ref<const ruis::render::factory> render_factory;
#endif
	const utki::shared_ref<const ruis::render::factory::shaders> common_shaders;
	const utki::shared_ref<const ruis::render::renderer::objects> common_render_objects;
	const utki::shared_ref<ruis::resource_loader> ruis_resource_loader;

public:
	const utki::shared_ref<ruis::style_provider> ruis_style_provider;

private:
	// std::vector is used instead of std::set to preserve the order in which
	// the windows were created, so that application::get_windows() returns the
	// windows in a stable order.
	std::vector<utki::shared_ref<app_window>> windows;

public:
	std::atomic_bool quit_flag = false;

	const utki::shared_ref<ruis::updater> updater = utki::make_shared<ruis::updater>();

	std::vector<utki::shared_ref<app_window>> windows_to_destroy;

	const auto& get_windows() const noexcept
	{
		return this->windows;
	}

	struct macos_application_wrapper {
		const NSApplication* application;

		macos_application_wrapper() :
			application([NSApplication sharedApplication])
		{
			if (!this->application) {
				throw std::runtime_error("failed to create NSApplication instance");
			}

			// TODO: why is this needed?
			[this->application activateIgnoringOtherApps:YES];
		}

		macos_application_wrapper(const macos_application_wrapper&) = delete;
		macos_application_wrapper& operator=(const macos_application_wrapper&) = delete;

		macos_application_wrapper(macos_application_wrapper&&) = delete;
		macos_application_wrapper& operator=(macos_application_wrapper&&) = delete;

		~macos_application_wrapper()
		{
			[this->application release];
		}
	} macos_application;

	application_glue(const utki::version_duplet& gl_version);

	ruisapp::window& make_window(ruisapp::window_parameters window_params);
	void destroy_window(app_window& w);

	/**
	 * @brief Render the windows of the application in the main loop.
	 *
	 * Only the windows with a dirty GUI (see ruis::gui::is_dirty()) are rendered - the GUI
	 * components mark the GUI dirty when they change something that affects the rendering.
	 *
	 * All the dirty windows are rendered first and their buffers are swapped afterwards, so
	 * that the rendering of all the windows of one frame is submitted before any of them is
	 * presented. Cocoa provides no compositor frame-completion callback (unlike Wayland's
	 * frame callback and the X11 Present extension) that the glue could use to defer the
	 * swap, so the buffers are swapped here, synchronously, in the main loop; the
	 * vsync-enabled presentation of the backend paces the rendering with the display refresh
	 * rate.
	 */
	void render();

	// posts a procedure to be executed on the UI (main) thread
	void post_to_ui_thread(std::function<void()> procedure) noexcept;
};
} // namespace

namespace {
inline application_glue& get_glue(ruisapp::application& app)
{
	return static_cast<application_glue&>(app.pimpl.get());
}
} // namespace

namespace {
inline application_glue& get_glue()
{
	return get_glue(ruisapp::application::inst());
}
} // namespace
