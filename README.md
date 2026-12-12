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

# TODO
* ... suggestions are welcome (open an issue)

## Default module web pages

`boards/lpb130/web/hfeasy-webpage.bin` is a backup of the default web partition of the module (see `boards/lpb130/web/README.md`), to restore a module whose web access was broken by "Upgrade customized webpage".
