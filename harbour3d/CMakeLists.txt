cmake_minimum_required(VERSION 3.20)
project(harbour3d LANGUAGES C CXX)
add_library(harbour3d INTERFACE)
add_library(Harbour3D::engine ALIAS harbour3d)
target_include_directories(harbour3d INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
if(PROJECT_IS_TOP_LEVEL)
    set(PXA_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../../deps/pxa-system" CACHE PATH "PXA SDK tree")
    target_include_directories(harbour3d SYSTEM INTERFACE
        "${PXA_ROOT}/sdk/guest-cpp/include" "${PXA_ROOT}/sdk/guest-c/include" "${PXA_ROOT}/libpxa/include")
    enable_testing()
    add_executable(harbour_demo examples/beacon.cpp
        "${PXA_ROOT}/sdk/guest-cpp/src/game.cpp"
        "${PXA_ROOT}/libpxa/src/services/game_render/raster.c")
    add_executable(harbour_tests tests/engine.cpp)
    foreach(target harbour_demo harbour_tests)
        target_link_libraries(${target} PRIVATE Harbour3D::engine)
        target_compile_options(${target} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-std=c++26> -Wno-attributes)
    endforeach()
    add_test(NAME engine COMMAND harbour_tests)
    add_test(NAME beacon COMMAND harbour_demo)
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    add_test(NAME geometry COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/offline.py")
    find_program(HARBOUR_BLENDER blender)
    if(HARBOUR_BLENDER)
        add_test(NAME assets COMMAND "${HARBOUR_BLENDER}" -b --factory-startup -t 2
            --python-exit-code 1 -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/assets.py"
            -- "${CMAKE_CURRENT_BINARY_DIR}/asset-test")
    endif()
endif()
