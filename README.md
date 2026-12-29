# BT2USB HID

Bluetooth Classic HID / BLE HOGP to USB HID bridge for Raspberry Pi Pico 2 W, with a USB WebHID configuration app.

[Japanese README](README.ja.md) | [Third-party notices](THIRD_PARTY_NOTICES.md) | [Release preparation](RELEASE.md)

An independent experimental project with USB Boot keyboard and mouse, simultaneous Bluetooth peripherals, optional SSD1306 OLED, Magic Mouse scrolling, Magic Trackpad Precision Touchpad and experimental original SteelSeries Stratus XInput support.

## Flash

Hold BOOTSEL while connecting the Pico 2 W to USB. Copy build/bt2usbhid.uf2 to the RP2350 drive. Disconnect and reconnect.

## Operation

Short press BOOTSEL to start a 60-second pairing window. Put a keyboard or mouse in pairing mode. The onboard LED blinks during pairing and lights after a connection. Short press BOOTSEL again during pairing to cancel it. Hold BOOTSEL for at least 0.8 seconds and release to confirm a pending BLE numeric comparison. The WebUI Stop button also cancels pairing. Without an OLED, numeric comparison is automatically confirmed. A keyboard that requires a passkey can still use the WebUI display. Hold BOOTSEL for at least five seconds and release to erase all Classic link keys, BLE bonds and saved device records, then reboot. Pairing ends after the first successful HID connection. Press BOOTSEL again to add another device. Eight registration slots and eight stack connection contexts are allocated for keyboards and mice. The practical simultaneous connection limit is subject to controller capacity and radio conditions. Existing four-slot firmware registrations are retained when updating. All mice control the shared USB pointer and mouse buttons are held until released on every device. Keyboard input is merged across devices, with the six non-modifier key Boot HID limit and eight modifiers. Bond addresses are stored using BTstack TLV. At startup, Classic paging and BLE scanning use separate attempts; pairing alternates BLE scanning and short Classic inquiries; BLE attempts have a 3-second initiating timeout and Classic paging uses a 2-second controller timeout, fast interlaced page scanning and listening windows between outgoing attempts. Saved BLE devices are scanned first; outgoing Classic paging and BLE initiation are serialized. BLE pairing negotiates Secure Connections when supported and permits encrypted LE Legacy Pairing for compatible older HID devices. While pairing, outgoing reconnection attempts for saved devices are paused so new device discovery gets radio time; existing connections remain active. Pairing alternates BLE scanning and Classic inquiry. Pairing recognizes HID service UUID or HID appearance advertisements. If neither is present, it probes connectable BLE devices for the HID GATT service before requesting pairing.

## Magic Mouse scrolling

Apple Magic Mouse 1, 2 and USB-C models connected over Bluetooth Classic are identified using the HID report map or SDP Device Identification (including personalized names). If automatic detection is unavailable, the WebHID device row allows selecting the battery-powered first generation, the rechargeable generation, or normal HID. The override is saved with the device registration. The firmware requests multitouch mode and maps a single-finger vertical or horizontal swipe to USB wheel or AC Pan. The dominant direction is locked until the finger lifts, avoiding diagonal scrolling. Normal pointer movement, clicks and other connected mice continue to work. Boot mouse protocol has no scroll fields; scrolling is available in USB report mode. Multi-finger shortcuts and inertia are not implemented.

Protocol references: [Linux hid-magicmouse driver](https://github.com/torvalds/linux/blob/master/drivers/hid/hid-magicmouse.c) and [public protocol notes](https://github.com/thinhnh113/magic-mouse-driver-windows/blob/main/docs/protocol-notes.md). Synthetic report and merge regression tests are in tests/.

## Magic Trackpad

Apple Magic Trackpad (battery-powered 0x030e), Magic Trackpad 2 (Lightning 0x0265), and Magic Trackpad USB-C (0x0324) are identified by Bluetooth Device Identification or matching HID report signatures. The WebHID device row provides a manual override for each protocol generation. Newer trackpads use Bluetooth report 0x31 and the 0xf1 multitouch enable feature. Coordinates are normalized to the common USB Precision Touchpad surface. USB exposes a separate Windows Precision Touchpad interface with five concurrent contacts, contact identifiers, lift events, scan time, and the mechanical click button. Windows 10/11 can select touchpad input mode to process gestures using its native touchpad settings. The firmware reports an unsigned 256-byte certification status and does not claim Windows certification. Hosts using mouse mode can use basic single-finger movement and clicking. One connected Magic Trackpad supplies the touchpad interface at a time; ordinary keyboard and mouse interfaces remain available.

The implementation is experimental and requires physical validation with Windows and the trackpad. Protocol references: [Linux Apple touch device driver](https://github.com/torvalds/linux/blob/master/drivers/hid/hid-magicmouse.c) and [Microsoft Windows Precision Touchpad collection](https://learn.microsoft.com/en-us/windows-hardware/design/component-guidelines/touchpad-windows-precision-touchpad-collection).

## Magic Keyboard

Bluetooth Magic Keyboard (2015 and 2021 Lightning models, and USB-C models including Touch ID and numeric keypad variants) uses standard HID keyboard input. The firmware recognizes Apple Bluetooth and USB vendor identifiers during Classic inquiry and SDP Device Identification, and supports the Classic passkey or legacy PIN pairing flow with a displayed code. Touch ID authentication and Apple-specific media/function-key behavior are outside the supported input features. Synthetic keyboard HID reports, trackpad contacts, Magic Mouse gestures and merged keyboard/mouse reports are covered by tests in tests/. Newer physical devices have not been tested.

## SteelSeries Stratus (original iOS controller, experimental)

The original iOS controller was tested on physical hardware. The bridge negotiates Wireless iAP over RFCOMM, reads the accessory certificate, generates a random challenge and verifies its RSA signature against the supplied public key. Certificate chain and expiry validation are not implemented. No Apple signing keys or accessory private keys are embedded. The iAP2 HID descriptor and input messages are decoded following identification. The legacy 7-byte BR/EDR key size is enabled during Stratus connection setup, then the normal 16-byte minimum is restored.

The USB device exposes an experimental XInput-compatible (XUSB10) interface. One Stratus provides gamepad input. Windows tests confirmed face buttons, directional pad, both sticks, shoulder buttons and both analog triggers on actual hardware. The button layout, early input during connection and automatic reconnection require further physical validation. The interface reports neutral input when disconnected. Rumble is unsupported.

Protocol references: [iAP2 Wireshark dissector](https://gist.github.com/JJTech0130/78527c600f7b4d0a7aeb294eab06d8ba), [iAP notes](https://wiomoc.de/misc/posts/mfi_iap.html).

## Configuration

Run a local static server from this directory:

    python -m http.server 8000 --directory web

Open http://localhost:8000 in Chrome or Edge and select the BT2USB adapter. The WebHID vendor interface provides status, pairing start/stop, numeric confirmation, saved device names, device-type icons, connection state and individual unpairing. HID application collections identify keyboards, mice, gamepads and touchpads, and the result is saved for disconnected devices. Names are requested from Bluetooth GAP (Classic remote name or BLE Device Name) and saved when available.

## Battery level

The WebHID device table displays battery percentages when a connected device reports them. BLE devices are queried through the standard Battery Level characteristic (0x2A19), and standard HID Battery Strength input and feature reports are supported. Apple Wireless Keyboard, Magic Keyboard, Magic Mouse and Magic Trackpad can also use reports 0x47 or 0x90. The bridge checks battery levels periodically; the **Refresh battery levels** button requests an immediate update. First-generation Apple pointing devices are also queried automatically. If a Classic HID battery request times out or disconnects a device, further polling of that device is suspended until the bridge restarts. Unavailable readings appear as a dash.

Protocol references: [Bluetooth Battery Service](https://www.bluetooth.com/specifications/specs/battery-service-1-1/), [HID Usage Tables](https://www.usb.org/hid), [Apple battery reports over Bluetooth](https://lkml.iu.edu/hypermail/linux/kernel/2607.1/12929.html).

## Optional OLED

SSD1306 128x32 I2C, address 0x3C. GP4 SDA, GP5 SCL, 3V3 VCC, GND GND. It displays BT2USB READY and connected/registered counts, followed by device-type icons, connected device names and available battery percentages (three rows, rotating when more than three devices are connected). Pairing shows BT2USB PAIRING and a passkey when needed. OLED contrast is reduced during normal operation and increased during pairing or PIN confirmation. Missing OLED is tolerated.

## Build

Pico SDK 2.3.1, Arm GNU Toolchain 15.2.Rel1, CMake and Ninja. Install the [Pico VS Code extension](https://marketplace.visualstudio.com/items?itemName=raspberry-pi.raspberry-pi-pico) or clone the SDK with its submodules:

    git clone --branch 2.3.1 --recurse-submodules https://github.com/raspberrypi/pico-sdk.git

Set PICO_SDK_PATH and PICO_TOOLCHAIN_PATH or use Raspberry Pi Pico VS Code extension. With the VS Code SDK installation, set pioasm_DIR and picotool_DIR to their installed CMake package folders.

    cmake -S . -B build -G Ninja -DPICO_BOARD=pico2_w -DCMAKE_BUILD_TYPE=Release
    cmake --build build

## Current limitations

Physical keyboards, mice, original Magic Mouse/Trackpad, OLED, WebHID and Stratus XInput have been tested with individual devices. BIOS/UEFI compatibility and newer Apple hardware require broader physical validation. Consumer control, keyboard LED synchronization, configurable remapping, Wii Remote support and rumble are not implemented. Compatibility varies by device.

The default USB VID/PID 0xCAFE/0x4027 is for local development. To build with an assigned VID/PID, specify the CMake cache variables BT2USB_USB_VID and BT2USB_USB_PID using the actual four-digit hexadecimal values. Open the WebHID page with ?vid=VVVV&pid=PPPP for the matching IDs. See [Release preparation](RELEASE.md).

## License

Original project source and documentation are released under the [MIT License](LICENSE). The copied Pico SDK import script retains its BSD-3-Clause notice. Dependencies and linked firmware have their own terms, including Raspberry Pi Bluetooth and radio licenses. See [Third-party notices](THIRD_PARTY_NOTICES.md) and [licenses/](licenses/).

Product names are used for compatibility descriptions. This is an independent project without an affiliation or certification from the respective manufacturers.
