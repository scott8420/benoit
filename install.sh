#!/usr/bin/env bash
# ─────────────────────────────────────────────────────────────────────────────
# install.sh -- install Benoit.
#
#   ./install.sh                 into ~/.local (no sudo)
#   ./install.sh --system        into /usr/local (sudo)
#   ./install.sh --prefix DIR    into DIR (sudo only if DIR isn't writable)
#   ./install.sh --build         run ./build.sh first (combines with the above)
#
# Installs:  PREFIX/bin/benoit
#            PREFIX/share/applications/io.github.scott8420.Benoit.desktop
#            PREFIX/share/dbus-1/services/io.github.scott8420.Benoit.service
#            PREFIX/share/icons/hicolor/{scalable,symbolic}/apps/...
#            PREFIX/share/benoit/install-manifest.txt   (what uninstall.sh removes)
# Re-run after pulling changes. Safe while Benoit runs: the binary is replaced
# beside, then renamed, never overwritten in place.
# ─────────────────────────────────────────────────────────────────────────────
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")"

APP=benoit
APP_ID=io.github.scott8420.Benoit
PREFIX="$HOME/.local"
DO_BUILD=0

while [ $# -gt 0 ]; do
    case "$1" in
        --system) PREFIX=/usr/local ;;
        --prefix) shift; PREFIX="${1:?--prefix needs a directory}" ;;
        --build)  DO_BUILD=1 ;;
        -h|--help) sed -n '3,17p' "$0"; exit 0 ;;
        *) echo "Unknown option: $1 (see --help)" >&2; exit 2 ;;
    esac
    shift
done
PREFIX="${PREFIX%/}"

[ "$DO_BUILD" = 1 ] && ./build.sh
[ -x "build/$APP" ] || { echo "No build/$APP -- run ./build.sh (or ./install.sh --build) first." >&2; exit 1; }

# sudo only if the prefix (or its nearest existing parent) isn't writable.
probe="$PREFIX"; while [ ! -e "$probe" ]; do probe="$(dirname "$probe")"; done
SUDO=""; [ -w "$probe" ] || SUDO=sudo

BINDIR="$PREFIX/bin"
SHARE="$PREFIX/share"
MANIFEST="$SHARE/$APP/install-manifest.txt"
files=()

put() {   # put MODE SRC DEST -- copy beside, then rename; record DEST
    local mode="$1" src="$2" dest="$3"
    $SUDO mkdir -p "$(dirname "$dest")"
    $SUDO install -m "$mode" "$src" "$dest.new" && $SUDO mv -f "$dest.new" "$dest"
    files+=("$dest")
}

tmp="$(mktemp -d)"; trap 'rm -rf "$tmp"' EXIT
sed "s#@BINDIR@#$BINDIR#g" "data/$APP_ID.desktop.in" > "$tmp/$APP_ID.desktop"
sed "s#@BINDIR@#$BINDIR#g" "data/$APP_ID.service.in" > "$tmp/$APP_ID.service"

put 755 "build/$APP"                     "$BINDIR/$APP"
put 644 "$tmp/$APP_ID.desktop"           "$SHARE/applications/$APP_ID.desktop"
put 644 "$tmp/$APP_ID.service"           "$SHARE/dbus-1/services/$APP_ID.service"
put 644 "data/$APP_ID.svg"               "$SHARE/icons/hicolor/scalable/apps/$APP_ID.svg"
put 644 "resources/icons/scalable/apps/$APP-logo-symbolic.svg" \
                                         "$SHARE/icons/hicolor/symbolic/apps/$APP_ID-symbolic.svg"

printf '%s\n' "${files[@]}" "$MANIFEST" > "$tmp/manifest"
put 644 "$tmp/manifest" "$MANIFEST"

command -v gtk-update-icon-cache   >/dev/null && $SUDO gtk-update-icon-cache -qtf "$SHARE/icons/hicolor" 2>/dev/null || true
command -v update-desktop-database >/dev/null && $SUDO update-desktop-database -q "$SHARE/applications" 2>/dev/null || true

echo "Installed Benoit into $PREFIX ($((${#files[@]} - 1)) files + manifest)."
case ":$PATH:" in *":$BINDIR:"*) ;; *) echo "Note: $BINDIR is not on your PATH (the app grid doesn't need it)." ;; esac
