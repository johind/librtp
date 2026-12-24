cmake_minimum_required(VERSION 3.20)

project(rtp_install_consumer_project LANGUAGES C)

find_package(rtp ${RTP_VERSION} EXACT CONFIG REQUIRED)

add_executable(rtp_install_consumer main.c)
target_link_libraries(rtp_install_consumer PRIVATE rtp::rtp)

# The public header promises C99. As a system header, it would not be checked.
set_target_properties(rtp_install_consumer PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON
                                                      C_EXTENSIONS OFF NO_SYSTEM_FROM_IMPORTED ON)
if(NOT MSVC)
    target_compile_options(rtp_install_consumer PRIVATE -pedantic-errors)
endif()
