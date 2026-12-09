#!/bin/sh
# Open Willow Mobile at desktop sign-in (XDG autostart) without the emulator GUI.
#   install-startup.sh [--remove]
set -eu
tools_dir=$(cd -- "$(dirname -- "$0")" && pwd)
repo_root=$(dirname -- "$tools_dir")
autostart_dir="${XDG_CONFIG_HOME:-$HOME/.config}/autostart"
entry="$autostart_dir/mgba-willow.desktop"

if [ "${1:-}" = "--remove" ]; then
	if [ -f "$entry" ]; then
		rm -f -- "$entry"
		echo "Willow no longer opens when you sign in."
	else
		echo "Willow was not set to open when you sign in."
	fi
	exit 0
fi

launcher="$tools_dir/launch-linux.sh"
[ -f "$launcher" ] || { echo "Launcher is missing: $launcher" >&2; exit 1; }
mkdir -p "$autostart_dir"
cat >"$entry" <<DESKTOP
[Desktop Entry]
Type=Application
Name=mGBA Willow Mobile
Comment=Serve Willow Mobile at sign-in (tray only, no emulator window)
Exec=/bin/bash "$launcher" --background
Path=$repo_root
Icon=$repo_root/res/mgba-256.png
Terminal=false
X-GNOME-Autostart-enabled=true
DESKTOP
echo "Willow Mobile will start at sign-in without opening the emulator window."
echo "Check the tray icon for server status, or run Hermes /pair for the private link."
echo 'Open the full GUI later with ./"Launch mGBA.sh" or Open mGBA Willow in the tray.'
echo 'From the checkout, run ./"Launch mGBA.sh" --remove-startup to undo this.'
