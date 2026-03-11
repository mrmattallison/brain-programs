cmake_minimum_required(VERSION 3.22)

# ============================================================================
# BOARD CONFIGURATION - Comment/uncomment to switch between boards
# ============================================================================

# Raspberry Pi Pico (RP2040 - ARM Cortex-M0+) - ACTIVE
set(PICO_BOARD pico)
set(PICO_PLATFORM rp2040)

# Raspberry Pi Pico 2 (RP2350 - ARM Cortex-M33)
# set(PICO_BOARD pico2)
# set(PICO_PLATFORM rp2350-arm-s)

# Alternative: Raspberry Pi Pico 2 with RISC-V cores
# set(PICO_BOARD pico2)
# set(PICO_PLATFORM rp2350-riscv)

# ============================================================================

# Detect ARM toolchain (gcc-arm-embedded cask or Homebrew formula) so Pico SDK finds arm-none-eabi-gcc.
# Must run before include(pico_sdk_import.cmake) and project().
if(NOT DEFINED PICO_TOOLCHAIN_PATH)
  set(_tc_found FALSE)
  if(EXISTS "/Applications/ArmGNUToolchain")
    file(GLOB _arm_vers "/Applications/ArmGNUToolchain/*/arm-none-eabi")
    list(SORT _arm_vers)
    list(REVERSE _arm_vers)
    foreach(_p IN LISTS _arm_vers)
      if(EXISTS "${_p}/bin/arm-none-eabi-gcc")
        set(PICO_TOOLCHAIN_PATH "${_p}" CACHE PATH "ARM GCC toolchain")
        set(_tc_found TRUE)
        break()
      endif()
    endforeach()
  endif()
  if(NOT _tc_found AND EXISTS "/opt/homebrew/opt/gcc-arm-embedded/bin/arm-none-eabi-gcc")
    set(PICO_TOOLCHAIN_PATH "/opt/homebrew/opt/gcc-arm-embedded" CACHE PATH "ARM GCC toolchain")
    set(_tc_found TRUE)
  endif()
  if(NOT _tc_found AND EXISTS "/usr/local/opt/gcc-arm-embedded/bin/arm-none-eabi-gcc")
    set(PICO_TOOLCHAIN_PATH "/usr/local/opt/gcc-arm-embedded" CACHE PATH "ARM GCC toolchain")
  endif()
endif()

# Include Pico SDK (from shared brain-sdk submodule one level up)
include(../brain-sdk/pico_sdk_import.cmake)

project(lfo C CXX ASM)

# Initialize the Pico SDK
pico_sdk_init()

# Add brain-sdk which includes brain libraries (path is relative to this CMakeLists)
add_subdirectory(../brain-sdk brain-sdk)

add_executable(lfo main.cpp)

target_link_libraries(lfo
	pico_stdlib
	brain-common
	brain-ui
	brain-io
  brain-utils)

pico_enable_stdio_usb(lfo 1)
pico_enable_stdio_uart(lfo 1)
pico_add_extra_outputs(lfo)
