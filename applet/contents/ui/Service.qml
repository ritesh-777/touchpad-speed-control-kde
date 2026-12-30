// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import org.kde.plasma.workspace.dbus as DBus

// The background service, for the app and for the page in System Settings.
Item {
    id: root

    readonly property string service: "io.github.ritesh777.TouchpadSpeedControl"
    property var info: ({ serial: 0, master: 1, matching: true, touchpads: 1, list: [], measuring: "", running: false })
    property bool connected: true
    property bool open: false // whether the page is on screen

    function call(member, args, done) {
        const reply = DBus.SessionBus.asyncCall({
            service: service, path: "/TouchpadSpeedControl", iface: service, member: member, arguments: args,
        });
        reply.finished.connect(() => {
            connected = !(reply.isError && reply.error.name.includes("ServiceUnknown"));
            if (done && !reply.isError)
                done(reply.value);
            reply.destroy();
        });
    }
    function show(text) {
        const next = JSON.parse(text);
        if (JSON.stringify(next) !== JSON.stringify(info))
            info = next;
    }
    function refresh() { call("GetState", [], show); }
    function setMaster(speed) { call("SetMaster", [new DBus.double(speed)], refresh); }
    function setMatching(on) { call("SetMatching", [new DBus.bool(on)], refresh); }
    function setApp(app, speed) { call("SetAppSpeed", [new DBus.string(app), new DBus.double(speed)], refresh); }
    function measure(app) { call("Measure", [new DBus.string(app)], refresh); }
    function note(app) {
        if (app.id === info.measuring && !app.rule)
            return info.running ? i18n("Measuring. Leave the touchpad alone") : i18n("Within 1 minute, rest the pointer mid-page in it");
        switch (app.how) {
        case "rule": return i18n("Rule");
        case "chosen": return app.from ? i18n("From the rule %1", app.from) : i18n("Set by you");
        case "matched": return i18n("Matched");
        case "measured": return i18n("Measured and matched");
        case "new": return i18n("Matched when you first open it");
        case "unknown": return i18n("Not recognised. Measure it to match it");
        }
        return "";
    }
    function resetApp(app) { call("ResetApp", [new DBus.string(app)], refresh); }
    function measureHelp(name) {
        return i18n("Use this if %1 still scrolls\ntoo fast or too slow.\n1. Open a long page or list in the app,\nand scroll to the middle, so it can move\nboth up and down.\n2. Now click here and go back to the app,\nwith the pointer in the middle of that page.\n3. Rest the pointer there and leave the\ntouchpad alone. It scrolls a little by itself.\n4. Wait for the notification that says\nwhether it worked.", name);
    }

    // While this is open, the service answers as soon as something changes.
    Item {
        id: live
        readonly property bool open: root.open
        property bool waiting: false

        function wait() {
            if (!open || waiting)
                return;
            waiting = true;
            const reply = DBus.SessionBus.asyncCall({
                service: root.service, path: "/TouchpadSpeedControl", iface: root.service, member: "WaitState",
                arguments: [new DBus.int32(root.info.serial)],
            });
            reply.finished.connect(() => {
                waiting = false;
                // No answer within the time limit only means that nothing has changed.
                const failed = reply.isError && !/NoReply|Timeout|TimedOut/.test(reply.error.name);
                root.connected = !failed;
                if (!reply.isError)
                    root.show(reply.value);
                reply.destroy();
                if (failed)
                    retry.start();
                else
                    Qt.callLater(wait);
            });
        }
        onOpenChanged: wait()
        Component.onCompleted: wait()

        Timer {
            id: retry
            interval: 2000
            onTriggered: {
                root.info = Object.assign({}, root.info, { serial: 0 });
                live.wait();
            }
        }
    }
}
