cmake_minimum_required(VERSION 3.30)

project(ruisapp)

# !!! find_package must go after project() declaration !!!
# Otherwise VCPKG does not set the CMAKE_PREFIX_PATH to find packages.
find_package(myci CONFIG REQUIRED)

set(srcs)
myci_add_source_files(srcs
    DIRECTORY
        ../../src/${PROJECT_NAME}
    RECURSIVE
)

if(IOS)
    enable_language(OBJCXX)
    list(APPEND srcs ../../src/${PROJECT_NAME}/glue/ios/glue.mm)

    set(ruisapp_build_opengl_variant False)
    set(ruisapp_build_opengles_variant True)
    set(ruisapp_build_metal_variant True)
    set(ruisapp_build_vulkan_variant True)

    set(ruisapp_opengl_install_include_directory) # opengl variant will not be built, no headers to install
    set(ruisapp_opengles_install_include_directory ../../src/${PROJECT_NAME})
    set(ruisapp_vulkan_install_include_directory) # opengles variant is also built and will install the headers
elseif(APPLE)
    enable_language(OBJCXX)
    list(APPEND srcs ../../src/${PROJECT_NAME}/glue/macos/glue.mm)

    set(ruisapp_build_opengl_variant True)
    set(ruisapp_build_opengles_variant False)
    set(ruisapp_build_metal_variant True)
    set(ruisapp_build_vulkan_variant True)

    set(ruisapp_opengl_install_include_directory ../../src/${PROJECT_NAME})
    set(ruisapp_opengles_install_include_directory) # opengles variant will not be built, no headers to install
    set(ruisapp_vulkan_install_include_directory) # opengl variant is also built and will install the headers
elseif(LINUX)
    set(ruisapp_build_opengl_variant True)
    set(ruisapp_build_opengles_variant True)

    # On Linux the library is built as ruisapp-<renderer>-<backend> variants,
    # the headers are installed by the opengl-xorg variant, see below.
    set(ruisapp_opengl_install_include_directory)
    set(ruisapp_opengles_install_include_directory)
elseif(WIN32)
    set(ruisapp_build_opengl_variant True)
    set(ruisapp_build_opengles_variant True)
    set(ruisapp_build_vulkan_variant True)
    set(ruisapp_build_directx_variant True)

    set(ruisapp_opengl_install_include_directory ../../src/${PROJECT_NAME})
    set(ruisapp_opengles_install_include_directory) # opengl variant is also built and will install the headers
    set(ruisapp_vulkan_install_include_directory) # opengl variant is also built and will install the headers
    set(ruisapp_directx_install_include_directory) # opengl variant is also built and will install the headers
elseif(EMSCRIPTEN)
    set(ruisapp_build_opengl_variant True)
    set(ruisapp_build_opengles_variant True)

    set(ruisapp_opengl_install_include_directory ../../src/${PROJECT_NAME})
    set(ruisapp_opengles_install_include_directory) # opengl variant is also built and will install the headers
else()
    message(FATAL_ERROR "Unknown OS")
endif()

# On Apple the metal and vulkan variants use the same source list as the opengl variant:
# the shared framework sources plus the platform glue.mm (already appended to srcs in the
# IOS/APPLE block above). The glue.cpp dispatcher is a no-op on Apple (it has no Apple
# branch), so it is harmless to keep it in the sources; the platform .cxx glue files are
# header-only and are pulled in by glue.mm via #include. The graphics backend is selected
# via the RUISAPP_RENDER_<VARIANT> preprocessor definitions.

# ====================
# === library targets ===

if(LINUX)
    # On Linux the library is built as ruisapp-<renderer>-<backend> variants,
    # the same naming convention that was used by the old makefile based build system:
    # <renderer> = opengl, opengles
    # <backend> = xorg, wayland, sdl

    # ---- xdg-shell protocol generation (needed by the wayland backend) ----

    find_package(PkgConfig REQUIRED)
    pkg_check_modules(WAYLAND_PROTOCOLS REQUIRED IMPORTED_TARGET wayland-protocols)

    find_program(WAYLAND_SCANNER wayland-scanner REQUIRED)

    pkg_get_variable(wayland_protocols_pkgdatadir wayland-protocols pkgdatadir)
    set(wayland_xdg_shell_protocol_xml "${wayland_protocols_pkgdatadir}/stable/xdg-shell/xdg-shell.xml")
    if(NOT EXISTS ${wayland_xdg_shell_protocol_xml})
        message(FATAL_ERROR "xdg-shell protocol xml not found: ${wayland_xdg_shell_protocol_xml}")
    endif()

    set(wayland_protocol_dir "${CMAKE_CURRENT_BINARY_DIR}/wayland-protocols")
    file(MAKE_DIRECTORY ${wayland_protocol_dir})

    set(wayland_xdg_shell_protocol_header "${wayland_protocol_dir}/xdg-shell-client-protocol.h")
    set(wayland_xdg_shell_protocol_source "${wayland_protocol_dir}/xdg-shell-client-protocol.c")

    add_custom_command(
        OUTPUT
            "${wayland_xdg_shell_protocol_header}"
            "${wayland_xdg_shell_protocol_source}"
        COMMAND
            "${WAYLAND_SCANNER}" client-header "${wayland_xdg_shell_protocol_xml}" "${wayland_xdg_shell_protocol_header}"
        COMMAND
            "${WAYLAND_SCANNER}" private-code "${wayland_xdg_shell_protocol_xml}" "${wayland_xdg_shell_protocol_source}"
        DEPENDS
            "${wayland_xdg_shell_protocol_xml}"
        COMMENT
            "Generating the xdg-shell client protocol"
        VERBATIM
    )

    # Declare a ruisapp-<renderer>-<backend> library variant.
    # renderer: opengl, opengles
    # backend: xorg, wayland, sdl
    # INSTALL_HEADERS: install the public headers, only one variant should install them.
    function(ruisapp_declare_variant renderer backend)
        set(options INSTALL_HEADERS)
        cmake_parse_arguments(arg "${options}" "" "" ${ARGN})

        string(TOUPPER "${renderer}" renderer_upper)
        string(TOUPPER "${backend}" backend_upper)

        set(backend_deps PkgConfig::gtk4)
        if(backend STREQUAL "xorg")
            list(APPEND backend_deps PkgConfig::x11)
            # X11 Presentation extension: non-blocking frame presentation and frame
            # completion events (PresentCompleteNotify) used to pace rendering.
            list(APPEND backend_deps PkgConfig::xpresent)
        elseif(backend STREQUAL "wayland")
            list(APPEND backend_deps
                PkgConfig::wayland-client
                PkgConfig::wayland-egl
                PkgConfig::wayland-cursor
                PkgConfig::xkbcommon
            )
        elseif(backend STREQUAL "sdl")
            # SDL2 is found via vcpkg (the "sdl2" manifest dependency), myci links it as SDL2::SDL2
            list(APPEND backend_deps SDL2)
        else()
            message(FATAL_ERROR "ruisapp_declare_variant(): unknown backend: ${backend}")
        endif()

        # the opengles renderer always needs EGL, and the wayland backend always uses EGL
        # (for both renderers) to create the GL context and surface, so it needs EGL too
        if(renderer STREQUAL "opengles" OR backend STREQUAL "wayland")
            list(APPEND backend_deps PkgConfig::egl)
        endif()

        set(private_include_directories)
        if(backend STREQUAL "wayland")
            # the wayland backend uses the generated xdg-shell client protocol header
            set(private_include_directories ${wayland_protocol_dir})
        endif()

        set(install_include_directories)
        if(arg_INSTALL_HEADERS)
            set(install_include_directories ../../src/${PROJECT_NAME})
        endif()

        myci_declare_library(${PROJECT_NAME}-${renderer}-${backend}
            SOURCES
                ${srcs}
            PUBLIC_INCLUDE_DIRECTORIES
                ../../src
            INSTALL_INCLUDE_DIRECTORIES
                ${install_include_directories}
            PREPROCESSOR_DEFINITIONS
                "RUISAPP_RENDER_${renderer_upper}"
                "RUISAPP_BACKEND_${backend_upper}"
            DEPENDENCIES
                nitki
                ruis
                ruis-render-${renderer}
                opros
                setka
                tml
            LINUX_ONLY_DEPENDENCIES
                ${backend_deps}
            PRIVATE_INCLUDE_DIRECTORIES
                ${private_include_directories}
            NO_EXPORT
        )

        if(backend STREQUAL "wayland")
            # the generated xdg-shell client protocol source is added after the library
            # declaration, so that it is not picked up by the format targets
            target_sources(${PROJECT_NAME}-${renderer}-${backend}
                PRIVATE
                    ${wayland_xdg_shell_protocol_source}
            )
        endif()
    endfunction()

    ruisapp_declare_variant(opengl xorg INSTALL_HEADERS)
    ruisapp_declare_variant(opengles xorg)
    ruisapp_declare_variant(opengles wayland)
    ruisapp_declare_variant(opengl sdl)
    ruisapp_declare_variant(opengles sdl)
    ruisapp_declare_variant(vulkan xorg)
    ruisapp_declare_variant(vulkan wayland)

    # Compatibility aliases: for now ruisapp-opengl / ruisapp-opengles refer to the xorg variants.
    # Note: the namespaced alias refers to the plain (non-namespaced) target, the same
    # convention that myci_declare_library() uses for the ${PROJECT_NAME}::<name> alias.
    add_library(${PROJECT_NAME}-opengl ALIAS ${PROJECT_NAME}-opengl-xorg)
    add_library(${PROJECT_NAME}::${PROJECT_NAME}-opengl ALIAS ${PROJECT_NAME}-opengl-xorg)
    add_library(${PROJECT_NAME}-opengles ALIAS ${PROJECT_NAME}-opengles-xorg)
    add_library(${PROJECT_NAME}::${PROJECT_NAME}-opengles ALIAS ${PROJECT_NAME}-opengles-xorg)

else()
    if(ruisapp_build_opengl_variant)
        myci_declare_library(${PROJECT_NAME}-opengl
            SOURCES
                ${srcs}
            PUBLIC_INCLUDE_DIRECTORIES
                ../../src
            INSTALL_INCLUDE_DIRECTORIES
                ${ruisapp_opengl_install_include_directory}
            PREPROCESSOR_DEFINITIONS
                "RUISAPP_RENDER_OPENGL"
            DEPENDENCIES
                nitki
                ruis
                ruis-render-opengl
                opros
                setka
                tml
            LINUX_ONLY_DEPENDENCIES
                PkgConfig::gtk4
                PkgConfig::x11
            NO_EXPORT
        )

        if(APPLE)
            # link to Cocoa framework
            target_link_libraries(${PROJECT_NAME}-opengl
                PRIVATE
                    # Link the Cocoa framework directly using the -framework flag string.
                    # The quotes are important so CMake passes it as a single linker argument.
                    "-framework Cocoa"
            )

            # TODO: Define the GL_SILENCE_DEPRECATION macro to silence OpenGL deprecation warnings on Apple platforms. Need to move to Metal eventually.
            target_compile_definitions(${PROJECT_NAME}-opengl PRIVATE GL_SILENCE_DEPRECATION)

            # TODO: some stuff (e.g. NSOpenGLContext) is deprecated on MacOS, so suppress the warnings for now. Need to use new APIs eventually.
            target_compile_options(${PROJECT_NAME}-opengl PRIVATE -Wno-deprecated-declarations)
        endif()
    endif()

    if(ruisapp_build_metal_variant)
        myci_declare_library(${PROJECT_NAME}-metal
            SOURCES
                ${srcs}
            PUBLIC_INCLUDE_DIRECTORIES
                ../../src
            PREPROCESSOR_DEFINITIONS
                "RUISAPP_RENDER_METAL"
            DEPENDENCIES
                nitki
                ruis
                ruis-render-metal
                opros
                setka
                tml
            LINUX_ONLY_DEPENDENCIES
                PkgConfig::gtk4
                PkgConfig::x11
            NO_EXPORT
        )

        if(APPLE AND NOT IOS)
            # link the Metal and Cocoa frameworks (MacOS)
            target_link_libraries(${PROJECT_NAME}-metal
                PRIVATE
                    "-framework Cocoa"
                    "-framework Metal"
                    "-framework MetalKit"
            )
        endif()

        if(IOS)
            # link the iOS frameworks
            target_link_libraries(${PROJECT_NAME}-metal
                PRIVATE
                    "-framework Foundation"
                    "-framework UIKit"
                    "-framework Metal"
                    "-framework MetalKit"
            )
        endif()
    endif()

    if(ruisapp_build_opengles_variant)
        myci_declare_library(${PROJECT_NAME}-opengles
            SOURCES
                ${srcs}
            PUBLIC_INCLUDE_DIRECTORIES
                ../../src
            INSTALL_INCLUDE_DIRECTORIES
                ${ruisapp_opengles_install_include_directory}
            PREPROCESSOR_DEFINITIONS
                "RUISAPP_RENDER_OPENGLES"
            DEPENDENCIES
                nitki
                ruis
                ruis-render-opengles
                opros
                setka
                tml
            LINUX_ONLY_DEPENDENCIES
                PkgConfig::gtk4
                PkgConfig::x11
                PkgConfig::egl
            WINDOWS_ONLY_DEPENDENCIES
                unofficial-angle/unofficial::angle::libEGL
            NO_EXPORT
        )

        if(IOS)
            target_link_libraries(${PROJECT_NAME}-opengles
                PRIVATE
                    # Link the iOS frameworks directly using the -framework flag string.
                    # The quotes are important so CMake passes it as a single linker argument.
                    "-framework Foundation"
                    "-framework UIKit"
                    "-framework GLKit" # for GLKViewController
            )

            # TODO: Define the GLES_SILENCE_DEPRECATION macro to silence OpenGL ES deprecation warnings on Apple platforms. Need to move to Metal eventually.
            target_compile_definitions(${PROJECT_NAME}-opengles PRIVATE GLES_SILENCE_DEPRECATION)

            # TODO: some stuff (e.g. UI_USER_INTERFACE_IDIOM) is deprecated on iOS, so suppress the warnings for now. Need to use new APIs eventually.
            target_compile_options(${PROJECT_NAME}-opengles PRIVATE -Wno-deprecated-declarations)
        endif()
    endif()

    if(ruisapp_build_vulkan_variant)
        myci_declare_library(${PROJECT_NAME}-vulkan
            SOURCES
                ${srcs}
            PUBLIC_INCLUDE_DIRECTORIES
                ../../src
            INSTALL_INCLUDE_DIRECTORIES
                ${ruisapp_vulkan_install_include_directory}
            PREPROCESSOR_DEFINITIONS
                "RUISAPP_RENDER_VULKAN"
            DEPENDENCIES
                nitki
                ruis
                ruis-render-vulkan
                opros
                setka
                tml
            NO_EXPORT
        )

        if(APPLE)
            if(IOS)
                # link the iOS frameworks; the vulkan glue uses CAMetalLayer and CADisplayLink
                # from QuartzCore (unlike the metal variant it does not use MetalKit, so
                # QuartzCore must be linked explicitly);
                # the Vulkan loader and the MoltenVK ICD are provided at runtime
                target_link_libraries(${PROJECT_NAME}-vulkan
                    PRIVATE
                        "-framework Foundation"
                        "-framework UIKit"
                        "-framework Metal"
                        "-framework QuartzCore"
                )
            else()
                # link the Cocoa and Metal frameworks (macOS; the vulkan glue uses CAMetalLayer;
                # the Vulkan loader and the MoltenVK ICD are provided at runtime)
                target_link_libraries(${PROJECT_NAME}-vulkan
                    PRIVATE
                        "-framework Cocoa"
                        "-framework Metal"
                        "-framework QuartzCore"
                )
            endif()
        endif()
    endif()

    if(ruisapp_build_directx_variant)
        myci_declare_library(${PROJECT_NAME}-directx
            SOURCES
                ${srcs}
            PUBLIC_INCLUDE_DIRECTORIES
                ../../src
            INSTALL_INCLUDE_DIRECTORIES
                ${ruisapp_directx_install_include_directory}
            PREPROCESSOR_DEFINITIONS
                "RUISAPP_RENDER_DIRECTX"
            DEPENDENCIES
                nitki
                ruis
                ruis-render-directx
                opros
                setka
                tml
            NO_EXPORT
        )

        # link the Windows SDK DirectX 12 libraries (not available via vcpkg)
        target_link_libraries(${PROJECT_NAME}-directx PRIVATE d3d12 dxgi d3dcompiler)
    endif()
endif()

# ====================
# === export ===

if(LINUX)
    myci_export(
        TARGETS
            ${PROJECT_NAME}-opengl-xorg
            ${PROJECT_NAME}-opengles-xorg
            ${PROJECT_NAME}-opengles-wayland
            ${PROJECT_NAME}-opengl-sdl
            ${PROJECT_NAME}-opengles-sdl
            ${PROJECT_NAME}-vulkan-xorg
            ${PROJECT_NAME}-vulkan-wayland
    )
else()
    set(ruisapp_export_targets)
    if(ruisapp_build_opengl_variant)
        list(APPEND ruisapp_export_targets ${PROJECT_NAME}-opengl)
    endif()
    if(ruisapp_build_opengles_variant)
        list(APPEND ruisapp_export_targets ${PROJECT_NAME}-opengles)
    endif()
    if(ruisapp_build_metal_variant)
        list(APPEND ruisapp_export_targets ${PROJECT_NAME}-metal)
    endif()
    if(ruisapp_build_vulkan_variant)
        list(APPEND ruisapp_export_targets ${PROJECT_NAME}-vulkan)
    endif()
    if(ruisapp_build_directx_variant)
        list(APPEND ruisapp_export_targets ${PROJECT_NAME}-directx)
    endif()
    myci_export(
        TARGETS
            ${ruisapp_export_targets}
    )
endif()

# ====================
# === ruis_probe CLI tool ===

# ruis_probe is a command line client tool for the ruisapp probe server.
# It does not depend on the ruisapp library itself, it only talks to the
# probe server over TCP, so it only needs tml/setka/opros/utki/clargs libs.
# It is not built on iOS, Android and Emscripten, as the probe server is not
# available on those platforms (see src/ruisapp/probe_server.cpp).
if(NOT IOS AND NOT ANDROID AND NOT EMSCRIPTEN)
    set(probe_srcs)
    myci_add_source_files(probe_srcs
        DIRECTORY
            ../../src/probe
        RECURSIVE
    )

    myci_declare_application(ruis_probe
        SOURCES
            ${probe_srcs}
        DEPENDENCIES
            clargs
            tml
            setka
            opros
    )
endif()

# =================
# === test apps ===

set(app_srcs)
myci_add_source_files(app_srcs
    DIRECTORY
        ../../tests/app/src
    RECURSIVE
)
# Declare a GUI test app for the given ruisapp-<renderer>-<backend> library variant.
function(ruisapp_declare_test_app renderer backend)
    set(test_app_name "${PROJECT_NAME}-${renderer}-${backend}-test")
    myci_declare_application(${test_app_name}
        GUI
        SOURCES
            ${app_srcs}
        RESOURCE_DIRECTORY
            ../../tests/app/res
        DEPENDENCIES
            ${PROJECT_NAME}::${PROJECT_NAME}-${renderer}-${backend}
    )
endfunction()

if(LINUX)
    # On Linux there is a test app for every ruisapp-<renderer>-<backend> variant,
    # named <library-name>-test.
    ruisapp_declare_test_app(opengl xorg)
    ruisapp_declare_test_app(opengles xorg)
    ruisapp_declare_test_app(opengles wayland)
    ruisapp_declare_test_app(opengl sdl)
    ruisapp_declare_test_app(opengles sdl)
    ruisapp_declare_test_app(vulkan xorg)
    ruisapp_declare_test_app(vulkan wayland)
else()
    if(ruisapp_build_opengl_variant)
        myci_declare_application(${PROJECT_NAME}-opengl-test
            GUI
            SOURCES
                ${app_srcs}
            RESOURCE_DIRECTORY
                ../../tests/app/res
            DEPENDENCIES
                ruisapp::ruisapp-opengl
        )

        if(APPLE)
            set_target_properties(${PROJECT_NAME}-opengl-test PROPERTIES
                XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "io.github.cppfw.ruisapp-opengl-test"
            )
        endif()
    endif()

    if(ruisapp_build_opengles_variant)
        myci_declare_application(${PROJECT_NAME}-opengles-test
            GUI
            SOURCES
                ${app_srcs}
            RESOURCE_DIRECTORY
                ../../tests/app/res
            DEPENDENCIES
                ruisapp::ruisapp-opengles
        )

        if(APPLE)
            set_target_properties(${PROJECT_NAME}-opengles-test PROPERTIES
                MACOSX_BUNDLE_GUI_IDENTIFIER "io.github.cppfw.${PROJECT_NAME}-opengles-test"    
                XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "io.github.cppfw.${PROJECT_NAME}-opengles-test"
                XCODE_ATTRIBUTE_DEVELOPMENT_TEAM "948FQ58W9M"
                XCODE_ATTRIBUTE_CODE_SIGN_STYLE "Automatic"
            )

            if(IOS)
                # use a custom Info.plist which declares a launch screen; without a launch screen
                # ios runs the app in a small compatibility mode (320x480pt) scaled to the screen
                # instead of natively filling the whole screen
                set_target_properties(${PROJECT_NAME}-opengles-test PROPERTIES
                    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/ios_info.plist.in"
                )
            endif()
        endif()
    endif()

    if(ruisapp_build_metal_variant)
        myci_declare_application(${PROJECT_NAME}-metal-test
            GUI
            SOURCES
                ${app_srcs}
            RESOURCE_DIRECTORY
                ../../tests/app/res
            DEPENDENCIES
                ruisapp::${PROJECT_NAME}-metal
        )

        if(APPLE)
            set_target_properties(${PROJECT_NAME}-metal-test PROPERTIES
                MACOSX_BUNDLE_GUI_IDENTIFIER "io.github.cppfw.${PROJECT_NAME}-metal-test"
                XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "io.github.cppfw.${PROJECT_NAME}-metal-test"
            )

            if(IOS)
                # use a custom Info.plist which declares a launch screen; without a launch screen
                # ios runs the app in a small compatibility mode (320x480pt) scaled to the screen
                # instead of natively filling the whole screen
                set_target_properties(${PROJECT_NAME}-metal-test PROPERTIES
                    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/ios_info.plist.in"
                )
            endif()
        endif()
    endif()

    if(ruisapp_build_vulkan_variant)
        # On iOS there is no system-wide Vulkan installation: the Vulkan loader
        # only finds implementations through ICD manifests or
        # VK_ICD_FILENAMES / VK_DRIVER_FILES. MoltenVK provides the Vulkan
        # implementation (over Metal), so the matching MoltenVK.framework slice
        # is embedded into the app bundle and pointed at via VK_ICD_FILENAMES
        # by the glue (see application.cxx).
        function(ruisapp_bundle_moltenvk target)
            set(moltenvk_dir ${CMAKE_BINARY_DIR}/_moltenvk)
            set(moltenvk_archive ${moltenvk_dir}/MoltenVK-all.tar)

            if(NOT EXISTS ${moltenvk_archive})
                file(MAKE_DIRECTORY ${moltenvk_dir})
                file(DOWNLOAD
                    https://github.com/KhronosGroup/MoltenVK/releases/download/v1.4.2/MoltenVK-all.tar
                    ${moltenvk_archive}
                    TLS_VERIFY ON
                    STATUS moltenvk_download_status
                    EXPECTED_HASH
                        SHA256=562a15a29bc358446a56a4091c5f7e08f604184187c1d34f712148b61ef17276
                )
                list(GET moltenvk_download_status 0 moltenvk_download_result)
                if(NOT moltenvk_download_result EQUAL 0)
                    message(FATAL_ERROR "failed to download MoltenVK archive: ${moltenvk_download_status}")
                endif()
            endif()

            # The ios build presets cross-build with `xcodebuild -sdk
            # iphonesimulator` (build-time nativeToolOptions), so
            # CMAKE_OSX_SYSROOT does not distinguish simulator from device
            # builds; the slice is selected explicitly instead. The simulator
            # slice is the default; pass -DRUISAPP_MOLTENVK_SLICE=ios-arm64
            # for device builds.
            set(RUISAPP_MOLTENVK_SLICE "ios-arm64_x86_64-simulator" CACHE STRING "MoltenVK xcframework slice to embed in the ios app bundle")
            if(NOT RUISAPP_MOLTENVK_SLICE MATCHES "^(ios-arm64_x86_64-simulator|ios-arm64)$")
                message(FATAL_ERROR "invalid RUISAPP_MOLTENVK_SLICE: ${RUISAPP_MOLTENVK_SLICE}")
            endif()

            set(moltenvk_slice ${RUISAPP_MOLTENVK_SLICE})
            set(moltenvk_framework
                ${moltenvk_dir}/MoltenVK/MoltenVK/dynamic/MoltenVK.xcframework/${moltenvk_slice}/MoltenVK.framework
            )
            if(NOT EXISTS ${moltenvk_framework}/MoltenVK)
                # extract only the needed slice, the archive contains all platforms
                execute_process(
                    COMMAND ${CMAKE_COMMAND} -E chdir ${moltenvk_dir}
                        tar -xf ${moltenvk_archive}
                        MoltenVK/MoltenVK/dynamic/MoltenVK.xcframework/${moltenvk_slice}
                    RESULT_VARIABLE moltenvk_extract_result
                )
                if(NOT moltenvk_extract_result EQUAL 0)
                    message(FATAL_ERROR "failed to extract MoltenVK ${moltenvk_slice} slice from ${moltenvk_archive}")
                endif()
            endif()
            if(NOT EXISTS ${moltenvk_framework}/MoltenVK)
                message(FATAL_ERROR "moltenvk: ${moltenvk_slice} framework not found at ${moltenvk_framework}")
            endif()

            # The Vulkan loader discovers implementations through ICD manifests
            # (json), never through bare library paths, so ship a manifest next
            # to the framework; the relative library path is resolved by the
            # loader against the manifest's own directory. The loader skips
            # manifests without an 'api_version', so pin the Vulkan version
            # reported by the MoltenVK release above.
            set(moltenvk_icd_manifest ${CMAKE_CURRENT_BINARY_DIR}/MoltenVK_icd.json)
            file(WRITE ${moltenvk_icd_manifest}
                "{\n"
                "    \"file_format_version\": \"1.0.0\",\n"
                "    \"ICD\": {\n"
                "        \"library_path\": \"../../Frameworks/MoltenVK.framework/MoltenVK\",\n"
                "        \"api_version\": \"1.4.357\"\n"
                "    }\n"
                "}\n"
            )

            add_custom_command(TARGET ${target} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_directory
                    ${moltenvk_framework}
                    $<TARGET_BUNDLE_DIR:${target}>/Frameworks/MoltenVK.framework
                COMMAND ${CMAKE_COMMAND} -E make_directory
                    $<TARGET_BUNDLE_DIR:${target}>/vulkan/icd.d
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    ${moltenvk_icd_manifest}
                    $<TARGET_BUNDLE_DIR:${target}>/vulkan/icd.d/MoltenVK.json
                # the copied dylib must be signed, otherwise the loader refuses
                # to dlopen it into the (ad-hoc signed) app process
                COMMAND codesign --force --sign -
                    $<TARGET_BUNDLE_DIR:${target}>/Frameworks/MoltenVK.framework
            )
        endfunction()

        myci_declare_application(${PROJECT_NAME}-vulkan-test
            GUI
            SOURCES
                ${app_srcs}
            RESOURCE_DIRECTORY
                ../../tests/app/res
            DEPENDENCIES
                ruisapp::${PROJECT_NAME}-vulkan
        )

        if(APPLE)
            set_target_properties(${PROJECT_NAME}-vulkan-test PROPERTIES
                MACOSX_BUNDLE_GUI_IDENTIFIER "io.github.cppfw.${PROJECT_NAME}-vulkan-test"
                XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "io.github.cppfw.${PROJECT_NAME}-vulkan-test"
            )

            if(IOS)
                # use a custom Info.plist which declares a launch screen; without a launch screen
                # ios runs the app in a small compatibility mode (320x480pt) scaled to the screen
                # instead of natively filling the whole screen
                set_target_properties(${PROJECT_NAME}-vulkan-test PROPERTIES
                    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/ios_info.plist.in"
                )

                ruisapp_bundle_moltenvk(${PROJECT_NAME}-vulkan-test)
            endif()
        endif()
    endif()

    if(ruisapp_build_directx_variant)
        myci_declare_application(${PROJECT_NAME}-directx-test
            GUI
            SOURCES
                ${app_srcs}
            RESOURCE_DIRECTORY
                ../../tests/app/res
            DEPENDENCIES
                ruisapp::${PROJECT_NAME}-directx
        )
    endif()
endif()
