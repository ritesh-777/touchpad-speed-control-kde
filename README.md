# Touchpad Speed Control for KDE

The KDE Plasma version of [Touchpad Speed Control](https://github.com/ritesh-777/touchpad-speed-control) for GNOME. Makes touchpad scrolling feel the same in every app on KDE Plasma (Wayland). You choose one speed, and each app is matched to it.

The same finger movement scrolls Brave and Chrome about 12 times as far as a Qt Quick app. This recognises what the app under the pointer is built with and sets KDE's own touchpad speed to suit.

## Requirements

- KDE Plasma 6 on Wayland
- Qt 6.8 or newer for the page in System Settings. On older systems you get the app without it.

## Installation

### One-Line Install

```bash
curl -fsSL https://raw.githubusercontent.com/ritesh-777/touchpad-speed-control-kde/main/install.sh | bash
```

It starts right away. Your password is asked once, only to add the page to System Settings; press Ctrl+C there to do without the page.

Running the same command again updates it to the latest version.

### Local Install

```bash
git clone https://github.com/ritesh-777/touchpad-speed-control-kde.git
cd touchpad-speed-control-kde
./install.sh
```

This builds it, so it needs a C++ compiler, `make` and the libsystemd headers (`g++ make libsystemd-dev` on Debian, `gcc-c++ make systemd-devel` on Fedora). The page in System Settings also needs the Qt 6 and KDE Frameworks 6 headers.

### Packages

The [releases page](https://github.com/ritesh-777/touchpad-speed-control-kde/releases) also has a `.deb` for Debian and an `.rpm` for Fedora. Log out and back in after installing one. They do not update by themselves.

### Uninstalling

```bash
~/.local/share/touchpad-speed-control-kde/uninstall.sh
```

If you installed a package, remove the `touchpad-speed-control-kde` package instead.

## Use

Open **System Settings > Mouse & Touchpad > Scrolling Speed**. The same controls are in **Touchpad Speed Control** in the app menu, which can also stand in a panel as a widget. The first slider sets every app, and each app has a slider of its own (the arrow keys change it by 1%). Every installed app is listed, and the list follows as you install and remove apps. 100% is the app's own default speed, so with matching on Brave shows about 10%. Turn off **Match apps automatically** to have every app at its own default speed.

The same from a terminal:

    touchpad-speed-control-kde                       # show the current state
    touchpad-speed-control-kde master 1.2            # speed of every app
    touchpad-speed-control-kde matching off          # every app at its own default speed
    touchpad-speed-control-kde app brave-browser 0.3 # this app at 30% of its own default speed
    touchpad-speed-control-kde measure brave-browser # measure how far it scrolls, to match it
    touchpad-speed-control-kde app 'brave-*' 0.3     # every app matching a rule
    touchpad-speed-control-kde app brave-browser reset

The touchpad scroll speed in the system settings also moves the master speed.

## Matching

An app is matched by what it is built with: Chromium, Firefox, GTK 3, GTK 4, Qt Widgets, Qt Quick and LibreOffice apps each scroll their own distance, which does not depend on the display. For an app that is not recognised, or that still feels different, press the measure button beside it, then rest the pointer on a long page in that app. It scrolls the page a little, compares pictures of the window from before and after, and scrolls back. The pictures stay in memory.

A speed you choose for an app is used as it is, and matching leaves it alone.

To measure, the service has KDE's permission to take pictures of windows and to send scrolls (`touchpad-speed-control-kde-service.desktop`). It uses them only while measuring.

## Limits

- Vertical and horizontal scrolling share one speed, as in KDE itself.
- A slow scroll and a quick swipe cannot both match exactly, because apps glide differently after you lift your fingers.
- LibreOffice scrolls whole lines, so it moves further when you zoom into a document. It is matched at 100% zoom.
- An app that is not recognised scrolls at its own speed until you measure it or set its speed.

Licence: GPL-3.0-or-later
