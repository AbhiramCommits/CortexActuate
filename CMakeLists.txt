cmake_minimum_required(VERSION 3.20)

project(CortexActuate)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# Select target: HOST for SIL harness, or STM32F407 for firmware
if(NOT DEFINED CORTEXACTUATE_TARGET)
    set(CORTEXACTUATE_TARGET HOST)
endif()

# Common include paths
include_directories(${CMAKE_SOURCE_DIR}/include)

if(CORTEXACTUATE_TARGET STREQUAL "STM32F407")
    # ===========================================================================
    # STM32F407 ARM CORTEX-M4 FIRMWARE BUILD
    # ===========================================================================

    enable_language(C ASM)
    include(FetchContent)
    # -DFETCHCONTENT_SOURCE_DIR_FREERTOS_KERNEL=<path> uses a local copy.
    FetchContent_Declare(freertos_kernel
        GIT_REPOSITORY https://github.com/FreeRTOS/FreeRTOS-Kernel.git
        GIT_TAG V11.3.3
        GIT_SHALLOW ON
        SOURCE_SUBDIR unused  # only the sources, not the kernel's own CMake build
    )
    FetchContent_MakeAvailable(freertos_kernel)
    set(FREERTOS_PORT ${freertos_kernel_SOURCE_DIR}/portable/GCC/ARM_CM4F)

    add_library(freertos OBJECT
        ${freertos_kernel_SOURCE_DIR}/tasks.c
        ${freertos_kernel_SOURCE_DIR}/queue.c
        ${freertos_kernel_SOURCE_DIR}/list.c
        ${FREERTOS_PORT}/port.c
    )
    target_include_directories(freertos SYSTEM PUBLIC
        ${freertos_kernel_SOURCE_DIR}/include ${FREERTOS_PORT})
    target_include_directories(freertos PUBLIC src/target)
    target_compile_options(freertos PRIVATE -Os -ffunction-sections -fdata-sections)

    add_executable(cortexactuate.elf
        src/startup/startup_stm32f4.c
        src/startup/system_init.cpp
        src/target/drivers.cpp
        src/target/main.cpp
    )
    target_link_libraries(cortexactuate.elf PRIVATE freertos)

    target_compile_options(cortexactuate.elf PRIVATE
        -Wall -Wextra -Werror -Os -g
        -ffunction-sections -fdata-sections
    )

    target_link_options(cortexactuate.elf PRIVATE
        --specs=nano.specs -nostartfiles
        -Wl,--gc-sections
        -Wl,-Map=cortexactuate.map
        -T${CMAKE_SOURCE_DIR}/src/startup/stm32f407.ld
    )

    # Post-build: generate .bin and .hex, print size
    add_custom_command(TARGET cortexactuate.elf POST_BUILD
        COMMAND arm-none-eabi-objcopy -O binary cortexactuate.elf cortexactuate.bin
        COMMAND arm-none-eabi-objcopy -O ihex cortexactuate.elf cortexactuate.hex
        COMMAND arm-none-eabi-size cortexactuate.elf
        WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
    )

else()
    # ===========================================================================
    # HOST BUILD: SIL HARNESS, TESTS, TOOLS
    # ===========================================================================

    enable_testing()

    # GoogleTest
    include(FetchContent)
    FetchContent_Declare(
        googletest
        URL https://github.com/google/googletest/archive/refs/tags/v1.13.0.zip
        DOWNLOAD_EXTRACT_TIMESTAMP ON
    )
    FetchContent_MakeAvailable(googletest)

    # =========== TEST EXECUTABLE ===========
    add_executable(cortexactuate_test)

    target_sources(cortexactuate_test PRIVATE
        test/test_main.cpp
        test/hal_contract_test.cpp
        test/control_test.cpp
        test/telemetry_test.cpp
        test/replay_test.cpp
        test/node_test.cpp
    )

    target_link_libraries(cortexactuate_test
        gtest gtest_main
    )

    target_compile_options(cortexactuate_test PRIVATE -Wall -Wextra -Werror)

    add_test(NAME CortexActuateTests COMMAND cortexactuate_test)

    # =========== SIL EXECUTABLE ===========
    add_executable(cortexactuate_sil)

    target_sources(cortexactuate_sil PRIVATE
        sil/main.cpp
    )

    target_compile_options(cortexactuate_sil PRIVATE -Wall -Wextra -Werror)

    # Each trace must end in this state with exactly these faults.
    function(add_trace_test name state faults)
        add_test(NAME sil_${name} COMMAND cortexactuate_sil
            --trace ${CMAKE_SOURCE_DIR}/sil/traces/${name}.csv
            --expect-state ${state} --expect-faults ${faults})
    endfunction()
    add_trace_test(nominal_drive 2 0x0)
    add_trace_test(heartbeat_dropout 4 0x1)
    add_trace_test(sensor_glitch 4 0x4)
    add_trace_test(corrupt_crc 4 0x10)
    add_trace_test(missing_command 4 0x20)

endif()
