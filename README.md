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

Select the board for a Makefile build:

```
BOARD=lpb130 make
BOARD=lpxx00 make
BOARD=lpxx00 make clean
```

The LPXX00 Makefile uses Keil MDK ARMCC through Wine. Override `WINE` or
`KEIL_ARMCC_BIN` if needed.

Output in `build/lpb130/`:
* `HFEASY.bin`: serial upload image
* `HFEASY_UPGRADE.bin` (or the `--name` file): image to upload through the web interface

Intermediate build artifacts are stored in `build/obj_${BOARD}/`.



# Aternative auto-build for lpb130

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

# Serial (UART) flashing

Some stock firmwares, for example on G-Homa EMW302WF-CTL units, do not expose a
working web server. These devices can be recovered over the UART of the Wi-Fi
module. The UART is on the Wi-Fi module itself, not on the larger carrier
board. The module is the processor, there is no separate microcontroller to
flash.

* HF-LPB100: UART0 TX pin 39, RX pin 41, GND pins 1, 17, 32, 48,
  +3.3V pins 9, 31, 34, nReload pin 45. The hfeasy `g-homa` preset uses this
  module.
* HF-LPT100F: UART0 TX pin 6, RX pin 5, GND pin 1, +3.3V pin 2, nReload pin 3.
* HF-LPB130: UART1 TX pin 21, RX pin 19, GND pins 1, 17, 18, 34,
  +3.3V pins 9, 20, nReload pin 31.

Use a 3.3 V USB-to-TTL adapter at 115200 8N1, hold nReload low at power-up and
send `HFEASY.bin` with XMODEM. Never connect the device to mains while
flashing. See [SERIAL_FLASHING.md](SERIAL_FLASHING.md) for the full procedure,
the bootloader menu, the G-Homa pin configuration and troubleshooting.

# TODO
* ... suggestions are welcome (open an issue)

## Default module web pages

`boards/lpb130/web/hfeasy-webpage.bin` is a backup of the default web partition of the module (see `boards/lpb130/web/README.md`), to restore a module whose web access was broken by "Upgrade customized webpage".
