cmake_minimum_required(VERSION 3.25)
project(corridor_sandbox LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)

set(MP_UNITS_API_CONTRACTS NONE)
add_subdirectory(external/mp-units/src)
# find_package(mp-units REQUIRED PATHS external/mp-units)
find_package(glfw3 REQUIRED)
# find_package(imgui REQUIRED)
find_package(OpenGL REQUIRED)

FetchContent_Declare(
    imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui
    GIT_TAG        v1.91.9
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(imgui)

add_library(imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp
)
target_include_directories(imgui PUBLIC
    ${imgui_SOURCE_DIR}
    ${imgui_SOURCE_DIR}/backends
)
target_link_libraries(imgui PUBLIC glfw OpenGL::GL)
add_library(imgui::imgui ALIAS imgui)

function(add_module name)
    cmake_parse_arguments(ARG "" "" "SOURCES;PUBLIC_DEPS;PRIVATE_DEPS" ${ARGN})
    if(ARG_SOURCES)
        add_library(${name} STATIC ${ARG_SOURCES})
        target_include_directories(${name} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
        target_link_libraries(${name}
            PUBLIC  ${ARG_PUBLIC_DEPS}
            PRIVATE ${ARG_PRIVATE_DEPS})
    else()
        add_library(${name} INTERFACE)
        target_include_directories(${name} INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/src)
        target_link_libraries(${name} INTERFACE ${ARG_PUBLIC_DEPS})
    endif()
endfunction()

add_module(units    PUBLIC_DEPS mp-units::mp-units)
add_module(geom     SOURCES src/geom/geom.cpp
                    PUBLIC_DEPS units)
add_module(viewport SOURCES src/viewport/camera.cpp
                    PUBLIC_DEPS units geom)
add_module(curve2d  SOURCES src/curve2d/element.cpp src/curve2d/project.cpp
                    PUBLIC_DEPS units geom)
add_module(fit2d    SOURCES src/fit2d/pipeline.cpp
                    PUBLIC_DEPS units geom curve2d)
add_module(chain2d  SOURCES src/chain2d/chain.cpp
                    PUBLIC_DEPS units geom curve2d)
add_module(doc      SOURCES src/doc/document.cpp src/doc/history.cpp
                    PUBLIC_DEPS units geom chain2d)
add_module(editor   SOURCES src/editor/session.cpp
                    PUBLIC_DEPS units geom chain2d doc)
find_package(PROJ CONFIG REQUIRED)

add_module(geo      SOURCES src/geo/spatial.cpp
                    PUBLIC_DEPS units geom
                    PRIVATE_DEPS PROJ::proj)

# OSM
find_package(Threads REQUIRED)
find_package(ZLIB REQUIRED)
find_package(BZip2 REQUIRED)
find_package(EXPAT REQUIRED)
find_path(OSMIUM_INCLUDE_DIR osmium/io/any_input.hpp REQUIRED)
find_path(PROTOZERO_INCLUDE_DIR protozero/pbf_reader.hpp REQUIRED)

add_module(io_osm   SOURCES src/io/osm/reader.cpp
                    PUBLIC_DEPS units geom)
target_include_directories(io_osm PRIVATE
    ${OSMIUM_INCLUDE_DIR}
    ${PROTOZERO_INCLUDE_DIR}
)
target_link_libraries(io_osm PRIVATE
    Threads::Threads
    ZLIB::ZLIB
    BZip2::BZip2
    EXPAT::EXPAT
)

add_executable(sandbox sandbox/main.cpp)
target_link_libraries(sandbox PRIVATE viewport editor glfw imgui::imgui fit2d io_osm geo)
