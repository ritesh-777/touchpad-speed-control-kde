// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kcmutils as KCM
import org.kde.kirigami as Kirigami

KCM.ScrollViewKCM {
    id: page

    implicitWidth: Kirigami.Units.gridUnit * 38
    implicitHeight: Kirigami.Units.gridUnit * 32

    Service {
        id: service
        open: page.visible && page.Window.visibility !== Window.Hidden
    }

    component Speed: QQC2.Slider {
        id: slider
        required property real current
        readonly property bool busy: pressed || held.running
        readonly property int percent: Math.round(busy ? value : current * 100)
        signal chosen(real speed)

        to: 300
        stepSize: 1
        Layout.preferredWidth: Kirigami.Units.gridUnit * 13
        // The list scrolls when the pointer is here. KDE's slider has an area of
        // its own that would take the wheel and change the speed. No tick marks.
        Component.onCompleted: {
            for (const item of [...children, ...(background ? background.children : [])]) {
                if (item.wheelDelta !== undefined)
                    item.enabled = false;
            }
            if (background && background.activeControl !== undefined)
                background.activeControl = "";
        }
        onMoved: {
            held.restart();
            if (!send.running)
                send.start();
        }
        function nudge(by) {
            value = Math.max(from, Math.min(to, Math.round(value) + by));
            moved();
        }
        Keys.onLeftPressed: nudge(-1)
        Keys.onRightPressed: nudge(1)

        Binding on value {
            value: Math.round(slider.current * 100)
            when: !slider.busy
            restoreMode: Binding.RestoreNone
        }
        Timer {
            id: send
            interval: 100
            onTriggered: slider.chosen(Math.round(slider.value) / 100)
        }
        // Until the service has answered.
        Timer {
            id: held
            interval: 500
        }
    }
    component Percent: QQC2.Label {
        horizontalAlignment: Text.AlignRight
        font.features: ({ "tnum": 1 })
        Layout.preferredWidth: Kirigami.Units.gridUnit * 2.5
    }

    header: ColumnLayout {
        spacing: Kirigami.Units.largeSpacing

        Kirigami.InlineMessage {
            Layout.fillWidth: true
            visible: !service.connected || service.info.touchpads === 0
            type: Kirigami.MessageType.Warning
            text: service.connected ? i18n("No touchpad found") : i18n("The background service is not running. Sign out and in again to start it.")
        }

        Kirigami.FormLayout {
            Layout.fillWidth: true
            enabled: service.connected

            RowLayout {
                Kirigami.FormData.label: i18n("Every app:")
                Speed {
                    id: master
                    from: 20
                    current: service.info.master
                    onChosen: speed => service.setMaster(speed)
                    Accessible.name: i18n("Scroll speed of every app")
                }
                Percent {
                    text: i18nc("speed", "%1%", master.percent)
                }
            }
            QQC2.CheckBox {
                text: i18n("Match apps automatically")
                onToggled: service.setMatching(checked)
                Binding on checked {
                    value: service.info.matching
                    restoreMode: Binding.RestoreNone
                }
            }
        }

        QQC2.Label {
            Layout.fillWidth: true
            text: service.info.matching ? i18n("The same finger movement scrolls some apps much further than others. 100% is an app's own speed, so Brave at 10% feels like Dolphin at 22%.")
                : i18n("100% is an app's own speed. 50% scrolls half as far, and 200% twice as far.")
            wrapMode: Text.WordWrap
            opacity: 0.75
        }
    }

    view: ListView {
        id: list
        clip: true
        enabled: service.connected
        // The count, not the list, so a change of speed does not rebuild the rows.
        model: service.info.list.length
        delegate: QQC2.ItemDelegate {
            id: row
            required property int index
            readonly property var app: service.info.list[index] ?? ({ id: "", name: "", icon: "", speed: 1, own: false, from: "", how: "", rule: false, last: false })

            width: ListView.view.width
            hoverEnabled: false
            down: false
            contentItem: RowLayout {
                spacing: Kirigami.Units.largeSpacing

                Kirigami.Icon {
                    source: row.app.icon
                    fallback: "application-x-executable"
                    Layout.preferredWidth: Kirigami.Units.iconSizes.medium
                    Layout.preferredHeight: Kirigami.Units.iconSizes.medium
                }
                ColumnLayout {
                    spacing: 0
                    Layout.fillWidth: true
                    Layout.minimumHeight: Kirigami.Units.gridUnit * 2
                    QQC2.Label {
                        text: row.app.name
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                    QQC2.Label {
                        visible: text.length > 0
                        text: service.note(row.app)
                        elide: Text.ElideRight
                        opacity: 0.75
                        font: Kirigami.Theme.smallFont
                        Layout.fillWidth: true
                    }
                }
                QQC2.ToolButton {
                    visible: service.info.matching && !row.app.rule && row.app.how !== "same"
                    icon.name: "measure"
                    display: QQC2.AbstractButton.IconOnly
                    text: i18n("Measure %1", row.app.name)
                    checked: row.app.id === service.info.measuring
                    onClicked: service.measure(row.app.id)
                    QQC2.ToolTip.text: service.measureHelp(row.app.name)
                    QQC2.ToolTip.visible: hovered
                    QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
                    QQC2.ToolTip.timeout: -1
                }
                QQC2.ToolButton {
                    visible: row.app.own
                    icon.name: "edit-undo"
                    display: QQC2.AbstractButton.IconOnly
                    text: i18n("Reset %1", row.app.name)
                    onClicked: service.resetApp(row.app.id)
                    QQC2.ToolTip.text: i18n("Reset")
                    QQC2.ToolTip.visible: hovered
                    QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
                }
                Speed {
                    id: speed
                    from: 2
                    current: row.app.speed
                    onChosen: speed => service.setApp(row.app.id, speed / service.info.master)
                    Accessible.name: i18n("Scroll speed of %1", row.app.name)
                }
                Percent {
                    text: i18nc("speed", "%1%", speed.percent)
                }
            }
        }
    }
}
