# Third-party software notices

The project's MIT license applies to its original source and documentation.
A compiled UF2 contains code from the following external components, each
subject to its own terms. The source repository obtains dependencies through
the Pico SDK and Arm GNU toolchain.

Tested SDK revision: Raspberry Pi Pico SDK 2.3.1
(079c6f39023649b154152db30f1d781e884879bc).

| Component | Version/revision | License |
| --- | --- | --- |
| [Pico SDK](https://github.com/raspberrypi/pico-sdk/tree/2.3.1) | 2.3.1 | [BSD-3-Clause](licenses/pico-sdk.txt) |
| [BTstack](https://github.com/bluekitchen/btstack/tree/eb0bb8b5ea6d234ccb940313b47f7a5c3b4e20ec) | eb0bb8b5 | [Standard license](licenses/btstack.txt), [Raspberry Pi supplemental license](licenses/btstack-raspberry-pi.txt) |
| [CYW43 driver](https://github.com/georgerobotics/cyw43-driver/tree/055d64274b014dd7b1c2fc94d26e8a18face7124) | 055d6427 | [Standard license](licenses/cyw43-driver.txt), [Raspberry Pi license](licenses/cyw43-driver-raspberry-pi.txt) |
| [TinyUSB](https://github.com/hathach/tinyusb/tree/86ad6e56c1700e85f1c5678607a762cfe3aa2f47) | 0.18.0 SDK revision | [MIT](licenses/tinyusb.txt) |
| [Mbed TLS](https://github.com/Mbed-TLS/mbedtls/tree/0bebf8b8c7f07abe3571ded48a11aa907a1ffb20) | 3.6.6 | [Apache-2.0 or GPL-2.0-or-later](licenses/mbedtls.txt); the project uses the Apache-2.0 option |
| [Arm GNU Toolchain](https://developer.arm.com/downloads/-/arm-gnu-toolchain-downloads) | 15.2.Rel1 | [Newlib 4.5.0](licenses/newlib.txt), [libgloss](licenses/newlib-libgloss.txt), [GCC GPLv3](licenses/gcc-gplv3.txt) with [runtime exception](licenses/gcc-runtime-exception.txt) |

The Raspberry Pi supplemental BTstack license covers Pico W, Pico WH, Pico 2 W,
Pico 2 WH and RM2 products and customer products derived from them. The CYW43
Raspberry Pi license restricts its use and redistribution to Raspberry Pi
semiconductor devices. See [Raspberry Pi wireless licensing guidance](https://www.raspberrypi.com/documentation/microcontrollers/pico-series.html).

## BTstack bundled third-party notices

The SDK's BTstack includes third-party components such as
[micro-ecc](licenses/micro-ecc.txt), [Rijndael](licenses/rijndael.txt),
[MD5](licenses/md5.txt), [SEGGER RTT](licenses/segger-rtt.txt), and
[yxml](licenses/yxml.txt). Actual linked components depend on build configuration.

## Radio firmware and toolchain runtime

The SDK includes CYW43439 radio firmware and regulatory data as prebuilt
resources. They remain subject to the terms applicable to the particular SDK
resources and target hardware. See the
[CYW43 firmware directory](https://github.com/georgerobotics/cyw43-driver/tree/055d64274b014dd7b1c2fc94d26e8a18face7124/firmware).
Confirm the binary redistribution terms for the exact embedded patch blobs
before distributing a release image.

The Arm GNU Toolchain links Newlib and GCC runtime library code.
See [Newlib licensing](https://sourceware.org/newlib/info.html) and the
[GCC Runtime Library Exception](https://www.gnu.org/licenses/gcc-exception-3.1.html).
The runtime exception permits eligible independently compiled applications
to be distributed under their own terms. The upstream Newlib 4.5.0 and GCC 15.2.0 notice texts are included in licenses/. Retain these and check any additional Arm toolchain-specific notice in binary distribution materials.

## Protocol and product names

Compatibility implementations are based on observed behavior and publicly
accessible protocol references. No Apple accessory private keys or vendor
authentication firmware are embedded in this source. The Stratus exchange
verifies the accessory's signature using its provided certificate; CA chain
and date validation are not implemented.

Product names identify the relevant hardware, software or protocols.
This independent project makes no affiliation or certification claim.
