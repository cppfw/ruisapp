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

#ifdef RUISAPP_RENDER_METAL
#	include <ruis/render/metal/context.hpp>
#	include <ruis/render/metal/factory.hpp>
#elif defined(RUISAPP_RENDER_OPENGL)
#	include <ruis/render/opengl/context.hpp>
#	include <ruis/render/opengl/factory.hpp>
#elif defined(RUISAPP_RENDER_VULKAN)
#	include <ruis/render/vulkan/context.hpp>
#	include <ruis/render/vulkan/device.hpp>
#	include <ruis/render/vulkan/factory.hpp>
#	include <ruis/render/vulkan/surface.hpp>
#	include <vulkan/vulkan.h>
#	include <vulkan/vulkan_metal.h>
#else
#	error "Unknown graphics API"
#endif
#include <ruis/widget/widget.hpp>

namespace {
ruis::real get_dots_per_inch()
{
	NSScreen* screen = [NSScreen mainScreen];
	NSDictionary* description = [screen deviceDescription];
	NSSize display_pixel_size = [[description objectForKey:NSDeviceSize] sizeValue];
	CGSize display_physical_size = CGDisplayScreenSize([[description objectForKey:@"NSScreenNumber"] unsignedIntValue]);

	ruis::real value = ruis::real(
		((display_pixel_size.width * 10.0f / display_physical_size.width) +
		 (display_pixel_size.height * 10.0f / display_physical_size.height)) /
		2.0f
	);
	value *= 2.54f;
	return value;
}
} // namespace

namespace {
ruis::real get_dots_per_pp()
{
	NSScreen* screen = [NSScreen mainScreen];
	return ruis::real([screen backingScaleFactor]);
}
} // namespace

app_window::app_window(
	utki::shared_ref<ruis::context> ruis_context, //
	utki::shared_ref<native_window> ruis_native_window
) :
	ruisapp::window(std::move(ruis_context)),
	ruis_native_window(std::move(ruis_native_window))
{
	this->ruis_native_window.get().set_app_window(this);
}

void app_window::resize(const ruis::vec2& dims)
{
	auto& natwin = this->ruis_native_window.get();

	natwin.resize(dims);

	// take scale into account
	auto& units = this->gui.context.get().units;
	units.set_dots_per_pp(natwin.get_scale());
	units.set_dots_per_inch(natwin.get_dpi());

	// std::cout << "app_window::resize(): new window dims = " << dims << ", scale = " << natwin.get_scale() << ", dpi = " << natwin.get_dpi() << std::endl;

	this->gui.set_viewport( //
		ruis::rect(
			0, //
			(dims * units.dots_per_pp()).template to<ruis::real>()
		)
	);

	// reload widgets hierarchy due to possible update of ruis::context::units values
	this->gui.get_root().reload();
}

namespace {
#ifdef RUISAPP_RENDER_VULKAN
utki::shared_ref<ruis::render::vulkan::device> make_device()
{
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

application_glue::application_glue(const utki::version_duplet& gl_version) :
	gl_version(gl_version),
#ifdef RUISAPP_RENDER_VULKAN
	device(make_device()),
	render_factory([&]() {
		utki::logcat_debug("application_glue::application_glue(): creating vulkan render factory", '\n');
		auto c = utki::make_shared<ruis::render::vulkan::factory>(
			utki::make_shared<ruis::render::vulkan::surface>(this->device.get(), VK_NULL_HANDLE)
		);
		utki::logcat_debug("application_glue::application_glue(): vulkan render factory created", '\n');
		return c;
	}()),
#elif defined(RUISAPP_RENDER_METAL)
	render_factory([&]() {
		utki::logcat_debug("application_glue::application_glue(): creating metal render factory", '\n');
		auto c = utki::make_shared<ruis::render::metal::factory>();
		utki::logcat_debug("application_glue::application_glue(): metal render factory created", '\n');
		return c;
	}()),
#elif defined(RUISAPP_RENDER_OPENGL)
	shared_gl_context_native_window(utki::make_shared<native_window>(
		this->gl_version,
		ruisapp::window_parameters{
			.dims = {1, 1},
			.fullscreen = false
},
		nullptr // no shared gl context
	)),
	render_factory([&]() {
		utki::logcat_debug("application_glue::application_glue(): creating shared gl context", '\n');
		auto c = utki::make_shared<ruis::render::opengl::factory>(this->shared_gl_context_native_window);
		utki::logcat_debug("application_glue::application_glue(): shared gl context created", '\n');
		return c;
	}()),
#else
#	error "Unknown graphics API"
#endif
	common_shaders(this->render_factory.get().make_shaders()),
	common_render_objects(utki::make_shared<ruis::render::renderer::objects>(this->render_factory.get())),
	ruis_resource_loader( //
		utki::make_shared<ruis::resource_loader>(
			this->render_factory, //
			this->common_render_objects
		)
	),
	ruis_style_provider( //
		utki::make_shared<ruis::style_provider>(this->ruis_resource_loader)
	)
{
	utki::logcat_debug("application_glue::application_glue(): application_glue created", '\n');
}

ruisapp::window& application_glue::make_window(ruisapp::window_parameters window_params)
{
#ifdef RUISAPP_RENDER_VULKAN
	auto ruis_native_window = utki::make_shared<native_window>(
		this->gl_version, //
		window_params
	);

	auto& natwin = ruis_native_window.get();

	auto raw_layer = natwin.current_metal_layer();
	if (raw_layer == nullptr) {
		throw std::runtime_error("macos vulkan application: CAMetalLayer is not available");
	}

	// create the per-window Vulkan surface from the window's CAMetalLayer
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

	auto renderer_context = utki::make_shared<ruis::render::vulkan::context>(
		ruis_native_window, //
		std::move(win_surface), //
		this->render_factory
	);
#elif defined(RUISAPP_RENDER_METAL)
	auto ruis_native_window = utki::make_shared<native_window>(
		this->gl_version, //
		window_params
	);

	auto& natwin = ruis_native_window.get();

	auto raw_layer = natwin.current_metal_layer();
	if (raw_layer == nullptr) {
		throw std::runtime_error("macos metal application: CAMetalLayer is not available");
	}
	auto& metal_layer = *reinterpret_cast<CA::MetalLayer*>(raw_layer);

	auto renderer_context = utki::make_shared<ruis::render::metal::context>(
		ruis_native_window, //
		metal_layer, //
		this->render_factory
	);
#elif defined(RUISAPP_RENDER_OPENGL)
	auto ruis_native_window = utki::make_shared<native_window>(
		this->gl_version, //
		window_params,
		&this->shared_gl_context_native_window.get()
	);

	auto& natwin = ruis_native_window.get();

	auto renderer_context = utki::make_shared<ruis::render::opengl::context>(
		ruis_native_window, //
		this->render_factory
	);
#else
#	error "Unknown graphics API"
#endif

	auto ruis_context = utki::make_shared<ruis::context>(ruis::context::parameters{
		.post_to_ui_thread_function =
			[this](std::function<void()> a) {
				this->post_to_ui_thread(std::move(a));
			},
		.updater = this->updater,
		.renderer = utki::make_shared<ruis::render::renderer>(
			renderer_context, //
			this->common_shaders,
			this->common_render_objects
		),
		.style_provider =
			[&]() {
				if (!window_params.style_provider) {
					return this->ruis_style_provider;
				}

				// resource loader must be the same
				utki::assert(
					&this->ruis_style_provider.get().res_loader.get() == &window_params.style_provider->res_loader.get()
				);

				return utki::shared_ref(window_params.style_provider);
			}(),
		.units = ruis::units(
			get_dots_per_inch(), //
			get_dots_per_pp()
		)
	});

	utki::logcat_debug("application_glue::make_window(): ruis context created", '\n');

	auto ruisapp_window = utki::make_shared<app_window>(
		std::move(ruis_context), //
		std::move(ruis_native_window)
	);

	// set units
	auto& units = ruisapp_window.get().gui.context.get().units;
	units.set_dots_per_pp(natwin.get_scale());
	units.set_dots_per_inch(natwin.get_dpi());

	ruisapp_window.get().gui.set_viewport( //
		ruis::rect(
			0, //
			window_params.dims.to<ruis::real>() * units.dots_per_pp()
		)
	);

	// assert that the window is not already in the list
	utki::assert(
		std::none_of(
			this->windows.begin(), //
			this->windows.end(), //
			[&ruisapp_window](const auto& win) {
				return &win.get() == &ruisapp_window.get();
			}
		),
		SL
	);
	this->windows.push_back(std::move(ruisapp_window));

	utki::logcat_debug("application_glue::make_window(): window created", '\n');

	return this->windows.back().get();
}

void application_glue::destroy_window(app_window& w)
{
	auto i = std::find_if(
		this->windows.begin(), //
		this->windows.end(), //
		[&w](const auto& win) {
			return &win.get() == &w;
		}
	);
	utki::assert(i != this->windows.end(), SL);

	// Defer actual window object destruction until next main loop cycle,
	// for that put the window to the list of windows to destroy.
	this->windows_to_destroy.push_back(std::move(*i));

	this->windows.erase(i);
}

void application_glue::render()
{
	// Render all the windows first and then swap their buffers (instead of interleaving the
	// render and the swap for each window), so that the rendering of all the windows of one
	// frame is submitted before any of them is presented. window::render() copies the GUI's
	// dirty flag to the window before gui::render() clears the widgets' dirty flags, and
	// window::swap_frame_buffers() consumes the copy, so both the render and the swap are
	// no-ops if the GUI was not dirty.
	for (auto& w : this->windows) {
		w.get().render();
	}

	for (auto& w : this->windows) {
		w.get().swap_frame_buffers();
	}
}

void application_glue::post_to_ui_thread(std::function<void()> procedure) noexcept
{
	NSEvent* e =
		[NSEvent otherEventWithType:NSEventTypeApplicationDefined
						   location:NSMakePoint(0, 0)
					  modifierFlags:0
						  timestamp:0
					   windowNumber:0
							context:nil
							subtype:0
							  data1:reinterpret_cast<NSInteger>(new std::function<void()>(std::move(procedure)))
							  data2:0];

	[this->macos_application.application postEvent:e atStart:NO];
}

ruisapp::application::application(parameters params) :
	application(
		{utki::make_unique<application_glue>(params.graphics_api_version), //
		 get_application_directories(params.name),
		 std::move(params)}
	)
{}

void ruisapp::application::quit() noexcept
{
	auto& glue = get_glue();
	glue.quit_flag.store(true);
	// need to make sure the thread wakes up and checks the flag
	this->poke();
}

void ruisapp::application::poke() noexcept
{
	// static_cast converts the captureless lambda to a function pointer: a
	// function pointer is guaranteed to fit in the std::function small buffer
	// (no heap allocation), whereas a lambda object passed by value is not
	get_glue().post_to_ui_thread(static_cast<void (*)()>([]() {}));
}

ruisapp::window& ruisapp::application::make_window_internal(window_parameters window_params)
{
	auto& glue = get_glue(*this);
	return glue.make_window(std::move(window_params));
}

void ruisapp::application::destroy_window(ruisapp::window& w)
{
	auto& glue = get_glue(*this);

	utki::assert(dynamic_cast<app_window*>(&w), SL);
	glue.destroy_window(static_cast<app_window&>(w));
}

std::vector<std::reference_wrapper<ruisapp::window>> ruisapp::application::get_windows()
{
	auto& glue = get_glue(*this);
	const auto& windows = glue.get_windows();

	std::vector<std::reference_wrapper<ruisapp::window>> ret;
	ret.reserve(windows.size());

	for (auto& w : windows) {
		ret.emplace_back(w.get());
	}

	return ret;
}

const std::shared_ptr<ruis::style_provider>& ruisapp::application::get_shared_style_provider()
{
	auto& glue = get_glue(*this);
	return glue.ruis_style_provider.to_shared_ptr();
}
