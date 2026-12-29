cmake_minimum_required(VERSION 3.28)
project(world_sim LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)


set(MP_UNITS_API_CONTRACTS NONE)
add_subdirectory(external/mp-units/src)
# find_package(mp-units CONFIG REQUIRED PATHS external/mp-units)

add_library(world_core INTERFACE)
target_include_directories(world_core INTERFACE include)
target_link_libraries(world_core INTERFACE mp-units::mp-units)
target_compile_options(world_core INTERFACE
    $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-Wall -Wextra -Werror -Wpedantic>
    $<$<CXX_COMPILER_ID:MSVC>:/W4 /WX>
)

add_executable(sim_runner src/sim/main.cpp)
target_link_libraries(sim_runner PRIVATE world_core)
option(WORLD_BUILD_VULKAN "Build Vulkan backend inside src/render_vulkan" OFF)

if(WORLD_BUILD_VULKAN)
    find_package(Vulkan REQUIRED)
    add_library(sim_render_vulkan STATIC
        src/render_vulkan/vulkan_frame.cpp
    )
    target_include_directories(sim_render_vulkan PUBLIC src/render_vulkan)
    target_link_libraries(sim_render_vulkan PUBLIC world_core Vulkan::Vulkan)

    find_program(WORLD_GLSLC glslc)
    if(WORLD_GLSLC)
        set(SHADER_OUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/shaders")
        file(MAKE_DIRECTORY "${SHADER_OUT_DIR}")
        foreach(SH patch.vert patch.frag)
            add_custom_command(
                OUTPUT "${SHADER_OUT_DIR}/${SH}.spv"
                COMMAND "${WORLD_GLSLC}"
                    "${CMAKE_CURRENT_SOURCE_DIR}/src/render_vulkan/shaders/${SH}"
                    -o "${SHADER_OUT_DIR}/${SH}.spv"
                DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/render_vulkan/shaders/${SH}"
                VERBATIM
            )
            list(APPEND WORLD_SPV_FILES "${SHADER_OUT_DIR}/${SH}.spv")
        endforeach()
        add_custom_target(world_shaders DEPENDS ${WORLD_SPV_FILES})
        add_dependencies(sim_render_vulkan world_shaders)
    endif()
    find_package(glfw3 QUIET)
    if(glfw3_FOUND)
        add_executable(patch_viewer src/sim/viewer_main.cpp)
        target_link_libraries(patch_viewer PRIVATE sim_render_vulkan glfw)
        target_compile_definitions(patch_viewer PRIVATE
            WORLD_SHADER_DIR="${CMAKE_CURRENT_BINARY_DIR}/shaders"
        )
    endif()

endif()
