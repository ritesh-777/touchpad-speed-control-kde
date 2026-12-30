#!/usr/bin/env bash
# Installs or updates Touchpad Speed Control for the current user. Piped from curl it
# downloads the latest release; run from a checkout it builds and installs that.
# Only the page in System Settings needs a password, because it goes in a system folder.
set -e

NAME=touchpad-speed-control-kde
RELEASE="https://github.com/ritesh-777/$NAME/releases/latest/download"
PAGE=plasma/kcms/systemsettings/kcm_touchpadspeedcontrol.so
DEST="$HOME/.local/share/$NAME"
APPLET="$HOME/.local/share/plasma/plasmoids/io.github.ritesh777.touchpadspeedcontrol"

fail() { echo "Error: $*" >&2; exit 1; }

# Whether every library a program needs is here, in a new enough version.
runs_here() { ! LC_ALL=C ldd "$1" 2>&1 | grep -q 'not found'; }

settings_page() {
    local app plugins page=$SRC/kcm/${PAGE##*/} sudo=sudo
    app=$(command -v systemsettings) || return 0
    # Some systems open their own settings app instead of KDE's.
    [ "$(basename "$(readlink -f "$app")")" = systemsettings ] || return 0
    if [ ! -f "$page" ] || ! runs_here "$page"; then
        echo "The page in System Settings needs Qt 6.8 or newer, so it was left out."
        return 0
    fi
    for plugins in /usr/lib/*-linux-gnu/qt6/plugins /usr/lib64/qt6/plugins /usr/lib/qt6/plugins ""; do
        [ -d "$plugins/${PAGE%/*}" ] && break
    done
    [ -n "$plugins" ] || return 0
    echo "$plugins/$PAGE" > "$DEST/settings-page"
    [ "$(sha256sum <"$page")" != "$(sha256sum 2>/dev/null <"$plugins/$PAGE")" ] || return 0
    echo
    echo "Adding the page to System Settings. This step needs your password (Ctrl+C to skip it)."
    [ "$(id -u)" = 0 ] && sudo=
    $sudo install -m 644 "$page" "$plugins/$PAGE" ||
        echo "The page was not added. Everything else works: open Touchpad Speed Control from the app menu."
}

main() {
    echo "Installing Touchpad Speed Control for KDE..."
    [ ! -e "/usr/lib/$NAME" ] || fail "it is already installed as a package. Update or remove that package instead."
    kwin_wayland --version 2>/dev/null | grep -q '^kwin 6\.' || fail "this needs KDE Plasma 6 on Wayland."

    SRC=
    [ ! -f "${BASH_SOURCE[0]:-}" ] || SRC=$(cd "$(dirname "$(readlink -f "${BASH_SOURCE[0]}")")" && pwd)
    if [ -f "$SRC/applet/metadata.json" ]; then
        if [ -f "$SRC/Makefile" ]; then
            make -C "$SRC" $NAME
            make -C "$SRC" kcm >/dev/null 2>&1 || echo "Without the Qt 6 and KDE Frameworks 6 headers the page in System Settings is not built."
        fi
    else
        TMP=$(mktemp -d); trap 'rm -rf "$TMP"' EXIT; SRC=$TMP
        curl -fsSL "$RELEASE/$NAME-$(uname -m).tar.gz" -o "$TMP/release.tar.gz" || fail "could not download the release for $(uname -m)."
        tar -xzf "$TMP/release.tar.gz" -C "$TMP"
    fi
    runs_here "$SRC/$NAME" || fail "this system is too old for the ready-made program. Build it from the source instead."

    mkdir -p "$DEST/kwin" ~/.config/systemd/user ~/.local/bin ~/.local/share/applications
    install -m 755 "$SRC/$NAME" "$SRC/uninstall.sh" "$DEST/"
    install -m 644 "$SRC/kwin/main.js" "$DEST/kwin/"
    install -m 644 "$SRC/$NAME.service" ~/.config/systemd/user/
    rm -rf "$APPLET"; mkdir -p "$APPLET"; cp -r "$SRC/applet/." "$APPLET/"
    install -m 644 "$SRC/$NAME.desktop" ~/.local/share/applications/
    sed "s#@PROGRAM@#$DEST/$NAME#" "$SRC/$NAME-service.desktop" > ~/.local/share/applications/$NAME-service.desktop
    ln -sf "$DEST/$NAME" ~/.local/bin/$NAME
    systemctl --user daemon-reload
    systemctl --user enable $NAME.service
    systemctl --user restart $NAME.service

    echo
    echo "Installed version $(cat "$SRC/VERSION"). It is running now and starts by itself when you log in."
    echo "Open Touchpad Speed Control from the app menu."
    settings_page
}

# Called last, so a download that breaks off runs nothing.
main "$@"
