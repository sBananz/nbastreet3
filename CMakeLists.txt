cmake_minimum_required(VERSION 3.20)

# ============================================================================
# NBA Street V3 (Xbox, NTSC) - static recompilation (STREETV3NX: Switch port)
#
# Built on the xboxrecomp toolkit, streetv3nx branch (a worktree of
# C:\xboxrecomp branched from nbasv2nx @ 85a8f75, itself from ssx3nx:
# page-map guest memory, NVK Vulkan renderer, audout APU backend, Switch
# save/file layer, EA engine fixes). Host code from NBASV2-recomp.
#
#   Switch:  ./build_switch.sh (Docker + devkitPro), see docs/building.md
#   lifted code: scripts/regen.sh -> generated/
# ============================================================================

project(streetv3_recomp C)

set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
add_compile_definitions(WIN32_LEAN_AND_MEAN NOMINMAX)

set(XBOXRECOMP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../xboxrecomp-streetv3nx" CACHE PATH
    "Path to the xboxrecomp toolkit (the streetv3nx worktree)")

# Nintendo Switch: devkitPro's toolchain file sets NINTENDO_SWITCH and
# -D__SWITCH__.
if(NINTENDO_SWITCH)
    # Vulkan (vkr on mesa-switch NVK) needs NVK_SDK; without one the build has
    # the software rasteriser only (-DSTREETV3_VULKAN=OFF forces that).
    set(NVK_SDK "" CACHE PATH "mesa-switch NVK install prefix (portlibs/switch of the NVK SDK)")
    if(EXISTS "${NVK_SDK}/lib/cmake/Vulkan/VulkanConfig.cmake")
        set(_streetv3nx_vk_default ON)
    else()
        set(_streetv3nx_vk_default OFF)
    endif()
    option(STREETV3_VULKAN "Build the Vulkan renderer" ${_streetv3nx_vk_default})
    # The toolkit's input layer links SDL2: found here and made global so every
    # subdirectory sees the same targets; with NVK its static link list gets
    # mesa-switch's EGL/glapi instead of devkitPro's Mesa 20.1 (they clash).
    find_package(SDL2 REQUIRED)
    foreach(_t SDL2::SDL2-static SDL2::SDL2 SDL2::SDL2main)
        if(TARGET ${_t})
            get_target_property(_aliased ${_t} ALIASED_TARGET)
            if(NOT _aliased)
                set_target_properties(${_t} PROPERTIES IMPORTED_GLOBAL TRUE)
            endif()
        endif()
    endforeach()
    if(STREETV3_VULKAN AND TARGET SDL2::SDL2-static AND EXISTS "${NVK_SDK}/lib/libEGL.a")
        get_target_property(_sdl_libs SDL2::SDL2-static INTERFACE_LINK_LIBRARIES)
        set(_sdl_new "")
        foreach(l IN LISTS _sdl_libs)
            if(l STREQUAL "EGL" OR l STREQUAL "-lEGL")
                list(APPEND _sdl_new "${NVK_SDK}/lib/libEGL.a")
            elseif(l STREQUAL "glapi" OR l STREQUAL "-lglapi")
                list(APPEND _sdl_new "${NVK_SDK}/lib/libglapi.a")
            elseif(NOT (l STREQUAL "drm_nouveau" OR l STREQUAL "-ldrm_nouveau"))
                list(APPEND _sdl_new "${l}")
            endif()
        endforeach()
        set_target_properties(SDL2::SDL2-static PROPERTIES INTERFACE_LINK_LIBRARIES "${_sdl_new}")
    endif()
    # The game's x86 registers in CPU registers w19-w26 instead of __thread
    # variables (xboxrecomp src/kernel/xbox_guest_regs.h). Every C file gets
    # the header first so none uses those registers for anything else.
    option(STREETV3NX_GUEST_REGS "Keep the game's x86 registers in CPU registers" ON)
    if(STREETV3NX_GUEST_REGS)
        add_compile_definitions(XBOX_GUEST_REGS=1)
        add_compile_options("$<$<COMPILE_LANGUAGE:C>:-include${XBOXRECOMP_DIR}/src/kernel/xbox_guest_regs.h>")
    endif()
endif()

# The toolkit: all runtime libraries behind the 'xboxrecomp' umbrella target.
add_subdirectory(${XBOXRECOMP_DIR} ${CMAKE_BINARY_DIR}/xboxrecomp)

# ── Lifted game code (scripts/regen.sh) ───────────────────────────────────
file(GLOB RECOMP_GEN_SOURCES CONFIGURE_DEPENDS "generated/*.c")
if(NOT RECOMP_GEN_SOURCES)
    message(FATAL_ERROR
        "generated/ is empty: the lifted game code has not been made yet "
        "(scripts/regen.sh, from your own game/default.xbe).")
endif()

set(GAME_SOURCES
    src/main.c
    src/log.c
    src/recomp_manual.c
    src/streetv3_overrides.c
    src/streetv3_game.c
    src/guest_prof.c
    src/button_icons.c
    src/switch_text.c
)
# src/button_icons.c: V3's own Switch prompts (the renderer repaints the Xbox
# icon textures as they are created; no file patching). Not carried over from
# NBASV2NX (title-specific): its fe/xacommon.bin atlas patch
# (-DSTREETV3NX_HAVE_ICONS, main.c). The Pro Controller picture is V3's own
# (button_icons.c, 256x256 DXT3 by hash); src/switch_text.c patches
# fe/locale.viv.
if(NINTENDO_SWITCH)
    # The libnx host layer. No SIGSEGV MMIO traps: guest device accesses are
    # checked through the page map (XBOX_PAGEMAP).
    list(APPEND GAME_SOURCES src/switch/nx_platform.c)
elseif(NOT WIN32)
    list(APPEND GAME_SOURCES src/mmio_posix.c)
endif()

if(WIN32)
    add_executable(${PROJECT_NAME} WIN32 ${GAME_SOURCES} ${RECOMP_GEN_SOURCES})
else()
    add_executable(${PROJECT_NAME} ${GAME_SOURCES} ${RECOMP_GEN_SOURCES})
endif()

add_custom_target(streetv3_build_info
    COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR} -DOUT=${CMAKE_BINARY_DIR}/build_info.h
            -P ${CMAKE_SOURCE_DIR}/cmake/build_info.cmake
    BYPRODUCTS ${CMAKE_BINARY_DIR}/build_info.h
    VERBATIM)
add_dependencies(${PROJECT_NAME} streetv3_build_info)

target_link_libraries(${PROJECT_NAME} PRIVATE xboxrecomp)
target_include_directories(${PROJECT_NAME} PRIVATE
    ${CMAKE_BINARY_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/generated
    ${XBOXRECOMP_DIR}/include
    ${XBOXRECOMP_DIR}/src
)

if(WIN32)
    target_link_libraries(${PROJECT_NAME} PRIVATE d3d11 dxgi dxguid xinput winmm dbghelp)
elseif(NINTENDO_SWITCH)
    # assets/pro_controller.png built in (the controller picture, src/button_icons.c),
    # read with libpng (devkitPro portlibs).
    set(_pro_png "${CMAKE_CURRENT_SOURCE_DIR}/assets/pro_controller.png")
    add_custom_command(OUTPUT ${CMAKE_BINARY_DIR}/pro_controller_png.c
        COMMAND ${CMAKE_COMMAND} -DIN=${_pro_png} -DOUT=${CMAKE_BINARY_DIR}/pro_controller_png.c
                -DNAME=streetv3_pro_png -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_file.cmake
        DEPENDS ${_pro_png} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_file.cmake
        VERBATIM)
    target_sources(${PROJECT_NAME} PRIVATE ${CMAKE_BINARY_DIR}/pro_controller_png.c)
    target_compile_definitions(${PROJECT_NAME} PRIVATE STREETV3NX_HAVE_PNG=1)
    set_source_files_properties(src/button_icons.c PROPERTIES INCLUDE_DIRECTORIES
        "$ENV{DEVKITPRO}/portlibs/switch/include;/opt/devkitpro/portlibs/switch/include")
    target_link_directories(${PROJECT_NAME} PRIVATE
        $ENV{DEVKITPRO}/portlibs/switch/lib /opt/devkitpro/portlibs/switch/lib)
    target_link_libraries(${PROJECT_NAME} PRIVATE png z)
    # libnx (and newlib): no libdl, no -rdynamic (crash addresses are read
    # with STREETV3NX.sym beside the .nro, written below).
    target_link_libraries(${PROJECT_NAME} PRIVATE nx m)
    # The lifted code and the host sources were written for x86 hosts.
    target_compile_options(${PROJECT_NAME} PRIVATE -Wno-int-conversion
        -Wno-incompatible-pointer-types -fno-strict-aliasing -fwrapv)
    # The lifted code at -O3 (after the build type's -O2, so it wins). No
    # -ffast-math: float stays IEEE-754.
    option(STREETV3NX_GEN_O3 "Build generated/*.c at -O3" ON)
    if(STREETV3NX_GEN_O3)
        set_source_files_properties(${RECOMP_GEN_SOURCES} PROPERTIES COMPILE_OPTIONS "-O3")
    endif()
else()
    target_link_libraries(${PROJECT_NAME} PRIVATE m pthread dl)
    target_link_options(${PROJECT_NAME} PRIVATE -rdynamic)
endif()

# Vulkan renderer for the NV2A executor (RECOMP_GPU=vk).
if(NOT NINTENDO_SWITCH)
    option(STREETV3_VULKAN "Build the Vulkan renderer" ON)
endif()
if(STREETV3_VULKAN)
    add_subdirectory(src/vk ${CMAKE_BINARY_DIR}/vk)
    target_sources(${PROJECT_NAME} PRIVATE src/vk/vkr_backend.c src/vk/vkr_hdtex.c)
    target_include_directories(${PROJECT_NAME} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src/vk ${XBOXRECOMP_DIR}/src/kernel)
    target_link_libraries(${PROJECT_NAME} PRIVATE vkr)
    target_compile_definitions(${PROJECT_NAME} PRIVATE STREETV3_VULKAN=1)
endif()

if(MSVC)
    target_link_options(${PROJECT_NAME} PRIVATE /LARGEADDRESSAWARE /MAP)
    target_compile_options(${PROJECT_NAME} PRIVATE /bigobj /d2ReducedOptimizeHugeFunctions)
endif()

# ── Nintendo Switch: STREETV3NX.nro ─────────────────────────────────────────
# No launcher on the console: "NBA Street V3 env.txt" beside the .nro
# replaces it (src/switch/nx_platform.c).
if(NINTENDO_SWITCH)
    # The release, shown on the Homebrew Menu. Not a cache variable: a cache
    # entry keeps its first value, so an existing build folder would go on
    # showing the old release.
    set(STREETV3NX_VERSION "0.0.1")
    nx_generate_nacp(streetv3nx.nacp
        NAME "NBA Street V3 (STREETV3NX)"
        AUTHOR "STREETV3NX contributors"
        VERSION "${STREETV3NX_VERSION}")
    set(_nro_icon "")
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/assets/switch/icon.jpg")
        set(_nro_icon ICON "${CMAKE_CURRENT_SOURCE_DIR}/assets/switch/icon.jpg")
    endif()
    nx_create_nro(${PROJECT_NAME}
        OUTPUT "${CMAKE_BINARY_DIR}/STREETV3NX.nro"
        NACP streetv3nx.nacp
        ${_nro_icon})
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND sh -c "\"$0\" -n -S --defined-only \"$1\" | grep ' [TtWw] ' > \"$2\""
                "${CMAKE_NM}" "$<TARGET_FILE:${PROJECT_NAME}>" "${CMAKE_BINARY_DIR}/STREETV3NX.sym"
        VERBATIM)
endif()
