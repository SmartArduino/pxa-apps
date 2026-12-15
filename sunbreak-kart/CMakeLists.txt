cmake_minimum_required(VERSION 3.20)
project(pxa_sunbreak_kart LANGUAGES C CXX)
include("${CMAKE_CURRENT_LIST_DIR}/../common/cpp/Application.cmake")
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/kart_art.inc" "${CMAKE_CURRENT_BINARY_DIR}/kart_ui.inc" "${CMAKE_CURRENT_BINARY_DIR}/kart_music.inc" "${CMAKE_CURRENT_BINARY_DIR}/kart_meshes.inc"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/art/pack.py" "${CMAKE_CURRENT_BINARY_DIR}/kart_art.inc"
    DEPENDS art/pack.py art/blender/coastal_meshes.inc art/concept.jpg art/materials.jpg art/horizon.jpg art/rally-ui.png art/wordmark.png art/items.png art/controls.png art/breakwater.wav art/kart-livery.png art/driver.png art/coast-props.png
    art/feedback/bumper.s16 art/feedback/skid.s16 art/feedback/green.s16 art/feedback/item.wav art/feedback/trick.wav art/feedback/land.wav art/feedback/lap.wav VERBATIM)
pxa_add_callback_component(pxa_main COMPONENT_ID main SOURCES main.cpp audio.cpp race.cpp scene.cpp
    "${CMAKE_CURRENT_BINARY_DIR}/kart_art.inc" "${CMAKE_CURRENT_BINARY_DIR}/kart_ui.inc" "${CMAKE_CURRENT_BINARY_DIR}/kart_music.inc"
    "${CMAKE_CURRENT_BINARY_DIR}/kart_meshes.inc" ../common/pocket-play/runtime.cpp)
target_include_directories(pxa_main PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
# The previous DevKit provides the regular media stream but lacks the
# buffered PCM helpers. Keep the existing media fallback on that SDK.
file(STRINGS "${PXA_GUEST_SDK_DIR}/include/pxa_audio.h" kart_buffered_pcm
     REGEX "pxa_audio_open_pcm_buffered\\(")
if(kart_buffered_pcm)
    target_compile_definitions(pxa_main PRIVATE PXA_POCKET_BUFFERED_MUSIC=1)
endif()
target_compile_definitions(pxa_main PRIVATE PXA_POCKET_MULTI_TOUCH=1 PXA_POCKET_FILL=1 PXA_POCKET_TICK_LIMIT_MS=250 PXA_POCKET_RECORDED_AUDIO=1 PXA_POCKET_SERVICES=1 PXA_POCKET_STUDIO=1 PXA_POCKET_LANDSCAPE=1 PXA_POCKET_CUSTOM_MENU=1)
target_compile_definitions(pxa_main PRIVATE PXA_POCKET_CONTROLLER_AXES=1 PXA_POCKET_TICK_INTERVAL_US=16667)
target_link_options(pxa_main PRIVATE -Wl,-z,stack-size=65536)

target_compile_options(pxa_main PRIVATE -Os)
set_property(TARGET pxa_main PROPERTY INTERPROCEDURAL_OPTIMIZATION TRUE)
set_property(TARGET pxa_guest_cpp PROPERTY INTERPROCEDURAL_OPTIMIZATION TRUE)
target_compile_options(pxa_guest_cpp PRIVATE -Oz)
target_link_options(pxa_main PRIVATE -Wl,--lto-O2)
target_link_libraries(pxa_main PRIVATE c-printscan-no-floating-point)
# Keep the per-pixel geometry and sampling paths optimized for the embedded CPU.
set_source_files_properties(scene.cpp PROPERTIES COMPILE_OPTIONS "-O3;-ffp-contract=fast;-fbuiltin")
