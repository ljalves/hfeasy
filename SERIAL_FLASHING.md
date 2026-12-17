# Serial (UART) flashing

This page describes how to install hfeasy over the serial port when the stock
firmware does not provide a working web server. It covers the G-Homa /
EverFlourish EMW302WF-CTL and other devices built on the Hi-Flying HF-LPB100,
HF-LPT100F or HF-LPB130 modules.

If the stock web server still works, use http://<device-ip>/iweb.html instead.
Serial flashing is the recovery path when that page is missing or broken.

## Safety

The G-Homa plug is connected directly to mains. A mistake can destroy the
device, the USB adapter or your computer, and can be dangerous.

- Unplug the device from the wall before opening it. Never program the device
  while it is connected to mains.
- Use a 3.3 V USB-to-TTL adapter. Do not use a 5 V adapter and do not use an
  RS-232 level interface without a level shifter.
- Do not connect the adapter 3.3 V or 5 V pin to the device if the device has
  its own power supply. Connect GND, TX and RX only. The adapter and the
  device must share GND.
- The module is a 3.3 V part. Do not feed 5 V into any of its pins.
- Mains capacitors can stay charged. Wait before touching the board and avoid
  the mains side completely.

## Which part is programmed

The Wi-Fi module is the processor. There is no separate microcontroller to
flash. The larger board in the plug only carries the mains supply, relay,
button, LED and, on the CTL model, the energy meter.

Open the case and identify the module. G-Homa units have been seen with:

- HF-LPB100: a 23 x 32 mm module with 48 SMT pads around the edge.
- HF-LPT100F: a 22 x 13.5 mm module in a 10-pin single-row package.

The UART pins are on that module, not on the main board. If the carrier board
has an unpopulated 4 or 5 pin header connected to the module, it can be used.
Otherwise solder thin wires directly to the module pads. Verify the module
marking and use a multimeter to check which header pin goes to which module
pin. Do not guess from the main board silkscreen.

The hfeasy `g-homa` device preset uses an HF-LPB100 module. If your unit has an
HF-LPT100F, select module type `LPT100F` in the hfeasy GPIO page and use module
pin 10 for the LED, pin 9 for the relay and pin 8 for the button.

## Pinout

The module pin numbers below are the pin numbers of the module itself, as
shown in the Hi-Flying manuals. Adapter TX always goes to module RX and adapter
RX goes to module TX.

### HF-LPB100

| Signal | Module pin | Adapter |
| --- | --- | --- |
| GND | 1, 17, 32, 48 | GND |
| +3.3 V | 9, 31, 34 | 3.3 V (only if not powered from the device) |
| UART0_TX | 39 | RXD |
| UART0_RX | 41 | TXD |
| nReload | 45 | GND during flashing |
| nReset | 47 | optional, GND to reset |

### HF-LPT100F

| Signal | Module pin | Adapter |
| --- | --- | --- |
| GND | 1 | GND |
| +3.3 V | 2 | 3.3 V (only if not powered from the device) |
| nReload | 3 | GND during flashing |
| UART0_RX | 5 | TXD |
| UART0_TX | 6 | RXD |

On many G-Homa boards pins 5 and 6 are the unpopulated UART pins on the
module header. Check the module marking before using any other pin as reset.

### HF-LPB130 / HF-LPT230

| Signal | Module pin | Adapter |
| --- | --- | --- |
| GND | 1, 17, 18, 34 | GND |
| +3.3 V | 9, 20 | 3.3 V (only if not powered from the device) |
| UART1_RX | 19 | TXD |
| UART1_TX | 21 | RXD |
| nReload | 31 | GND during flashing |
| nReset | 33 | optional, GND to reset |

For the LPB130 the documented bootloader recovery uses UART1, the debug UART.
UART0, pins 25 and 27, is the application serial port and is not used for
flashing.

## Build or download the serial image

For an LPB100 or LPT100F device use the `lpxx00` build:

    make BOARD=lpxx00

For an LPB130 device use the `lpb130` build:

    make BOARD=lpb130

or:

    bash boards/lpb130/tools/build.sh

The serial image is `HFEASY.bin`. Do not send `HFEASY_UPGRADE.bin` over the
serial port. The upgrade image is packed for the web interface or OTA update
only.

Release downloads are on the GitHub releases page. The file for serial upload
is the one named without `UPGRADE`.

## Flash with the bootloader and XMODEM

1. Disconnect the device from mains and open it.
2. Solder GND, TX and RX to the module pins listed above. Use a 3.3 V
   USB-to-TTL adapter. Do not connect the adapter VCC if the module will be
   powered from the device.
3. Connect nReload to GND. This selects the bootloader at power-up.
4. Open a serial terminal at 115200 baud, 8 data bits, 1 stop bit, no parity
   and no flow control. Use a terminal that can send XMODEM, for example
   SecureCRT, Tera Term or minicom.
5. Power the module with 3.3 V, or reset it if it is already powered, and tap
   the space bar repeatedly until the bootloader menu appears.
6. Select `S` to upload the application, then `Y` to start receiving.
7. Send `HFEASY.bin` with the XMODEM protocol.
8. Wait for the transfer to complete. Remove nReload from GND so that it
   floats, then power cycle the module.

The bootloader menu also offers `B` to clear all parameters, `F` to update the
Wi-Fi firmware, `N` to update NVRAM and `G` to start the application. For
hfeasy only `S` is needed. Do not use `B`, `F` or `N` unless you know what you
are doing.

## Alternative: HF SingleDownload

Hi-Flying's production tool `SingleDownload` can send the same application
image over UART. Select the serial port, 115200 8N1, load `HFEASY.bin`, hold
nReload low and power up the module. The tool is only available from Hi-Flying
and old download mirrors.

## First start

After a successful flash the module starts the hfeasy web server on port 80.
On a fresh configuration it starts in AP mode:

- SSID: `HFeasy`
- Address: http://10.10.100.254/

Open the page, select the `g-homa` device preset for an LPB100 module, or
configure an LPT100F module as described above, then set the Wi-Fi network. If
the module was already configured, it may keep the old settings.

The energy measurement of the EMW302WF-CTL is not implemented in hfeasy. The
relay, push button and LED work after flashing. The power measurement does not.

## Troubleshooting

- No bootloader menu: check GND, TX and RX, confirm 3.3 V logic, verify that
  nReload is low at power-up and try tapping space immediately after power-up.
- Garbage on the terminal: the baud rate or the TX/RX swap is wrong.
- Transfer fails: use a slower XMODEM variant or a shorter USB cable, and make
  sure the adapter is actually 3.3 V.
- Device does not start after flashing: repeat the flash with the correct
  module build (`lpxx00` for LPB100/LPT100F, `lpb130` for LPB130). The
  `HFEASY_UPGRADE.bin` file is not a valid serial image.
- Web page not reachable: connect to the `HFeasy` access point and use
  http://10.10.100.254/. A previously stored configuration may have changed the
  AP SSID.

## References

- HF-LPB100 user manual, Hi-Flying Electronics.
- HF-LPT100F and HF-LPT100 user manuals, Hi-Flying Electronics.
- HF-LPX30 series user manual, Hi-Flying Electronics.
- Issue #10 in this repository for the LPB130 UART1 procedure.
- FHEM wiki G-Homa page for the G-Homa GPIOs and the LPT100F UART pins.
