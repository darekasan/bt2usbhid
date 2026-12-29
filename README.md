# BT2USB HID

[Japanese README](README.ja.md)

A Bluetooth-to-USB input adapter for Raspberry Pi Pico 2 W. Use Bluetooth keyboards, mice and other peripherals as USB input devices on a PC.

This is an independent experimental firmware project.

## Features

- Bluetooth Classic HID / BLE HOGP
- USB Boot HID keyboard and mouse (intended for BIOS/UEFI use)
- Simultaneous connection and merged input from multiple keyboards and mice
- Start pairing, cancel pairing and erase all registrations using the BOOTSEL button
- USB WebHID configuration app with paired device names, device-type icons, individual unpairing, PIN display and logs
- Optional SSD1306 128×32 OLED
- Vertical and horizontal scrolling for Magic Mouse, Windows Precision Touchpad support for Magic Trackpad
- Original SteelSeries Stratus iAP2 input converted to Windows XInput (experimental)

## Hardware requirements

- Raspberry Pi Pico 2 W
- USB data cable
- Optional SSD1306 128×32 I2C OLED (3.3 V)

| OLED | Pico 2 W |
|---|---|
| VCC | 3V3 OUT |
| GND | GND |
| SDA | GP4 (physical pin 6) |
| SCL | GP5 (physical pin 7) |

The I2C address is 0x3C. An OLED is optional. Adding one lets you check the following information without opening the configuration app on your PC.

- Current connected and paired device counts
- Device-type icons, names and available battery levels for connected devices
- Pairing status and PINs required for keyboard pairing

Contrast is reduced during normal operation and increased during pairing or PIN entry.

## Build and flash

Use Pico SDK 2.3.1, Arm GNU Toolchain 15.2.Rel1, CMake and Ninja. You can also build using the Raspberry Pi Pico extension for VS Code.

For manual SDK setup, clone it with its submodules and set PICO_SDK_PATH and PICO_TOOLCHAIN_PATH.

    git clone --branch 2.3.1 --recurse-submodules https://github.com/raspberrypi/pico-sdk.git
    cmake -S . -B build -G Ninja -DPICO_BOARD=pico2_w -DCMAKE_BUILD_TYPE=Release
    cmake --build build

1. Hold BOOTSEL while connecting the Pico 2 W to your PC.
2. Copy build/bt2usbhid.uf2 to the RP2350 mass storage drive.
3. After restarting, the adapter is ready to use as a USB input device.

See [RELEASE.md](RELEASE.md) for USB VID/PID and distribution requirements.

Normal builds retain up to 64 essential connection and pairing events in the WebUI. For troubleshooting, add `-DBT2USB_VERBOSE_LOGS=ON` to the CMake configuration command to enable detailed diagnostics (512 entries).

## Pairing

| BOOTSEL operation | Action |
|---|---|
| Short press | Start pairing |
| Short press while pairing | Cancel pairing |
| Hold for at least 5 seconds and release | Erase all pairing information and restart |

For keyboards that require a PIN, check the code displayed in the WebUI. There are eight registration slots. The practical number of simultaneous connections depends on radio conditions and the devices used.

## Configuration app

Run the following command from the project directory.

    python -m http.server 8000 --directory web

Open [http://localhost:8000](http://localhost:8000) in Chrome or Edge and connect the adapter. Settings are managed over USB. Wi-Fi is not required.

## Battery level

The WebUI displays battery levels in the paired device list. It supports the standard BLE Battery Service, HID Battery Strength reports and Apple device reports 0x47 and 0x90. Battery levels are read after connecting and then at most every 15 minutes while the device is being used. Idle devices are left alone, and unsolicited battery reports are accepted immediately. BLE connections allow peripherals to skip up to four idle connection events while retaining the active connection interval. Failed queries are retried after an hour when the device is active. Use **Refresh battery levels** for an immediate manual request. Older Apple Wireless Keyboards are detected automatically and queried using their legacy Feature Report. First-generation Magic Mouse and Magic Trackpad are also queried automatically. If a Classic HID battery request times out or disconnects a device, automatic polling for that device stops until the adapter restarts. Unavailable levels appear as a dash.

## Testing status

Keyboards, mice, the original Magic Mouse and Magic Trackpad, OLED, WebHID and original Stratus have been tested on physical hardware. Windows XInput receives button, left and right stick, and analog trigger input from the Stratus. Input before connection completes, button mapping and automatic reconnection require further testing.

Newer Apple devices and BIOS/UEFI require broader physical testing. Wii Remote support, rumble and user-configurable key mapping are currently unsupported.

## License

The original project code and documentation are released under the [MIT License](LICENSE). Pico SDK, BTstack, CYW43 drivers, TinyUSB, Mbed TLS and other dependencies have their own licenses. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for details.

Product names such as Apple, Raspberry Pi, Microsoft, SteelSeries and Nintendo are used to describe compatibility. This project is neither an official nor a certified product of these companies.
