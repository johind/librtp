cmake_minimum_required(VERSION 3.21)

# The header holds the version.
file(STRINGS ${CMAKE_CURRENT_LIST_DIR}/include/rtp/rtp.h RTP_VERSION_LINES
     REGEX "^#define RTP_VERSION_(MAJOR|MINOR|PATCH) ")
foreach(part MAJOR MINOR PATCH)
    string(REGEX REPLACE ".*#define RTP_VERSION_${part} ([0-9]+).*" "\\1" RTP_VERSION_${part}
                         "${RTP_VERSION_LINES}")
endforeach()

project(librtp VERSION ${RTP_VERSION_MAJOR}.${RTP_VERSION_MINOR}.${RTP_VERSION_PATCH} LANGUAGES C)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(CheckCSourceCompiles)

option(RTP_ENABLE_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(RTP_BUILD_FUZZER "Build the parser fuzz target" OFF)
# Consumers that add librtp as a subdirectory do not get these targets, whose names would
# collide with their own.
option(RTP_BUILD_DEVELOPER_TARGETS "Build the format, format-check, and static-analysis targets"
       ${PROJECT_IS_TOP_LEVEL})

add_library(rtp src/rtp.c)
add_library(rtp::rtp ALIAS rtp)

target_compile_features(rtp PUBLIC c_std_17)
target_include_directories(rtp
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

set_target_properties(rtp
    PROPERTIES C_VISIBILITY_PRESET hidden
               VERSION ${PROJECT_VERSION}
               # Any 0.x release may break the ABI, so before 1.0 the minor version is part of it.
               SOVERSION ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR})

if(BUILD_SHARED_LIBS)
    target_compile_definitions(rtp PUBLIC RTP_SHARED)
    target_compile_definitions(rtp PRIVATE RTP_BUILDING_LIBRARY)
endif()

# Warnings are errors only in this project's own build, so a newer compiler cannot break a
# consumer that adds librtp as a subdirectory.
function(rtp_project_options target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 $<$<BOOL:${PROJECT_IS_TOP_LEVEL}>:/WX>)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wconversion
                               -Wsign-conversion -Wshadow
                               $<$<BOOL:${PROJECT_IS_TOP_LEVEL}>:-Werror>)
    endif()

    # The fuzz build applies its own sanitizer flags.
    if(RTP_ENABLE_SANITIZERS AND NOT RTP_BUILD_FUZZER AND CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
        target_compile_options(${target} PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(${target} PUBLIC -fsanitize=address,undefined)
    endif()
endfunction()
rtp_project_options(rtp)

if(PROJECT_IS_TOP_LEVEL)
    include(CTest)
endif()
if(PROJECT_IS_TOP_LEVEL AND BUILD_TESTING)
    enable_language(CXX)

    add_executable(rtp_test tests/test_rtp.c)
    target_link_libraries(rtp_test PRIVATE rtp)
    rtp_project_options(rtp_test)
    add_test(NAME rtp_test COMMAND rtp_test)

    add_executable(rtp_compile_cpp tests/compile_cpp.cpp)
    target_link_libraries(rtp_compile_cpp PRIVATE rtp)
    set_target_properties(rtp_compile_cpp PROPERTIES CXX_STANDARD 11 CXX_STANDARD_REQUIRED ON
                                                      CXX_EXTENSIONS OFF)
    add_test(NAME rtp_compile_cpp COMMAND rtp_compile_cpp)

    add_test(
        NAME rtp_install_consumer
        COMMAND ${CMAKE_COMMAND}
            -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
            -DBUILD_DIR=${CMAKE_CURRENT_BINARY_DIR}
            -DCONFIG=$<CONFIG>
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/install_consumer.cmake)

    # End-to-end tests against independent RTP implementations, run when those are installed.
    if(UNIX)
        find_program(RTP_FFMPEG ffmpeg)
        find_program(RTP_TSHARK tshark)
        set(RTP_E2E_DIR ${CMAKE_CURRENT_BINARY_DIR}/e2e)
        file(MAKE_DIRECTORY ${RTP_E2E_DIR})

        function(rtp_add_e2e_test name tool)
            add_executable(rtp_e2e_${name} tests/e2e/${name}.c tests/e2e/e2e.c)
            target_link_libraries(rtp_e2e_${name} PRIVATE rtp)
            target_compile_definitions(rtp_e2e_${name} PRIVATE _POSIX_C_SOURCE=200809L)
            rtp_project_options(rtp_e2e_${name})
            add_test(NAME rtp_e2e_${name} COMMAND rtp_e2e_${name} ${tool} ${RTP_E2E_DIR})
            set_tests_properties(rtp_e2e_${name} PROPERTIES LABELS e2e TIMEOUT 120)
        endfunction()

        if(RTP_FFMPEG)
            rtp_add_e2e_test(ffmpeg_sends ${RTP_FFMPEG})
            rtp_add_e2e_test(ffmpeg_receives ${RTP_FFMPEG})
        else()
            message(STATUS "ffmpeg not found: skipping the ffmpeg end-to-end tests")
        endif()
        if(RTP_TSHARK)
            rtp_add_e2e_test(wireshark_dissects ${RTP_TSHARK})
        else()
            message(STATUS "tshark not found: skipping the Wireshark end-to-end test")
        endif()
    endif()
endif()

if(RTP_BUILD_FUZZER)
    set(_rtp_saved_required_flags "${CMAKE_REQUIRED_FLAGS}")
    set(CMAKE_REQUIRED_FLAGS "${CMAKE_REQUIRED_FLAGS} -fsanitize=fuzzer")
    check_c_source_compiles(
        "#include <stddef.h>\n#include <stdint.h>\nint LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) { (void)data; (void)size; return 0; }"
        RTP_HAS_LIBFUZZER
    )
    set(CMAKE_REQUIRED_FLAGS "${_rtp_saved_required_flags}")

    if(NOT RTP_HAS_LIBFUZZER)
        message(FATAL_ERROR "RTP_BUILD_FUZZER needs a clang with libFuzzer")
    endif()

    add_executable(rtp_fuzz fuzz/fuzz_rtp.c)
    target_link_libraries(rtp_fuzz PRIVATE rtp)
    target_compile_options(rtp PRIVATE -fsanitize=fuzzer-no-link,address,undefined)
    target_link_options(rtp PUBLIC -fsanitize=address,undefined)
    target_compile_options(rtp_fuzz PRIVATE -fsanitize=fuzzer,address,undefined)
    target_link_options(rtp_fuzz PRIVATE -fsanitize=fuzzer,address,undefined)
endif()

install(TARGETS rtp
    EXPORT rtpTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT rtpTargets
    FILE rtpTargets.cmake
    NAMESPACE rtp::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/rtp
)

configure_package_config_file(
    cmake/rtpConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/rtpConfig.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/rtp
)
write_basic_package_version_file(
    ${CMAKE_CURRENT_BINARY_DIR}/rtpConfigVersion.cmake
    COMPATIBILITY SameMinorVersion
)
install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/rtpConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/rtpConfigVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/rtp
)

if(RTP_BUILD_DEVELOPER_TARGETS)
    file(GLOB_RECURSE RTP_FORMAT_FILES
        RELATIVE ${CMAKE_CURRENT_SOURCE_DIR}
        CONFIGURE_DEPENDS
        ${CMAKE_CURRENT_SOURCE_DIR}/include/*.h
        ${CMAKE_CURRENT_SOURCE_DIR}/src/*.c
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/*.c
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/*.h
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/fuzz/*.c)

    find_program(RTP_CLANG_FORMAT
        NAMES clang-format
        HINTS /Library/Developer/CommandLineTools/usr/bin)
    if(RTP_CLANG_FORMAT)
        add_custom_target(
            format
            COMMAND ${RTP_CLANG_FORMAT} -i ${RTP_FORMAT_FILES}
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            COMMENT "Formatting project source")
        add_custom_target(
            format-check
            COMMAND ${RTP_CLANG_FORMAT} --dry-run --Werror ${RTP_FORMAT_FILES}
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            COMMENT "Checking project source formatting")
    endif()

    find_program(RTP_CLANG_TIDY NAMES clang-tidy)
    if(RTP_CLANG_TIDY)
        set(RTP_CLANG_TIDY_PLATFORM_ARGS "")
        if(APPLE)
            execute_process(
                COMMAND xcrun --show-sdk-path
                OUTPUT_VARIABLE RTP_APPLE_SDK
                OUTPUT_STRIP_TRAILING_WHITESPACE)
            list(APPEND RTP_CLANG_TIDY_PLATFORM_ARGS --extra-arg=-isysroot
                 --extra-arg=${RTP_APPLE_SDK})
        endif()
        add_custom_target(
            static-analysis
            COMMAND ${RTP_CLANG_TIDY} -p ${CMAKE_BINARY_DIR} ${RTP_CLANG_TIDY_PLATFORM_ARGS}
                    src/rtp.c
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            COMMENT "Running clang-tidy on project source")
    endif()
endif()
