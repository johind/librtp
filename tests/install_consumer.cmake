if(NOT DEFINED SOURCE_DIR OR NOT DEFINED BUILD_DIR OR NOT DEFINED VERSION)
    message(FATAL_ERROR "SOURCE_DIR, BUILD_DIR, and VERSION are required")
endif()

set(INSTALL_DIR "${BUILD_DIR}/rtp-install-consumer")
set(CONSUMER_BUILD_DIR "${BUILD_DIR}/rtp-install-consumer-build")
set(CONFIG_ARGS)
if(CONFIG)
    list(APPEND CONFIG_ARGS --config "${CONFIG}")
endif()
file(REMOVE_RECURSE "${INSTALL_DIR}" "${CONSUMER_BUILD_DIR}")

execute_process(
    COMMAND "${CMAKE_COMMAND}" --install "${BUILD_DIR}" ${CONFIG_ARGS} --prefix "${INSTALL_DIR}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error
)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "Install failed:\n${output}\n${error}")
endif()

execute_process(
    COMMAND "${CMAKE_COMMAND}"
            -S "${SOURCE_DIR}/tests/cmake-consumer"
            -B "${CONSUMER_BUILD_DIR}"
            "-DCMAKE_PREFIX_PATH=${INSTALL_DIR}"
            "-DRTP_VERSION=${VERSION}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error
)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "Consumer configure failed:\n${output}\n${error}")
endif()

execute_process(
    COMMAND "${CMAKE_COMMAND}" --build "${CONSUMER_BUILD_DIR}" ${CONFIG_ARGS}
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error
)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "Consumer build failed:\n${output}\n${error}")
endif()

# With a shared librtp, this also checks that the program finds the installed library. A
# multi-configuration generator puts the program in a folder named after the configuration.
if(CMAKE_HOST_WIN32)
    set(ENV{PATH} "${INSTALL_DIR}/bin;$ENV{PATH}")
endif()
find_program(CONSUMER rtp_install_consumer
    PATHS "${CONSUMER_BUILD_DIR}" "${CONSUMER_BUILD_DIR}/${CONFIG}"
    NO_DEFAULT_PATH REQUIRED)
execute_process(COMMAND "${CONSUMER}" RESULT_VARIABLE result ERROR_VARIABLE error)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "Consumer failed (${result}):\n${error}")
endif()
