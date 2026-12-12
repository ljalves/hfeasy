# Release notes

## Unreleased

### Fixes
- Web firmware upload no longer reports a false success for the wrong file.
  Uploading a UART/serial image (`*_UART_*.bin` / `*_SERIAL_*.bin`) through
  `/upgrade` used to be written and completed, then rejected by the bootloader
  at reboot, so the device came back with the old firmware (issue #46:
  "Can't upgrade to v 1.1", still version 1.0 after a "successful" upload).
  The device now validates the web upgrade header (`HF-LPBX300 Image` on
  LPB130, the 40 byte header on LPXX00) and the file size against that header
  before erasing/writing and before rebooting, and returns a clear error
  telling the user to upload the `*_UPGRADE.bin` web image. The upgrade page
  also warns on UART/SERIAL filenames and on files larger than the LPB130
  372 KB upgrade area.

## v1.2

### Fixes
- **Cron starts after the NTP sync.** At boot the crontab is no longer loaded
  before the clock is valid. Guards: if NTP is disabled (`AT+NTPEN`) the cron
  starts right away; if no sync happens within 120 s, it starts anyway. The web
  interface is never blocked by the wait. Actions never run while the clock is
  not valid.
- Fixed garbage system time on the SDK 4.13 / gcc 7 toolchain (64-bit
  `time_t`): the time is now read directly (`hf_time()`).
- The `/log` page keeps more history (3 KB ring buffer, oldest lines dropped).
- Fixed the build with gcc-arm-none-eabi 7-2018-q2 (`AR`, missing `unistd.h`).

### New
- **Export config** (main page): downloads a JSON file with the HFeasy
  settings, GPIO configuration, IP/NTP/access point settings, crontab and the
  date and time of the export. The Wi-Fi SSID and keys are **not** exported.
  File name: `hfeasy-config_<name>_<YYYYMMDD-HHMMSS>.json`.
- **Import config**: restores such a file. Network settings (Wi-Fi mode, IP,
  DNS, access point, web login) are only applied when the option is checked.
  Nothing is written to flash until "Save to flash and restart" is clicked.
- **Export module web pages**: downloads the web partition of the module as a
  `.zip`, to restore a module broken by "Upgrade customized webpage". The
  default pages are provided in `boards/lpb130/web/` (see
  `boards/lpb130/web/README.md`).
- **Crontab** up to 299 characters (was 99), edited through a POST form.
  New examples on `/timer`: Mon-Fri and Sat-Sun slots, with the reminder that
  times are UTC + the timezone set on the NTP page.
- **Upgrade page** (`/upgrade`) with a clear warning: "Upgrade customized
  webpage" replaces the default upgrade page and can make the module
  unreachable.
- Build date shown on the main page and in the export.
- `boards/lpb130/tools/build.sh`: reproducible build and web upgrade image on Linux/WSL
  (`--setup`, `--name`, `--songs`).

### Notes
- The LPB130 code area is 588 KB: the image is checked by
  `boards/lpb130/tools/build.sh`
  (larger images are silently refused by the module upgrade). Buzzer melodies
  do not fit and are disabled by default; use
  `boards/lpb130/tools/build.sh --songs` or
  `make BUZZER_SONGS=1` for other modules.
- After a failed upgrade, power-cycle the module before trying again.
- Stored configuration is unchanged (same layout, `cron_more` appended at the
  end): upgrading keeps the existing settings.
