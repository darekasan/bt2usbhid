# Release preparation

Target hardware: Raspberry Pi Pico 2 W. Build locally using the SDK and
toolchain versions listed in the README.

## USB identification

The development firmware uses CAFE:4027. That pair is a development identifier
and is not assigned to this project. For a public firmware release, use a
VID/PID you have permission to use, for example by requesting a PID from
[pid.codes](https://pid.codes/howto/), subject to its conditions and the
[USB-IF VID policy](https://usb.org/usb-if-policy-regarding-vendor-id-numbers-vids).

Set the CMake cache variables BT2USB_USB_VID and BT2USB_USB_PID to the assigned
values (e.g. hexadecimal numbers in 0xNNNN format). The WebHID app accepts
matching query parameters ?vid=VVVV&pid=PPPP (four hexadecimal digits, with
optional 0x prefix).

## UF2 distribution

Package a public UF2 with its source version, SHA-256 checksum, project license,
third-party notices and applicable full license texts.

- BTstack and CYW43 have Pico-specific redistribution terms in
  [licenses/](licenses/). The image targets Pico 2 W.
- The compiled image includes radio firmware and C/C++ runtime components.
  Confirm applicable notices and redistribution terms for the precise SDK and
  toolchain binaries. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
- Apple lists iAP2 as a licensed accessory technology in its
  [MFi program](https://mfi.apple.com/faqs/). The Stratus compatibility
  implementation is experimental and the bridge acts as a host for a
  controller. Verify any relevant rights before distributing the iAP2-enabled
  image commercially.
- For distribution of hardware under the project name, review applicable
  [Bluetooth qualification](https://www.bluetooth.com/develop-with-bluetooth/qualify/)
  and local radio/product requirements separately.

Publish source and then prepare a firmware release with the assigned USB
identifier and applicable dependency notices.

## Privacy

Do not include device captures, Bluetooth addresses, pairing PINs, bond storage
dumps or local diagnostic logs in repository or release assets. Inspect the UF2
and its accompanying documentation for local paths and identifying data. A
clean build does not contain pairing records from a physical board.
