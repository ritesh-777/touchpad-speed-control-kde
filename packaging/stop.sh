# Run before removal: stops the service for signed-in users, which restores the normal speed.
for d in /run/user/*; do
    u=${d##*/}
    [ "$u" -ge 1000 ] 2>/dev/null && systemctl --user -M "$u@" stop touchpad-speed-control-kde.service 2>/dev/null
done
systemctl --global disable touchpad-speed-control-kde.service 2>/dev/null || true
