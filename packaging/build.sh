#!/bin/bash
# Builds dist/*.tar.gz, which install.sh downloads, and dist/*.deb. With packaging/key.asc present, the package also adds the
# update repository, so apt finds new versions. COPR builds the rpm (srpm.sh).
set -euo pipefail
cd "$(dirname "$(readlink -f "$0")")/.."
NAME=touchpad-speed-control-kde VERSION=$(cat VERSION) SITE=${SITE:-https://ritesh-777.github.io/touchpad-speed-control-kde}
HOME_PAGE=https://github.com/ritesh-777/touchpad-speed-control-kde
SUMMARY="Same touchpad scroll speed in every app on KDE Plasma"
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT; mkdir -p dist
ARCH=$(dpkg --print-architecture)
make LDFLAGS="${LDFLAGS:-} -s" touchpad-speed-control-kde kcm

D=$W/deb; packaging/files.sh "$D" "/usr/lib/$(dpkg-architecture -qDEB_HOST_MULTIARCH 2>/dev/null || gcc -print-multiarch)/qt6/plugins"; mkdir -p "$D/DEBIAN"
install -Dm644 packaging/copyright "$D/usr/share/doc/$NAME/copyright"
if [ -f packaging/key.asc ]; then
    install -d "$D/usr/share/keyrings" "$D/etc/apt/sources.list.d"
    gpg --batch --yes --dearmor -o "$D/usr/share/keyrings/$NAME.gpg" packaging/key.asc
    printf 'Types: deb\nURIs: %s/deb\nSuites: ./\nSigned-By: /usr/share/keyrings/%s.gpg\n' "$SITE" "$NAME" > "$D/etc/apt/sources.list.d/$NAME.sources"
    echo "/etc/apt/sources.list.d/$NAME.sources" > "$D/DEBIAN/conffiles"
    chmod 644 "$D/usr/share/keyrings/$NAME.gpg" "$D/etc/apt/sources.list.d/$NAME.sources"
fi
cat > "$D/DEBIAN/control" <<C
Package: $NAME
Version: $VERSION
Architecture: $ARCH
Section: kde
Priority: optional
Maintainer: ritesh-777 <ritesh-777@users.noreply.github.com>
Depends: libc6 (>= 2.38), libstdc++6 (>= 13), libsystemd0 (>= 247), kwin-wayland, plasma-workspace, libqt6core6t64 (>= 6.8), libqt6qml6, libkf6coreaddons6, libkf6kcmutilsquick6, qml6-module-org-kde-kcmutils
Recommends: systemsettings
Homepage: $HOME_PAGE
Description: $SUMMARY
 Chromium, GTK and Qt apps scroll very different distances for the same
 finger movement. This matches them to one speed that you choose.
C
printf '#!/bin/sh\nset -e\n[ "$1" = configure ] && systemctl --global enable %s.service || true\n' $NAME > "$D/DEBIAN/postinst"
{ echo '#!/bin/sh'; echo 'if [ "$1" = remove ]; then'; cat packaging/stop.sh; echo fi; echo 'exit 0'; } > "$D/DEBIAN/prerm"
chmod 755 "$D/DEBIAN/postinst" "$D/DEBIAN/prerm"; find "$D" -type d -exec chmod 755 {} +
dpkg-deb --root-owner-group --build "$D" "dist/${NAME}_${VERSION}_$ARCH.deb"

# No version in this name: install.sh always fetches the latest release.
tar --owner=0 --group=0 -czf "dist/$NAME-$(uname -m).tar.gz" VERSION LICENSE install.sh uninstall.sh $NAME $NAME.service $NAME.desktop $NAME-service.desktop kwin applet kcm/kcm_touchpadspeedcontrol.so
