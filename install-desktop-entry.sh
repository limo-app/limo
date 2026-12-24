#!/bin/bash
# Adds a local build of Limo to the current user's application menu.
# Run this again after moving the repository.

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
DATA_DIR="${XDG_DATA_HOME:-$HOME/.local/share}"
APP_DIR="$DATA_DIR/applications"
THEME_DIR="$DATA_DIR/icons/hicolor"
ICON_DIR="$THEME_DIR/512x512/apps"

# Paths containing special characters have to be quoted and escaped in Exec.
exec_path="${SCRIPT_DIR//%/%%}/run-limo.sh"
if [[ "$exec_path" =~ [^a-zA-Z0-9_./%+,:@-] ]]; then
  exec_path="\"$(printf '%s' "$exec_path" | sed -e 's/[\\"`$]/\\&/g' -e 's/\\/\\\\/g')\""
fi

mkdir -p "$APP_DIR" "$ICON_DIR"

install -m 644 "$SCRIPT_DIR/install_files/limo.png" "$ICON_DIR/limo.png"
# Icon caches older than the theme directory are ignored.
touch "$THEME_DIR"

# Replace the file instead of writing to it, in case it is a link.
tmp_file="$(mktemp "$APP_DIR/.limo.desktop.XXXXXX")"
trap 'rm -f "$tmp_file"' EXIT
while IFS= read -r line || [[ -n "$line" ]]; do
  [[ "$line" == Exec=* ]] && line="Exec=$exec_path %u"
  printf '%s\n' "$line"
done < "$SCRIPT_DIR/install_files/limo.desktop" > "$tmp_file"
chmod 644 "$tmp_file"
mv -f "$tmp_file" "$APP_DIR/limo.desktop"

# Registers Limo as a handler for nxm:// links.
if command -v update-desktop-database > /dev/null; then
  update-desktop-database "$APP_DIR"
fi

echo "Installed $APP_DIR/limo.desktop"
