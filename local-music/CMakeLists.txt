cmake_minimum_required(VERSION 3.20)
project(pxa_local_music LANGUAGES C CXX)
list(APPEND CMAKE_MODULE_PATH "${PXA_CMAKE_MODULE_DIR}")
set(PXA_COROUTINE_SLOT_BYTES 3072)
include(PxaGuest)
pxa_add_app(pxa_main COMPONENT_ID main SOURCES ../common/transfer/transfer.cpp ../bilibili/vendor/qrcodegen/qrcodegen.c main.cpp ../common/media/decoder.cpp)
# Favor compact UI and transfer code; the MP3 decoder keeps the SDK speed settings.
set_source_files_properties(main.cpp ../common/transfer/transfer.cpp
    PROPERTIES COMPILE_OPTIONS "$<$<CONFIG:Release>:-Os>")
target_link_options(pxa_main PRIVATE -Wl,-z,stack-size=98304)
# The generated UI template names can exceed the size of the executable code in release packages.
if(NOT PXA_KEEP_WASM_DEBUG)
    target_link_options(pxa_main PRIVATE "$<$<CONFIG:Release>:-Wl,--strip-all>")
endif()
