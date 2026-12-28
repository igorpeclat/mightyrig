set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR arm)

set(CMAKE_C_COMPILER clang)
set(CMAKE_CXX_COMPILER clang++)
set(CMAKE_ASM_COMPILER clang)

set(ARM_TARGET_FLAGS "--target=arm-none-eabi -mcpu=cortex-m7 -mthumb -mfpu=fpv5-d16 -mfloat-abi=hard")
set(CMAKE_C_FLAGS_INIT "${ARM_TARGET_FLAGS} -ffreestanding -fno-builtin -ffunction-sections -fdata-sections")
set(CMAKE_CXX_FLAGS_INIT "${ARM_TARGET_FLAGS} -ffreestanding -nostdinc++ -fno-builtin -fno-exceptions -fno-rtti -fno-threadsafe-statics -ffunction-sections -fdata-sections")
set(CMAKE_ASM_FLAGS_INIT "${ARM_TARGET_FLAGS}")
set(CMAKE_EXE_LINKER_FLAGS_INIT "${ARM_TARGET_FLAGS} -fuse-ld=lld -nostdlib -Wl,--gc-sections")

set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
