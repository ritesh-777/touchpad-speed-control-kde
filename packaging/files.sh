#!/bin/bash
# Copies the files every package installs: files.sh <root> <folder of Qt 6 plugins>
set -euo pipefail
cd "$(dirname "$(readlink -f "$0")")/.."
N=touchpad-speed-control-kde; L=$1/usr/lib/$N
install -Dm755 touchpad-speed-control-kde "$L/touchpad-speed-control-kde"
install -Dm644 kwin/main.js "$L/kwin/main.js"
install -Dm644 touchpad-speed-control-kde.service "$1/usr/lib/systemd/user/$N.service"
sed -i "s#%h/.local/share/$N#/usr/lib/$N#" "$1/usr/lib/systemd/user/$N.service"
mkdir -p "$1/usr/bin"; ln -sfn ../lib/$N/touchpad-speed-control-kde "$1/usr/bin/$N"
A=$1/usr/share/plasma/plasmoids/io.github.ritesh777.touchpadspeedcontrol
(cd applet && find . -type f -exec install -Dm644 {} "$A/{}" \;)
install -Dm644 touchpad-speed-control-kde-service.desktop "$1/usr/share/applications/$N-service.desktop"
sed -i "s#@PROGRAM@#/usr/lib/$N/$N#" "$1/usr/share/applications/$N-service.desktop"
install -Dm644 touchpad-speed-control-kde.desktop "$1/usr/share/applications/touchpad-speed-control-kde.desktop"
install -Dm644 kcm/kcm_touchpadspeedcontrol.so "$1$2/plasma/kcms/systemsettings/kcm_touchpadspeedcontrol.so"
