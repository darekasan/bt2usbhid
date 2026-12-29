# == DO NOT EDIT THE FOLLOWING LINES for the Raspberry Pi Pico VS Code Extension to work ==
if(WIN32)
    set(USERHOME $ENV{USERPROFILE})
else()
    set(USERHOME $ENV{HOME})
endif()
set(sdkVersion 2.3.1)
set(toolchainVersion 15_2_Rel1)
set(picotoolVersion 2.3.1)
set(picoVscode ${USERHOME}/.pico-sdk/cmake/pico-vscode.cmake)
if (EXISTS ${picoVscode})
    include(${picoVscode})
endif()
# ====================================================================================
cmake_minimum_required(VERSION 3.13)
set(PICO_BOARD pico2_w CACHE STRING "Board")
option(BT2USB_VERBOSE_LOGS "Enable detailed Bluetooth and USB diagnostic logs" OFF)
set(BT2USB_USB_VID "0xCAFE" CACHE STRING "USB vendor ID (development default)")
set(BT2USB_USB_PID "0x4027" CACHE STRING "USB product ID (development default)")
foreach(id IN ITEMS BT2USB_USB_VID BT2USB_USB_PID)
    if(NOT "${${id}}" MATCHES "^0[xX][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F]$")
        message(FATAL_ERROR "${id} must be a four-digit hexadecimal USB ID, for example 0x1234")
    endif()
endforeach()
include(pico_sdk_import.cmake)
project(bt2usbhid C CXX ASM)
set(PICO_MBEDTLS_CONFIG_FILE "stratus_mbedtls_config.h")
pico_sdk_init()
add_executable(bt2usbhid firmware/main.c firmware/usb.c firmware/oled.c firmware/input_state.c firmware/magic_mouse.c firmware/trackpad.c firmware/hid_input.c firmware/battery.c firmware/gamepad.c firmware/xinput_usb.c firmware/iap2_link.c firmware/iap2_hid.c firmware/stratus_auth.c)
pico_btstack_make_gatt_header(bt2usbhid PRIVATE "${CMAKE_CURRENT_LIST_DIR}/firmware/host.gatt")
target_include_directories(bt2usbhid PRIVATE firmware)
target_compile_definitions(bt2usbhid PRIVATE
    PICO_STACK_SIZE=0x1000
    BT2USB_VERBOSE_LOGS=$<BOOL:${BT2USB_VERBOSE_LOGS}>
    BT2USB_USB_VID=${BT2USB_USB_VID}
    BT2USB_USB_PID=${BT2USB_USB_PID}
)
# Keep absolute build-machine paths out of __FILE__ diagnostics and debug info.
if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
    target_compile_options(bt2usbhid PRIVATE
        "-ffile-prefix-map=${CMAKE_CURRENT_SOURCE_DIR}=."
        "-ffile-prefix-map=${PICO_SDK_PATH}=pico-sdk"
    )
endif()
target_link_libraries(bt2usbhid pico_stdlib pico_rand pico_cyw43_arch_none pico_btstack_classic pico_btstack_ble pico_btstack_cyw43 tinyusb_device tinyusb_board hardware_i2c hardware_watchdog pico_async_context_poll pico_mbedtls_headers pico_mbedtls_crypto pico_mbedtls_x509)
target_link_options(bt2usbhid PRIVATE "-Wl,--wrap=l2cap_create_channel")
pico_enable_stdio_usb(bt2usbhid 0)
pico_enable_stdio_uart(bt2usbhid ${BT2USB_VERBOSE_LOGS})
pico_add_extra_outputs(bt2usbhid)
