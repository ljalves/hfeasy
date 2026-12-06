#!/bin/bash
#
# Build hfeasy for the LPB130 and generate the web-upgrade binary.
# Runs on Linux or WSL (Debian/Ubuntu). No root needed.
#
# Usage:
#   boards/lpb130/tools/build.sh --setup            download toolchain/helpers (once)
#   boards/lpb130/tools/build.sh                    build
#   boards/lpb130/tools/build.sh --name NAME.bin    custom web-upgrade filename
#
# Output (in build/lpb130/):
#   HFEASY.bin           serial upload image
#   HFEASY_UPGRADE.bin   web upload image (or NAME.bin with --name)
#
# Environment:
#   HFEASY_TOOLS   where tools are installed (default: ~/.hfeasy-tools)
#
# Notes:
#  - The build is done in a temporary copy: the SDK makefiles break on paths
#    containing spaces (ex: "C:\Source Dev\...", seen as /mnt/c/Source Dev/...).
#  - boards/common/tools/gen_upgrade_bin and boards/lpb130/tools/imgpkt are
#    32bit x86 Linux binaries; if
#    the system cannot run them natively, the i386 libc downloaded by --setup
#    is used.

set -e

TOOLS_DIR="${HFEASY_TOOLS:-$HOME/.hfeasy-tools}"
GCC_NAME=gcc-arm-none-eabi-7-2018-q2-update
GCC_URL=https://developer.arm.com/-/media/Files/downloads/gnu-rm/7-2018q2/$GCC_NAME-linux.tar.bz2
DEB_POOL=http://deb.debian.org/debian/pool/main
HOST="$TOOLS_DIR/host"
I386="$TOOLS_DIR/i386"

REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
SETUP=0
SONGS=0
UPGRADE_NAME=HFEASY_UPGRADE.bin

while [ $# -gt 0 ]; do
	case "$1" in
		--setup) SETUP=1 ;;
		--songs) SONGS=1 ;;
		--name) shift; UPGRADE_NAME="$1" ;;
		-h|--help) sed -n '2,24p' "$0"; exit 0 ;;
		*) echo "unknown option: $1" >&2; exit 1 ;;
	esac
	shift
done

# --- environment for tools installed in user space ---
export PATH="$HOST/usr/bin:$PATH"
export LD_LIBRARY_PATH="$HOST/usr/lib/x86_64-linux-gnu:$HOST/lib/x86_64-linux-gnu:$LD_LIBRARY_PATH"

# fetch_deb <pool dir> <package> <dest dir>: download the latest amd64 .deb
# straight from the pool (apt indexes may be stale and root is not needed)
fetch_deb() {
	local dir="$1" pkg="$2" dest="$3" file
	file=$(curl -fsSL "$DEB_POOL/$dir/" | grep -o "href=\"${pkg}_[^\"]*_amd64.deb\"" \
		| sed 's/href="//;s/"$//' | sort -V | tail -1)
	[ -n "$file" ] || { echo "cannot find $pkg in $DEB_POOL/$dir" >&2; exit 1; }
	mkdir -p "$dest"
	curl -fsSL -o "$dest/$file" "$DEB_POOL/$dir/$file"
	dpkg -x "$dest/$file" "$dest"
}

setup() {
	command -v curl >/dev/null || { echo "curl is required" >&2; exit 1; }
	command -v dpkg >/dev/null || { echo "dpkg is required (Debian/Ubuntu)" >&2; exit 1; }
	mkdir -p "$TOOLS_DIR"

	if ! command -v make >/dev/null; then
		echo "== installing make"
		fetch_deb m/make-dfsg make "$HOST"
	fi
	if ! command -v bzip2 >/dev/null; then
		echo "== installing bzip2"
		fetch_deb b/bzip2 bzip2 "$HOST"
		fetch_deb b/bzip2 libbz2-1.0 "$HOST"
	fi
	if [ ! -x "$TOOLS_DIR/$GCC_NAME/bin/arm-none-eabi-gcc" ]; then
		echo "== downloading $GCC_NAME (~100MB)"
		curl -fL -o "$TOOLS_DIR/gcc.tar.bz2" "$GCC_URL"
		tar -C "$TOOLS_DIR" -xjf "$TOOLS_DIR/gcc.tar.bz2"
		rm -f "$TOOLS_DIR/gcc.tar.bz2"
	fi
	if [ ! -e /lib/ld-linux.so.2 ] && [ ! -x "$I386/usr/lib32/ld-linux.so.2" ]; then
		echo "== installing 32bit loader (for gen_upgrade_bin)"
		fetch_deb g/glibc libc6-i386 "$I386"
	fi
	echo "== setup done in $TOOLS_DIR"
}

[ "$SETUP" = 1 ] && setup

CROSS="$TOOLS_DIR/$GCC_NAME/bin/arm-none-eabi-"
if [ ! -x "${CROSS}gcc" ]; then
	echo "toolchain not found in $TOOLS_DIR: run 'boards/lpb130/tools/build.sh --setup' first" >&2
	exit 1
fi
command -v make >/dev/null || { echo "make not found: run 'boards/lpb130/tools/build.sh --setup'" >&2; exit 1; }

# --- build in a temporary copy (no spaces in the path) ---
WORK="$(mktemp -d /tmp/hfeasy-build.XXXXXX)"
trap 'rm -rf "$WORK"' EXIT
echo "== building in $WORK"
(cd "$REPO" && tar --exclude=.git --exclude=./build -cf - .) | tar -C "$WORK" -xf -
chmod +x "$WORK/boards/common/tools/gen_upgrade_bin" "$WORK/boards/lpb130/tools/imgpkt"

# the default target also runs gen_upgrade_bin, which may not run natively here:
# only the application image is needed from make, we package it ourselves.
( cd "$WORK" && make BOARD=lpb130 CROSS_COMPILE="$CROSS" BUZZER_SONGS=$SONGS > "$WORK/make.log" 2>&1 ) || true
BIN="$WORK/build/lpb130/HFEASY.bin"
# The image (.text + initialised .data, i.e. HFEASY.bin) must fit in the code
# area of the module (FLASH region of the linker script, 588K). The linker only
# checks .text: a larger image links fine but is silently refused by the
# module upgrade, so it is checked here.
LDS="$WORK/sdk/4.13/libs/LPBX3.ld"
LIMIT=$(grep -E '^[[:space:]]*FLASH' "$LDS" | head -1 | sed -n 's/.*LENGTH = \([0-9]*\)K.*/\1/p')
[ -s "$BIN" ] || { grep -E " error|Error" "$WORK/make.log" | head -20; echo "build failed (no HFEASY.bin)" >&2; exit 1; }
BINSIZE=$(stat -c %s "$BIN")
if [ -n "$LIMIT" ]; then
	echo "== image size: $BINSIZE / $((LIMIT*1024)) bytes, margin $((LIMIT*1024-BINSIZE)) bytes"
	if [ "$BINSIZE" -gt $((LIMIT*1024)) ]; then
		echo "ERROR: the image is $((BINSIZE-LIMIT*1024)) bytes too large for the module (it would be refused by the upgrade)" >&2
		exit 1
	fi
fi

# --- web upgrade image ---
PKG="$WORK/pkg"
mkdir -p "$PKG"
cp "$BIN" "$PKG/HFEASY.bin"
cp "$WORK/boards/common/tools/gen_upgrade_bin" "$PKG/gen_upgrade_bin"
cp "$WORK/boards/lpb130/tools/imgpkt" "$PKG/imgpkt.real"
if [ -x "$I386/usr/lib32/ld-linux.so.2" ]; then
	LD="$I386/usr/lib32/ld-linux.so.2 --library-path $I386/usr/lib32"
	printf '#!/bin/sh\nexec %s %s/imgpkt.real "$@"\n' "$LD" "$PKG" > "$PKG/imgpkt"
	chmod +x "$PKG/imgpkt"
	( cd "$PKG" && timeout 120 $LD ./gen_upgrade_bin HFEASY.bin HFEASY_UPGRADE.bin ./imgpkt >/dev/null )
else
	cp "$PKG/imgpkt.real" "$PKG/imgpkt"
	( cd "$PKG" && timeout 120 ./gen_upgrade_bin HFEASY.bin HFEASY_UPGRADE.bin ./imgpkt >/dev/null )
fi
[ -s "$PKG/HFEASY_UPGRADE.bin" ] || { echo "upgrade image generation failed" >&2; exit 1; }
# the compressed upgrade file must fit in the upgrade area (372K)
UPSIZE=$(stat -c %s "$PKG/HFEASY_UPGRADE.bin")
if [ "$UPSIZE" -gt $((372*1024)) ]; then
	echo "ERROR: upgrade file too large ($UPSIZE > $((372*1024)))" >&2
	exit 1
fi

OUT="$REPO/build/lpb130"
mkdir -p "$OUT"
cp "$BIN" "$OUT/HFEASY.bin"
cp "$PKG/HFEASY_UPGRADE.bin" "$OUT/$UPGRADE_NAME"
echo "== done"
ls -l "$OUT/HFEASY.bin" "$OUT/$UPGRADE_NAME"
