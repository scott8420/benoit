#!/usr/bin/env bash
# ─────────────────────────────────────────────────────────────────────────────
# uninstall.sh -- remove what install.sh put in, exactly: the paths listed in
# PREFIX/share/benoit/install-manifest.txt, and only those inside PREFIX.
#
#   ./uninstall.sh                 from ~/.local
#   ./uninstall.sh --system        from /usr/local (sudo)
#   ./uninstall.sh --prefix DIR    from DIR
#   ./uninstall.sh --purge         also settings, recents and cache
#                                  (never your documents or saved maps)
# ─────────────────────────────────────────────────────────────────────────────
set -euo pipefail

APP=benoit
APP_ID=io.github.scott8420.Benoit
PREFIX="$HOME/.local"
PURGE=0

while [ $# -gt 0 ]; do
    case "$1" in
        --system) PREFIX=/usr/local ;;
        --prefix) shift; PREFIX="${1:?--prefix needs a directory}" ;;
        --purge)  PURGE=1 ;;
        -h|--help) sed -n '3,11p' "$0"; exit 0 ;;
        *) echo "Unknown option: $1 (see --help)" >&2; exit 2 ;;
    esac
    shift
done
PREFIX="$(cd "${PREFIX%/}" 2>/dev/null && pwd)" || { echo "No such prefix." >&2; exit 1; }
MANIFEST="$PREFIX/share/$APP/install-manifest.txt"
[ -f "$MANIFEST" ] || { echo "Benoit isn't installed in $PREFIX (no $MANIFEST)." >&2; exit 1; }

SUDO=""; [ -w "$PREFIX" ] && [ -w "$MANIFEST" ] || SUDO=sudo

n=0
while IFS= read -r f; do
    [ -n "$f" ] || continue
    case "$f" in "$PREFIX"/*) ;; *) echo "Skipped (outside $PREFIX): $f" >&2; continue ;; esac
    case "$f" in *..*) echo "Skipped (odd path): $f" >&2; continue ;; esac
    if [ -e "$f" ] || [ -L "$f" ]; then $SUDO rm -f -- "$f"; n=$((n+1)); fi
done < "$MANIFEST"
$SUDO rmdir "$PREFIX/share/$APP" 2>/dev/null || true

command -v gtk-update-icon-cache   >/dev/null && $SUDO gtk-update-icon-cache -qtf "$PREFIX/share/icons/hicolor" 2>/dev/null || true
command -v update-desktop-database >/dev/null && $SUDO update-desktop-database -q "$PREFIX/share/applications" 2>/dev/null || true
echo "Removed $n file(s) from $PREFIX."

if [ "$PURGE" = 1 ]; then
    for d in "${XDG_CONFIG_HOME:-$HOME/.config}/$APP" \
             "${XDG_DATA_HOME:-$HOME/.local/share}/$APP" \
             "${XDG_CACHE_HOME:-$HOME/.cache}/$APP"; do
        [ -e "$d" ] && rm -rf -- "$d" && echo "Purged: $d"
    done
    echo "Your documents and saved work are untouched."
fi
