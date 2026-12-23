cmake_minimum_required(VERSION 3.20)

project(rtp_install_consumer_project LANGUAGES C)

find_package(rtp 0.1 CONFIG REQUIRED)

add_executable(rtp_install_consumer main.c)
target_link_libraries(rtp_install_consumer PRIVATE rtp::rtp)
