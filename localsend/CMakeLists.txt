cmake_minimum_required(VERSION 3.20)
project(pxa_localsend LANGUAGES C CXX)
list(APPEND CMAKE_MODULE_PATH "${PXA_CMAKE_MODULE_DIR}")
set(PXA_COROUTINE_SLOT_BYTES 2560)
set(PXA_COROUTINE_SLOT_COUNT 32)
# Size-optimized release code and link-time optimization keep the portable
# client small enough for the internal flash on ESP boards.
set(CMAKE_C_FLAGS_RELEASE "${CMAKE_C_FLAGS_RELEASE} -Oz")
add_compile_options($<$<CONFIG:Release>:-flto>)
include(PxaGuest)

include(FetchContent)
set(ENABLE_PROGRAMS OFF CACHE BOOL "" FORCE)
set(ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(MBEDTLS_FATAL_WARNINGS OFF CACHE BOOL "" FORCE)
set(MBEDTLS_CONFIG_FILE "${CMAKE_CURRENT_SOURCE_DIR}/tls_config.h" CACHE FILEPATH "" FORCE)
FetchContent_Declare(mbedtls
    URL https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-3.6.8/mbedtls-3.6.8.tar.bz2
    URL_HASH SHA256=bc54b818e87f49c0b3281dd85d24adaede0e63b4e822e3fbd49c005a38b9595b)
FetchContent_MakeAvailable(mbedtls)
set(cjson "${CMAKE_CURRENT_SOURCE_DIR}/../xiaozhi/vendor/cjson")
pxa_add_app(pxa_main COMPONENT_ID main SOURCES main.cpp protocol.cpp tls.cpp "${cjson}/cJSON.c")
# Only distribution packages explicitly tied to a board supply this hint.
# Portable releases obtain their target from the running PXA device service.
set(board_model "$ENV{LOCALSEND_BOARD_MODEL}")
if(board_model)
    if(NOT board_model MATCHES "^[A-Za-z0-9][A-Za-z0-9 ._-]*$")
        message(FATAL_ERROR "Invalid LOCALSEND_BOARD_MODEL")
    endif()
    target_compile_definitions(pxa_main PRIVATE LOCALSEND_BOARD_MODEL="${board_model}")
endif()
target_compile_definitions(pxa_main PRIVATE CJSON_NESTING_LIMIT=16)
target_include_directories(pxa_main PRIVATE "${cjson}")
target_link_libraries(pxa_main PRIVATE mbedtls)
target_compile_options(pxa_guest_cpp PRIVATE $<$<CONFIG:Release>:-Oz>)
target_compile_options(pxa_main PRIVATE $<$<CONFIG:Release>:-Oz>)
target_link_options(pxa_main PRIVATE -Wl,-z,stack-size=524288 $<$<CONFIG:Release>:-Wl,--strip-all>)
