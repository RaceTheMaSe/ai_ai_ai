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

