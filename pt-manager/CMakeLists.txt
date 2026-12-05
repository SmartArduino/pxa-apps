cmake_minimum_required(VERSION 3.20)
project(pt_manager LANGUAGES C CXX)
list(APPEND CMAKE_MODULE_PATH "${PXA_CMAKE_MODULE_DIR}")
set(PXA_COROUTINE_SLOT_BYTES 2048)
set(PXA_COROUTINE_SLOT_COUNT 16)
include(PxaGuest)
pxa_add_app(pxa_main COMPONENT_ID main SOURCES main.cpp preview.cpp ../common/transfer/transfer.cpp ../bilibili/vendor/qrcodegen/qrcodegen.c)
target_link_options(pxa_main PRIVATE -Wl,-z,stack-size=65536)
set(zip_lib "../browser/vendor/zlib")
target_sources(pxa_main PRIVATE archive.cpp zip_writer.cpp image_info.cpp vendor/zlib/deflate.c vendor/zlib/trees.c vendor/zlib/zutil.c
    ${zip_lib}/inflate.c ${zip_lib}/inffast.c ${zip_lib}/inftrees.c
    ${zip_lib}/adler32.c ${zip_lib}/crc32.c)
target_compile_definitions(pxa_main PRIVATE Z_SOLO NO_GZIP ZLIB_CONST Z_TESTW=0)
target_include_directories(pxa_main PRIVATE ${zip_lib})

# Keep the control/UI code compact on small flash volumes. Codecs retain the SDK speed settings.
set_source_files_properties(main.cpp PROPERTIES COMPILE_OPTIONS "$<$<CONFIG:Release>:-Oz>")
if(NOT PXA_KEEP_WASM_DEBUG)
    target_link_options(pxa_main PRIVATE "$<$<CONFIG:Release>:-Wl,--strip-all>")
endif()
