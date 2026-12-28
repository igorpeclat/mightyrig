cmake_minimum_required(VERSION 3.20)
project(mightyrig LANGUAGES C CXX ASM)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(MR_ENABLE_SANITIZERS "Enable ASan + UBSan on host builds" ON)

add_library(mightyrig_core STATIC
    firmware/common/mr_freestanding.cpp
    firmware/boot/boot_guard.cpp
    firmware/boot/mpu_cache.cpp
    firmware/bsp/battery_adc.cpp
    firmware/bsp/gpio_ui.cpp
    firmware/bsp/ak4619.cpp
    firmware/bsp/sai_dma.cpp
    firmware/bsp/flexspi_rom.cpp
    firmware/dsp/nam_a2_lite.cpp
    firmware/dsp/cab_ir.cpp
    firmware/dsp/fx_whammy.cpp
    firmware/dsp/fx_delay_dual.cpp
    firmware/dsp/fx_reverb.cpp
    firmware/dsp/fx_dynamics_drives_mod.cpp
    firmware/dsp/tuner.cpp
    firmware/dsp/looper.cpp
    firmware/dsp/graph.cpp
    firmware/storage/atomic_bank.cpp
    firmware/protocol/control_proto.cpp
)
target_include_directories(mightyrig_core PUBLIC firmware)
target_compile_options(mightyrig_core PRIVATE -Wall -Wextra -Werror)

if(CMAKE_CROSSCOMPILING)
    add_executable(mightyrig_diag_silent.elf
        firmware/boot/entry.S
        firmware/boot/startup_watchdogs.S
        firmware/boot/mpu_cache.cpp
        firmware/boot/boot_guard.cpp
        firmware/bsp/gpio_ui.cpp
        firmware/bsp/battery_adc.cpp
        firmware/bsp/usb_otg1.cpp
        firmware/common/mr_freestanding.cpp
        firmware/protocol/control_proto.cpp
        firmware/app/diag_silent_main.cpp
    )
    target_include_directories(mightyrig_diag_silent.elf PRIVATE firmware)
    target_compile_options(mightyrig_diag_silent.elf PRIVATE -Wall -Wextra -Werror)
    target_link_options(mightyrig_diag_silent.elf PRIVATE
        -T${CMAKE_CURRENT_SOURCE_DIR}/firmware/boot/linker/rt1176_diag_silent.ld
        -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/mightyrig_diag_silent.map
    )

    add_executable(mightyrig_full.elf
        firmware/boot/entry.S
        firmware/boot/startup_watchdogs.S
        firmware/bsp/usb_otg1.cpp
        firmware/app/mightyrig_full_main.cpp
    )
    target_link_libraries(mightyrig_full.elf PRIVATE mightyrig_core)
    target_include_directories(mightyrig_full.elf PRIVATE firmware)
    target_compile_options(mightyrig_full.elf PRIVATE -Wall -Wextra -Werror)
    target_link_options(mightyrig_full.elf PRIVATE
        -T${CMAKE_CURRENT_SOURCE_DIR}/firmware/boot/linker/rt1176_standalone.ld
        -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/mightyrig_full.map
    )
else()
    enable_testing()
    if(MR_ENABLE_SANITIZERS)
        target_compile_options(mightyrig_core PUBLIC -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(mightyrig_core PUBLIC -fsanitize=address,undefined)
    endif()

    add_executable(test_mightyrig_core tests/host/test_mightyrig_core.cpp)
    target_link_libraries(test_mightyrig_core PRIVATE mightyrig_core m)
    target_compile_options(test_mightyrig_core PRIVATE -Wall -Wextra -Werror)
    add_test(NAME mightyrig_core_tests COMMAND test_mightyrig_core)

    add_executable(mightyrig_render host/tools/mightyrig_render.cpp)
    target_link_libraries(mightyrig_render PRIVATE mightyrig_core m)
    target_compile_options(mightyrig_render PRIVATE -Wall -Wextra -Werror)
endif()
