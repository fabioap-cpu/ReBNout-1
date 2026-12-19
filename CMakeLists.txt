# Burnout 2 (original Xbox), statically recompiled

cmake_minimum_required(VERSION 3.25)
project(Burnout2 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# the SDK: sdk/ here, two folders up inside the SDK's templates, a checkout beside this repository, else downloaded
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/sdk/cmake/XbeRecomp.cmake)
    set(SDK ${CMAKE_CURRENT_SOURCE_DIR}/sdk)
elseif(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/XbeRecomp.cmake)
    set(SDK ${CMAKE_CURRENT_SOURCE_DIR}/../..)
elseif(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/../XboxXBE-Recomp/cmake/XbeRecomp.cmake)
    set(SDK ${CMAKE_CURRENT_SOURCE_DIR}/../XboxXBE-Recomp)
else()
    include(FetchContent)
    FetchContent_Declare(xbe_sdk GIT_REPOSITORY https://github.com/TGP482/XboxXBE-Recomp.git GIT_TAG main)
    FetchContent_MakeAvailable(xbe_sdk)
    set(SDK ${xbe_sdk_SOURCE_DIR})
endif()
include(${SDK}/cmake/XbeRecomp.cmake)

file(GLOB XBE_HOST_SOURCES CONFIGURE_DEPENDS src/*/*.cpp)
list(FILTER XBE_HOST_SOURCES EXCLUDE REGEX "/src/game/")

# partitions as xbe_symbols wrote them into config/game.toml
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS config/game.toml)
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/config/game.toml)
    file(STRINGS config/game.toml GAME_PARTITIONS REGEX "^partitions *=")
    string(REGEX MATCH "[0-9]+" GAME_PARTITIONS "${GAME_PARTITIONS}")
endif()
# no config yet: build.bat writes it with xbe_symbols, the change reconfigures
if(NOT GAME_PARTITIONS)
    set(GAME_PARTITIONS 8)
endif()

# target name = GAME_EXE in build.bat, xbe = GAME_XBE
add_xbe_image(Burnout2 default.xbe game.toml ${GAME_PARTITIONS} game)


set_property(TARGET Burnout2_code APPEND PROPERTY LINK_DEPENDS "$<TARGET_FILE:Burnout2>")

option(BO2_NATIVE_RENDERER "Build the European native renderer and matching game module" ON)
if(BO2_NATIVE_RENDERER)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    include(scripts/native-shaders.cmake)
    target_compile_definitions(Burnout2 PRIVATE BO2_NATIVE_RENDERER=1)
    set(native_dir "${CMAKE_CURRENT_BINARY_DIR}/native-game")
    set(generated_dir "${CMAKE_CURRENT_SOURCE_DIR}/generated/game")
    get_target_property(game_sources Burnout2_code SOURCES)
    foreach(part IN ITEMS 16 22 23 54 55)
        set(file "x86_recomp.${part}.cpp")
        list(APPEND originals "${generated_dir}/${file}")
        list(APPEND transformed "${native_dir}/${file}")
        list(REMOVE_ITEM game_sources "${generated_dir}/${file}")
    endforeach()
    file(SHA1 "${CMAKE_CURRENT_SOURCE_DIR}/assets/default.xbe" native_xbe)
    if(NOT native_xbe STREQUAL "4ef65eb6f21552fe442417ce0708873f292bb0fd")
        message(FATAL_ERROR "The native geometry paths require Burnout 2 Europe")
    endif()
    set(plan "${native_dir}/bo2_geometry.inc")
    add_custom_command(OUTPUT ${transformed} "${plan}"
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/scripts/prepare-indexed.py" --output "${native_dir}"
        DEPENDS recompile_Burnout2 ${originals} "${CMAKE_CURRENT_SOURCE_DIR}/scripts/prepare-indexed.py"
        VERBATIM)
    add_custom_target(bo2_geometry DEPENDS "${plan}")
    add_dependencies(Burnout2 bo2_geometry)
    target_include_directories(Burnout2 PRIVATE "${native_dir}")
    set_property(TARGET Burnout2_code PROPERTY SOURCES ${game_sources} ${transformed})
endif()
