# hfeasy
Firmware for devices using the HF-LPx100 or LPB130 modules.

Webui HFeasy 1v2

<img width="653" height="860" alt="Screenshot_20261212_031406" src="https://github.com/user-attachments/assets/46e73855-e318-4346-a241-a10cd7a03d45" />

---

You can contribute to this project by:
- Developing code and submit PR's
- Posting photos/info to support new devices
- Sending beer money to Revolut tag [@ljalves](http://revolut.me/ljalves) (or click)

# Implemented Features:
* MQTT client
* HTTP config, control and status webpages

After flashing hfeasy, open web page:
  * http://\<deviceip\>/
* HTTP control:
  * status: http://\<deviceip\>/state
  * on: http://\<deviceip\>/state?sw=1
  * off: http://\<deviceip\>/state?sw=0
* Timers:
  * http://\<deviceip\>/timer
* Export the whole configuration (HFeasy settings, WiFi, IP, NTP, crontab...) as JSON:
  * http://\<deviceip\>/export (also the *Export config* link on the main page)
  * the WiFi SSID and keys are not exported; the file still contains the MQTT and web login passwords in clear text: keep it safe
* Import a configuration exported by `/export`:
  * http://\<deviceip\>/import (select the JSON file; network settings - WiFi mode, IP, DNS, access point, web login - are only imported if the box is checked)
  * nothing is written to flash until you click *Save to flash and restart*
* Export the module web pages partition ("customized webpage" of the module web server):
  * http://\<deviceip\>/webexport (downloads `hfeasy-webpage.bin`)

# Recovery mode
  * The device will reset config options and change to AP mode so that you can re-configure it.
    * Module: Toggle the switch 6 or more times within 3 sec
    * Plug: Press and hold the switch for more than 3 sec
  * After the reset the device starts an open access point named `HFeasy` (no password).
    * Connect the computer or phone to the `HFeasy` WiFi network.
    * The device AP address is `10.10.100.254`. Its DHCP server leases addresses from `10.10.100.150` to `10.10.100.200` to connected clients.
    * Open `http://10.10.100.254/` (or the leased address, for example `http://10.10.100.151/`) in a web browser.
  * Reconfigure the device in the web pages, then click *Save changes to flash and restart*:
    * `/config_wifi` sets the WiFi mode, client SSID/password and AP SSID/password.
    * `/config_network` sets the IP, DHCP and DNS settings.
    * `/config`, `/config_gpio` and `/config_mqtt` set the remaining HFeasy options.
    * `/iweb.html` is the module built-in page; it is only needed to flash firmware or restore the module web pages (see "Default module web pages"). With the HFeasy 1v2 web UI, WiFi parameters are configured on `/config_wifi`.
  * After saving, the device restarts with the new configuration. The `HFeasy` network is no longer available unless AP mode is configured.

# Known supported devices
* Wifi Plug ([Ankuoo REC](http://www.lumitek.cn/en/productsd.php?pid=1095), [Ankuoo NEO](https://www.ankuoo.com/products/?sort=1))

![Wifi Plug](http://www.lumitekgroup.com/upload/2015062911265369.jpg)

* Wifi Module (http://www.lumitek.cn/en/productsd.php?pid=1093)
![Wifi Module](http://www.lumitekgroup.com/upload/2015062315503112.jpg)

* US Wall Dimmer (AW51011D)
<img src="https://images-na.ssl-images-amazon.com/images/I/413UPchrIfL._SL1000_.jpg" width="400">

* US Wall Switch (AW51011) (https://github.com/ljalves/hfeasy/issues/12)

* G-Homa (https://github.com/ljalves/hfeasy/issues/26)

* Any LPB100/LPT100F/LPB130 device should be supported using the custom config option


# Milight hub gateway

The Milight (LimitlessLED) WiFi bridge uses an HF-LPB100 as a WiFi to serial
bridge: a separate MCU on the bridge talks to the 2.4 GHz radio. The bootloader
page at `http://<device_ip>/iweb.html` is therefore the expected one and the
module is recognised by this firmware. However, hfeasy only drives the module
GPIOs (relay, dimmer, LEDs and buttons). It does not implement the UART command
set used by the bridge MCU, so flashing hfeasy replaces the gateway firmware and
the paired lights can no longer be controlled.

The module can still be used with hfeasy as a custom LPB100 device if it is
repurposed and its GPIOs are wired to something hfeasy supports. Back up the
original firmware first: `/iweb.html` can upload a new image but cannot download
the existing one.

## UART protocol

The stock firmware keeps the HF-LPB100 in transparent transmission mode: the
UDP payload bytes are forwarded unchanged to the UART and the bridge MCU
answers on the same UART. Sniffing the UART therefore gives the same frames as
capturing the UDP traffic (port 5987 on the v6/iBox2 bridge), and the protocol
is documented by several Milight projects.

Session (UDP port 5987):

1. Scan: broadcast `13 00 00 00 24 03 <rand:2> 02` + 32 ASCII bytes, or
   `13 00 00 00 0A 03 <rand:2> 11 <mac:6>`.
2. Start session, TX 22 bytes:
   `20 00 00 00 16 02 62 3A D5 ED A3 01 AE 08 2D 46 61 41 A7 F6 DC AF D3 E6 00 00 1E`
   RX: `28 00 00 00 11 00 02 <mac:6> <unknown:6> <session id1> <session id2> 00`.

Command frame (22 bytes):

```
80 00 00 00 11 <id1> <id2> 00 <seq> 00 <cmd:9> <zone> 00 <checksum>
```

* `seq`: sequence number, incremented for every command
* `zone`: 0 = all, 1..4 = zone
* `checksum`: sum of the 9 command bytes + zone + 0x00, modulo 256
* the bridge answers `88 00 00 00 03 00 <seq> 00`

Command bytes (`<cmd:9>`):

```
31 00 00 08 04 01 00 00 00   light on
31 00 00 08 04 02 00 00 00   light off
31 00 00 08 04 05 00 00 00   night light
31 00 00 08 05 64 00 00 00   white light
31 00 00 08 01 RR RR RR RR   colour (RR = colour value, e.g. FF red, 7A green)
31 00 00 08 02 SS 00 00 00   saturation (0x00..0x64)
31 00 00 08 03 BN 00 00 00   brightness (0x00..0x64)
31 00 00 08 05 CT 00 00 00   colour temperature (0x00..0x64)
31 00 00 08 06 MO 00 00 00   mode (0x01..0x09)
31 00 00 08 04 04 00 00 00   mode speed -
31 00 00 08 04 03 00 00 00   mode speed +
```

Adding support to hfeasy means implementing UART TX (and RX for the session)
towards the bridge MCU. The UART settings can be queried from the original
firmware with `AT+UART` or measured while sniffing.

# Building

There is one build per module family, selected with `BOARD`:

* `BOARD=lpb130`: HF-LPB130 modules
* `BOARD=lpxx00`: HF-LPB100 and LPT100F modules (the LPB100/LPXX00 family)

Plain `make` only builds `lpb130`, because the top-level Makefile defaults
to `BOARD=lpb130`. To build for an HF-LPB100, select the board explicitly:

```
BOARD=lpxx00 make            # HF-LPB100 / LPT100F
BOARD=lpb130 make            # HF-LPB130 (same as plain make)
BOARD=lpxx00 make clean      # remove that board's build output
make help                    # list these commands
```

Output per board, in `build/<board>/` (`build/lpb130/` or `build/lpxx00/`):
* `HFEASY.bin`: serial upload image
* `HFEASY_UPGRADE.bin` (or the `--name` file): image to upload through the web interface

Intermediate build artifacts are stored in `build/obj_<board>/`
(`build/obj_lpb130/` or `build/obj_lpxx00/`).

## Building for HF-LPB130 (BOARD=lpb130)

Prerequisites:

* `make`
* gcc-arm-none-eabi 7-2018-q2-update. The Makefile looks for it in
  `/opt/gcc-arm-none-eabi-7-2018-q2-update` by default; point
  `CROSS_COMPILE` at another installation if needed:

```
BOARD=lpb130 make CROSS_COMPILE=/path/to/gcc-arm-none-eabi-7-2018-q2-update/bin/arm-none-eabi-
```

* A 32-bit loader/libc to run `boards/common/tools/gen_upgrade_bin` and
  `boards/lpb130/tools/imgpkt` (both 32-bit Linux binaries). The auto-build
  below installs one in user space with `--setup`.

See also the auto-build for `lpb130` further down, which downloads the
toolchain above automatically.

## Building for HF-LPB100 (BOARD=lpxx00)

An HF-LPB100 is built with `BOARD=lpxx00`, not with plain `make`:

```
BOARD=lpxx00 make
```

Prerequisites (from `boards/lpxx00/Makefile`):

* `make` and Wine (`WINE` overrides the Wine executable)
* Keil MDK ARMCC (`ArmCC.exe`, `ArmLink.exe`, `fromelf.exe`) installed
  under Wine, in `C:/Keil_v5/ARM/ARMCC/Bin` by default; override with
  `KEIL_ARMCC_BIN` if needed
* The ARM CMSIS Pack 5.4.0 (`ARM.CMSIS.5.4.0`) headers at
  `C:\Keil_v5\ARM\PACK\ARM\CMSIS\5.4.0\CMSIS\Core\Include` and
  `C:\Keil_v5\ARM\PACK\ARM\CMSIS\5.4.0\Device\ARM\ARMCM3\Include`.
  These two include paths are hard-coded in `boards/lpxx00/Makefile`, so a
  non-default Keil location also needs those paths adjusted there.

On Windows, `boards/lpxx00/HFEASY.uvprojx` can be opened in Keil uVision
instead: build target `LPXX00`. Its after-build steps run `fromelf` and
`gen_upgrade_bin.exe`, producing the same `build/lpxx00/HFEASY.bin` and
`HFEASY_UPGRADE.bin`.

There is no auto-setup script for `lpxx00`: `boards/lpb130/tools/build.sh`
below is for `lpb130` only (it passes `BOARD=lpb130` to make).

# Updating firmware
Use the web upgrade file through the web interface (main page, *Upgrade firmware*,
or the module `iweb.html` page on old firmware):
* LPB130: `LPB130_UPGRADE.bin` (HFEASY_UPGRADE.bin)
* LPXX00: `LPXX00_UPGRADE.bin`

Do not upload the UART/serial file (`*_UART_*.bin`, `*_SERIAL_*.bin`, `HFEASY.bin`)
through the web page: that file is only for the serial bootloader (UART0, xmodem).
Uploading it through the web page cannot work (the web flasher needs the
`*_UPGRADE.bin` header); current firmware rejects it with an error before erasing
anything instead of reporting a false success and booting the old version again.



# Alternative auto-build for lpb130

Linux or WSL (Debian/Ubuntu), no root needed. From the repository root:

```
bash boards/lpb130/tools/build.sh --setup     # once: arm-none-eabi-gcc 7-2018-q2, make, 32bit loader
bash boards/lpb130/tools/build.sh             # build
bash boards/lpb130/tools/build.sh --name HFEASY_WEB_UPGRADE_LPB130_V11.bin   # custom name for the web upgrade file
bash boards/lpb130/tools/build.sh --songs   # with the buzzer melodies (they do not fit the LPB130 flash: the size check fails there; for other modules)
```


Tools are installed in `~/.hfeasy-tools` (override with `HFEASY_TOOLS`). The build runs in a temporary copy, so a repository path containing spaces is fine.


# Firmware
* [Releases](https://github.com/ljalves/hfeasy/releases/)

* [Old download place](https://drive.google.com/open?id=1HWl-QiYM2u8lW9TAv1M6Kr9DPkj1_wRG)
* hfeasy 0v7
  * Changes:
    * MQTT fixes: Publish state when sub and pub topics are different
* hfeasy 0v6
  * Changes:
    * Added WiFi LED config option (under /config)
    * US wall dimmer module is now supported
* hfeasy 0v5
  * Changes:
    * Due to limited webpage size, config was split in 2 pages (/config and /config_mqtt)
    * Added "HTTP auth" config option (sets authentication ON for all webpages)
    * Increased switch debounce time (should fix random turn ons/offs)
    * /state webpage changed to JSON format - if your setup parses the previous webpage output, you need to change it.
* hfeasy 0v4
  * Changes:
    * Added more status (hostname and uptime)
    * Fixed missing HTTP headers
    * More robust switch debouncer for on/off module
* hfeasy 0v3
  * Changes:
    * Added MQTT QoS setting
    * Added module hostname setting
    * Added on/off countdown timers (http://\<ip\>/timer)
* hfeasy 0v2
  * Changes:
    * Added MQTT authentication
    * Added recovery mode for both devices: press the switch 6 times withing 2 sec and the device enters AP mode and resets config
    * Added buzzer driver (for on/off module only). Right now just for fun, try: http://\<ip\>/state?tone=3 (dont go > 21)
* haeasy 0v1
  * Initial release

* Original firmware:
  * Also available on the gdrive folder + factory webpage .bin

# Device info
All devices have a hard-coded firmware flash webpage at: http://\<deviceip\>/iweb.html

This webpage allows to configure the device wifi parameters and flash new firmware.
No matter which firmware you flash, this webpage is always there (make the device almost "unbrickable").

There is another webpage at: http://\<deviceip\>/

In here you can setup the wifi parameters, change the access user/pass and flash new firmware too.
The access to there webpages is password protected.
The user/pass defaults to admin/admin.
If you upgrade to the latest official firmware, the user/pass is changed to admin/Lumlink@100

# Backing up the original firmware before flashing

`/iweb.html` only flashes a new image. It has no command to read the current
one, so the backup has to be made from the hardware.

On HF-LPB100/LPT100F devices the firmware is stored on an external SPI NOR
flash chip. The only known way to dump it is to read that chip with a
programmer:

1. Open the device and identify the 8-pin SPI NOR flash chip.
2. Read the whole chip with a programmer. Removing the chip and using a
   socket/adapter is the most reliable option; an in-circuit clip can work but
   the rest of the board must be unpowered and must not drive the flash pins.
3. Keep the full chip dump, not only the application area, and verify that it
   can be written back before flashing hfeasy.

HF-LPB130 devices are recovered through the serial bootloader
(`boards/lpb130/tools/bootloader_lpb130.bin`), but that bootloader does not
read back the current image either. Keep the original release binary if you
need an exact copy.

# TODO
* ... suggestions are welcome (open an issue)

## Default module web pages

`boards/lpb130/web/hfeasy-webpage.bin` is a backup of the default web partition of the module (see `boards/lpb130/web/README.md`), to restore a module whose web access was broken by "Upgrade customized webpage".
