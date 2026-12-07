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

#include <atomic>
#include <map>

#include <fsif/native_file.hpp>
#include <nitki/queue.hpp>
#include <opros/wait_set.hpp>
#include <wayland-client-core.h>
#include <wayland-client-protocol.h>
#include <wayland-egl.h> // Wayland EGL MUST be included before EGL headers

#ifdef RUISAPP_RENDER_OPENGL
#	include <GL/glew.h>
#	include <ruis/render/opengl/context.hpp>
#	include <ruis/render/opengl/factory.hpp>

#elif defined(RUISAPP_RENDER_VULKAN)
#	include <vulkan/vulkan.h>
#	include <vulkan/vulkan_wayland.h>
#	include <ruis/render/vulkan/context.hpp>
#	include <ruis/render/vulkan/device.hpp>

#elif defined(RUISAPP_RENDER_OPENGLES)
#	include <EGL/egl.h>
#	include <GLES2/gl2.h>
#	include <ruis/render/opengles/context.hpp>
#	include <ruis/render/opengles/factory.hpp>

#else
#	error "Unknown graphics API"
#endif

#include "../../../application.hpp"
#include "../../unix_common.hxx"

#include "application.hxx"

// include implementations
#include "application.cxx" // NOLINT(bugprone-suspicious-include, "not suspicious")
#include "wayland_keyboard.cxx" // NOLINT(bugprone-suspicious-include, "not suspicious")
#include "wayland_output.cxx" // NOLINT(bugprone-suspicious-include, "not suspicious")
#include "wayland_pointer.cxx" // NOLINT(bugprone-suspicious-include, "not suspicious")
#include "wayland_registry.cxx" // NOLINT(bugprone-suspicious-include, "not suspicious")
#include "wayland_surface.cxx" // NOLINT(bugprone-suspicious-include, "not suspicious")
#include "wayland_touch.cxx" // NOLINT(bugprone-suspicious-include, "not suspicious")
#include "window.cxx" // NOLINT(bugprone-suspicious-include, "not suspicious")
#include "xdg_surface.cxx" // NOLINT(bugprone-suspicious-include, "not suspicious")
#include "xdg_toplevel.cxx" // NOLINT(bugprone-suspicious-include, "not suspicious")

using namespace std::string_view_literals;

using namespace ruisapp;

// NOLINTNEXTLINE(bugprone-exception-escape, "it's what we want")
int main(int argc, const char** argv)
{
	auto application = ruisapp::application_factory::make_application(argc, argv);
	if (!application) {
		// Not an error. The app just did not show any GUI to the user.
		return 0;
	}

	auto& app = *application;

	auto& glue = get_glue(app);

	while (!glue.quit_flag.load()) {
		// utki::log_debug([](auto&o){
		// 	static unsigned counter = 0;
		// 	o << "loop " << counter << std::endl;
		// 	++counter;
		// });

		glue.windows_to_destroy.clear();

		// main loop cycle sequence as required by ruis:
		// - call application::on_loop()
		// - update updateables
		// - render
		// - wait for events and handle them

		app.on_loop();

		auto to_wait_ms = glue.updater.get().update();
		// std::cout << "updated" << std::endl;
		glue.render();
		// std::cout << "rendered" << std::endl;

		glue.wait_and_dispatch(to_wait_ms);
	}

	return 0;
}
