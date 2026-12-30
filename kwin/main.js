// SPDX-License-Identifier: GPL-3.0-or-later
// Tells the Touchpad Speed Control service which app is under the pointer,
// because that is the window a scroll goes to.
const SERVICE = "io.github.ritesh777.TouchpadSpeedControl";
let last = "";

function check() {
    const w = workspace.windowAt(workspace.cursorPos, 1)[0];
    const app = w ? String(w.resourceClass || w.desktopFileName) : "";
    const pid = w ? w.pid : 0;
    const window = w ? String(w.internalId) : "";
    // An app's own window, and not a panel, a menu, a dialog of the desktop or our own window.
    const listed = !!w && w.normalWindow && !w.skipTaskbar && !w.transient && !/portal|plasmashell|plasmawindowed/.test(app);
    if (app + window === last)
        return;
    last = app + window;
    callDBus(SERVICE, "/TouchpadSpeedControl", SERVICE, "PointerOver", app, pid, window, listed);
}

// Waits until the pointer rests, so crossing other windows on the way changes
// nothing. A two-finger scroll does not move the pointer, so it is always
// at rest by the time a scroll starts.
const timer = new QTimer();
timer.interval = 30;
timer.singleShot = true;
timer.timeout.connect(check);
function soon() {
    timer.start();
}

// The window under a resting pointer can also change by itself, for example when
// a tiled neighbour closes and this one grows.
function watch(w) {
    [w.frameGeometryChanged, w.stackingOrderChanged, w.minimizedChanged, w.hiddenChanged, w.hiddenByShowDesktopChanged, w.desktopsChanged,
        w.windowClassChanged].forEach(changed => changed && changed.connect(soon));
}

workspace.windowList().forEach(watch);
workspace.windowAdded.connect(w => {
    watch(w);
    soon();
});
workspace.windowRemoved.connect(soon);
workspace.windowActivated.connect(soon);
workspace.currentDesktopChanged.connect(soon);
workspace.currentActivityChanged.connect(soon);
workspace.cursorPosChanged.connect(soon);
check();
