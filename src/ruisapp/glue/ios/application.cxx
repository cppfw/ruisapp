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

#include "application.hxx"

#include <cstdlib>

#include <fsif/native_file.hpp>
#include <fsif/root_dir.hpp>

#include "ios_screen.hxx"

#ifdef RUISAPP_RENDER_METAL
#	include <ruis/render/metal/context.hpp>
#	include <ruis/render/metal/factory.hpp>
#elif defined(RUISAPP_RENDER_VULKAN)
#	include <ruis/render/vulkan/context.hpp>
#	include <ruis/render/vulkan/device.hpp>
#	include <ruis/render/vulkan/factory.hpp>
#	include <ruis/render/vulkan/surface.hpp>
#	include <vulkan/vulkan.h>
#	include <vulkan/vulkan_metal.h>
#endif

namespace {
ruis::real get_dots_per_inch()
{
	float scale = get_screen().scale;

	ruis::real value;

	UIUserInterfaceIdiom idiom = [[UIDevice currentDevice] userInterfaceIdiom];

	if (idiom == UIUserInterfaceIdiomPad) {
		value = 132 * scale;
	} else if (idiom == UIUserInterfaceIdiomPhone) {
		value = 163 * scale;
	} else {
		value = 160 * scale;
	}
	utki::log_debug([&](auto& o) {
		o << "dpi = " << value << std::endl;
	});
	return value;
}
} // namespace

namespace {
ruis::real get_dots_per_pp()
{
	float scale = get_screen().scale;

	return ruis::real(scale);
}
} // namespace

namespace {
#ifdef RUISAPP_RENDER_VULKAN
void setup_icd_env()
{
	// The Vulkan loader only finds implementations through ICD manifests or
	// VK_ICD_FILENAMES / VK_DRIVER_FILES, and iOS has no system-wide Vulkan
	// installation. The build embeds a MoltenVK.framework slice plus an ICD
	// manifest into the app bundle (see the ruisapp_bundle_moltenvk CMake
	// function); point the loader at the manifest, unless the environment
	// already specifies the implementation. Note the loader treats the env var
	// entries as manifest files or directories to search, not as libraries.
	if (getenv("VK_DRIVER_FILES") != nullptr || getenv("VK_ICD_FILENAMES") != nullptr) {
		return;
	}

	NSString* manifest =
		[[NSBundle mainBundle].bundlePath stringByAppendingPathComponent:@"vulkan/icd.d/MoltenVK.json"];

	if (![[NSFileManager defaultManager] fileExistsAtPath:manifest]) {
		return;
	}

	utki::log_debug([&](auto& o) {
		o << "vk icd manifest = " << manifest.UTF8String << std::endl;
	});

	setenv("VK_ICD_FILENAMES", manifest.UTF8String, 0);
}

utki::shared_ref<ruis::render::vulkan::device> make_device()
{
	setup_icd_env();
	// VK_EXT_metal_surface is the Apple-platform Vulkan surface extension
	// (implemented by MoltenVK); it creates the surface from a CAMetalLayer.
	// MoltenVK implements only the Vulkan portability subset, so the instance must
	// also request VK_KHR_portability_enumeration (and the corresponding creation
	// flag, which ruis-render-vulkan::device sets), otherwise the loader skips it.
	std::vector<std::string> instance_extensions = {
		VK_KHR_SURFACE_EXTENSION_NAME, //
		VK_EXT_METAL_SURFACE_EXTENSION_NAME, //
		VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME
	};
	std::vector<std::string> device_extensions = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
	return utki::make_shared<ruis::render::vulkan::device>(
		instance_extensions, //
		device_extensions //
	);
}
#endif
} // namespace

application_glue::application_glue(utki::version_duplet gl_version) :
	gl_version(std::move(gl_version))
#ifdef RUISAPP_RENDER_VULKAN
	,
	device(make_device())
#endif
{}

void application_glue::render()
{
	if (this->window.has_value()) {
		this->window.value().render();
		this->window.value().swap_frame_buffers();
	}
}

void application_glue::post_to_ui_thread(std::function<void()> procedure) noexcept
{
	auto p = reinterpret_cast<NSInteger>(new std::function<void()>(std::move(procedure)));

	dispatch_async(dispatch_get_main_queue(), ^{
	  std::unique_ptr<std::function<void()>> m(reinterpret_cast<std::function<void()>*>(p));
	  (*m)();
	});
}

app_window& application_glue::make_window(ruisapp::window_parameters window_params)
{
	if (this->window.has_value()) {
		throw std::logic_error("application::make_window(): one window already exists, only one window allowed on ios");
	}

	utki::assert(!this->window.has_value(), SL);

	bool fullscreen = window_params.fullscreen;

	auto ruis_native_window = utki::make_shared<native_window>(
		this->gl_version, //
		std::move(window_params)
	);

	// apply the initial fullscreen state requested by the application.
	// in the non-fullscreen state the view still fills the whole window; the
	// status-bar inset is applied by the viewport returned from
	// get_content_rect() (which touch_to_gui_pos() accounts for as well).
	ruis_native_window.get().set_fullscreen(fullscreen);

#ifdef RUISAPP_RENDER_METAL
	auto rendering_factory = utki::make_shared<ruis::render::metal::factory>();
	auto raw_layer = ruis_native_window.get().current_metal_layer();
	if (raw_layer == nullptr) {
		throw std::runtime_error("ios metal application: CAMetalLayer is not available");
	}
	auto& metal_layer = *reinterpret_cast<CA::MetalLayer*>(raw_layer);
	auto rendering_context = utki::make_shared<ruis::render::metal::context>(
		ruis_native_window, //
		metal_layer, //
		rendering_factory
	);
#elif defined(RUISAPP_RENDER_VULKAN)
	auto raw_layer = ruis_native_window.get().current_metal_layer();
	if (raw_layer == nullptr) {
		throw std::runtime_error("ios vulkan application: CAMetalLayer is not available");
	}
	// create the Vulkan surface from the window's CAMetalLayer; the surface is
	// shared between the factory (resource creation) and the context (swapchain)
	auto win_surface = utki::make_shared<ruis::render::vulkan::surface>(this->device.get(), [&]() {
		VkMetalSurfaceCreateInfoEXT ci{};
		ci.sType = VK_STRUCTURE_TYPE_METAL_SURFACE_CREATE_INFO_EXT;
		ci.pLayer = raw_layer;
		VkSurfaceKHR surface = VK_NULL_HANDLE;

		::ruis::render::vulkan::check_vk_result(
			vkCreateMetalSurfaceEXT(this->device.get().get_instance(), &ci, nullptr, &surface),
			"vkCreateMetalSurfaceEXT"
		);
		return surface;
	}());
	auto rendering_factory = utki::make_shared<ruis::render::vulkan::factory>(win_surface);
	auto rendering_context = utki::make_shared<ruis::render::vulkan::context>(
		ruis_native_window, //
		win_surface, //
		rendering_factory
	);
#elif defined(RUISAPP_RENDER_OPENGLES)
	auto rendering_factory = utki::make_shared<ruis::render::opengles::factory>(ruis_native_window);
	auto rendering_context = utki::make_shared<ruis::render::opengles::context>(ruis_native_window, rendering_factory);
#else
#	error "Unknown graphics API"
#endif

	auto common_render_objects = utki::make_shared<ruis::render::renderer::objects>(rendering_factory.get());
	auto common_shaders = rendering_factory.get().make_shaders();

	auto ruis_resource_loader = utki::make_shared<ruis::resource_loader>(
		rendering_factory, //
		common_render_objects
	);

	// custom style provider is not supported on ios
	utki::assert(window_params.style_provider == nullptr, SL);

	auto ruis_style_provider = utki::make_shared<ruis::style_provider>(std::move(ruis_resource_loader));

	auto ruis_context = utki::make_shared<ruis::context>(ruis::context::parameters{
		.post_to_ui_thread_function =
			[this](std::function<void()> a) {
				this->post_to_ui_thread(std::move(a));
			},
		.updater = this->updater,
		.renderer = utki::make_shared<ruis::render::renderer>(
			std::move(rendering_context),
			std::move(common_shaders),
			std::move(common_render_objects)
		),
		.style_provider = std::move(ruis_style_provider),
		.units = ruis::units(
			get_dots_per_inch(), //
			get_dots_per_pp()
		)
	});

	this->window.emplace(
		std::move(ruis_context), //
		std::move(ruis_native_window)
	);

	// The GL viewport will be set later when ios window is displayed

	utki::assert(this->window.has_value(), SL);
	return this->window.value();
}

ruisapp::application::application(parameters params) :
	application(
		{utki::make_unique<application_glue>(params.graphics_api_version), //
		 {}, // TODO: set application directories
		 std::move(params)}
	)
{}

utki::unique_ref<fsif::file> ruisapp::application::get_res_file(std::string_view path) const
{
	std::string dir([[[NSBundle mainBundle] resourcePath] fileSystemRepresentation]);

	//	TRACE(<< "res path = " << dir << std::endl)

	auto rdf = utki::make_unique<fsif::root_dir>(
		utki::make_unique<fsif::native_file>(), //
		dir + "/" // TODO: use utki::cat()?
	);
	rdf.get().set_path(path);

	return rdf;
}

void ruisapp::application::quit() noexcept
{
	// Intentionally a no-op on iOS: iOS has no concept of application exit.
	// The application lifecycle is managed by the OS, and the main run loop
	// (driven by UIApplicationMain()) does not return until the system
	// terminates the app, so there is no main loop iteration that a quit
	// request could terminate.
	//
	// A bare exit(0) call is deliberately not used here: it aborts the process
	// without running the applicationWillTerminate: lifecycle callback and
	// without destroying the application object (which is owned by the
	// AppDelegate), so the Metal/GL contexts, windows, and other resources
	// would not be released cleanly.
}

void ruisapp::application::poke() noexcept
{
	// static_cast converts the captureless lambda to a function pointer: a
	// function pointer is guaranteed to fit in the std::function small buffer
	// (no heap allocation), whereas a lambda object passed by value is not
	get_glue().post_to_ui_thread(static_cast<void (*)()>([]() {}));
}

ruisapp::window& ruisapp::application::make_window_internal(ruisapp::window_parameters window_params)
{
	auto& glue = get_glue(*this);
	return glue.make_window(std::move(window_params));
}

void ruisapp::application::destroy_window(ruisapp::window& w)
{
	utki::assert(
		false,
		[](auto& o) {
			o << "ruisapp::application::destroy_window(): programmatically destroying window on ios is not allowed. The window is destroyed along with the application.";
		},
		SL
	);
}

std::vector<std::reference_wrapper<ruisapp::window>> ruisapp::application::get_windows()
{
	auto& glue = get_glue(*this);

	std::vector<std::reference_wrapper<ruisapp::window>> ret;
	if (auto* w = glue.get_window()) {
		ret.emplace_back(*w);
	}

	return ret;
}

const std::shared_ptr<ruis::style_provider>& ruisapp::application::get_shared_style_provider()
{
	// ios supports creating only one window and there is no shared gl context.
	// So there is no style provider shared between windows.
	static const std::shared_ptr<ruis::style_provider> null_sp;
	return null_sp;
}
