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

#include <algorithm>
#include <cstdlib>
#include <ratio>

#include <fsif/native_file.hpp>
#include <ruis/context.hpp>
#include <ruis/util/util.hpp>
#include <utki/destructable.hpp>
#include <utki/windows.hpp>

#if CFG_COMPILER == CFG_COMPILER_MSVC
#	include <crtdbg.h>
#endif

#ifdef RUISAPP_RENDER_VULKAN
#	include <vulkan/vulkan.h>
#	include <vulkan/vulkan_win32.h>

#	include <ruis/render/vulkan/context.hpp>
#	include <ruis/render/vulkan/factory.hpp>
#	include <ruis/render/vulkan/device.hpp>
#	include <ruis/render/vulkan/surface.hpp>
#elif defined(RUISAPP_RENDER_DIRECTX)
#	include <ruis/render/directx/context.hpp>
#	include <ruis/render/directx/factory.hpp>
#	include <ruis/render/directx/device.hpp>
#	include <ruis/render/directx/surface.hpp>
#elif defined(RUISAPP_RENDER_OPENGL)
#	include <ruis/render/opengl/context.hpp>
#	include <ruis/render/opengl/factory.hpp>
#elif defined(RUISAPP_RENDER_OPENGLES)
#	include <EGL/egl.h>
#	include <ruis/render/opengles/context.hpp>
#	include <ruis/render/opengles/factory.hpp>
#else
#	error "Unknown graphics API"
#endif

#include "../../application.hpp"

#include "application.hxx"

// include implementations
#include "application.cxx"
#include "display.cxx"
#include "window.cxx"

using namespace ruisapp;

namespace {

// configure the process crash behavior for easier development: no modal error
// dialogs, all runtime messages go to the standard error stream
void configure_crash_behavior()
{
	// disable the windows crash and critical error dialogs
	SetErrorMode(
		SEM_FAILCRITICALERRORS | //
		SEM_NOGPFAULTERRORBOX | //
		SEM_NOOPENFILEERRORBOX
	);

	// send the CRT error messages to the standard error stream instead of message boxes
#if CFG_COMPILER == CFG_COMPILER_MSVC || CFG_COMPILER == CFG_COMPILER_GCC
	_set_error_mode(_OUT_TO_STDERR);
#endif

	// MSVC-specific crash behavior
#if CFG_COMPILER == CFG_COMPILER_MSVC
	// make abort() terminate without the CRT or the WER dialogs
	_set_abort_behavior(
		0, //
		_WRITE_ABORT_MSG | _CALL_REPORTFAULT
	);

	// send the CRT assertion and error reports to the standard error stream
	_CrtSetReportMode(_CRT_WARN, _CRTDBG_MODE_FILE);
	_CrtSetReportFile(_CRT_WARN, _CRTDBG_FILE_STDERR);

	_CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE);
	_CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR);

	_CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
	_CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
#endif
}

void winmain(
	int argc, //
	const char** argv
)
{
	configure_crash_behavior();

	// Make the process per-monitor DPI aware (v2) as early as possible, before any windows
	// are created, so that the effective screen scale factor can be queried per monitor.
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

	auto app = ruisapp::application_factory::make_application(argc, argv);
	if (!app) {
		// Not an error. The application just did not show any GUI to the user and exited normally.
		return;
	}

	auto& glue = get_glue(*app);

	while (!glue.quit_flag.load()) {
		glue.windows_to_destroy.clear();

		// main loop cycle sequence as required by ruis:
		// - call application::on_loop()
		// - update updateables
		// - render
		// - wait for events and handle them/next cycle

		app->on_loop();

		uint32_t timeout = glue.updater.get().update();

		if (glue.updater.get().has_updated()) {
			// updateables (e.g. animations) may have modified the GUI, mark all windows
			// for rendering, as it is not known which windows the updateables have modified
			for (const auto& w : glue.get_windows()) {
				w.second.get().render_needed = true;
			}
		}

		glue.render();

		if (auto paced_wait_ms = glue.get_wait_ms(); paced_wait_ms != 0) {
			// limit the wait to the expected refresh period, so that the loop resumes
			// close to the vertical blank boundary to present the next frame
			timeout = std::min(timeout, paced_wait_ms);
		}

		DWORD status = MsgWaitForMultipleObjectsEx(
			0, // number of handles to wait for
			nullptr, // we do not wait for any handles
			timeout,
			QS_ALLINPUT, // we wait for ALL inpuit events
			MWMO_INPUTAVAILABLE // we wait for inpuit events
		);

		if (status == WAIT_OBJECT_0) {
			// not a timeout, some events happened

			MSG msg;
			while (PeekMessage(
				&msg, //
				NULL, // retrieve messages for any window, as well as thread messages
				0, // no message filtering, retrieve all messages
				0, // no message filtering, retrieve all messages
				PM_REMOVE // remove messages from queue after processing by PeekMessage()
			))
			{
				if (msg.message == WM_QUIT) {
					glue.quit_flag.store(true);
					break;
				} else if (msg.message == WM_USER) {
					std::unique_ptr<std::function<void()>> m(
						// NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
						reinterpret_cast<std::function<void()>*>(msg.lParam)
					);
					(*m)();
					continue;
				}

				TranslateMessage(&msg);
				DispatchMessage(&msg);
			}
		}
	}
}
} // namespace

int WINAPI WinMain(
	HINSTANCE h_instance, // Instance
	HINSTANCE h_prev_instance, // Previous Instance
	LPSTR lp_cmd_line, // Command Line Parameters
	int n_cmd_show // Window Show State
)
{
	winmain(
		__argc, //
		const_cast<const char**>(__argv)
	);

	return 0;
}

int main(int argc, const char** argv)
{
	winmain(argc, argv);

	return 0;
}
