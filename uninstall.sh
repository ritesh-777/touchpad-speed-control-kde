#!/usr/bin/env bash
# Stops the service, which restores the normal speed, and removes its files.
NAME=touchpad-speed-control-kde
DEST="$HOME/.local/share/$NAME"
systemctl --user disable --now $NAME.service
PAGE=$(cat "$DEST/settings-page" 2>/dev/null)
if [ -f "$PAGE" ]; then
    echo "Removing the page from System Settings. This step needs your password."
    sudo rm -f "$PAGE" || echo "The page is still there: $PAGE"
fi
rm -rf "$HOME/.local/share/plasma/plasmoids/io.github.ritesh777.touchpadspeedcontrol"
rm -f ~/.config/systemd/user/$NAME.service ~/.local/bin/$NAME ~/.local/share/applications/$NAME{,-service}.desktop
rm -f "$DEST"/{$NAME,uninstall.sh,settings-page} "$DEST/kwin/main.js"
rmdir "$DEST/kwin" "$DEST" 2>/dev/null
systemctl --user daemon-reload
echo "Removed. Your settings are still in ~/.config/$NAME.conf"
