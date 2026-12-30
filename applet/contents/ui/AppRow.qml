// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.plasma.components as PC

Item {
    id: row
    property string name
    property string iconName
    property string note
    property real speed: 1
    property bool own: false  // has a speed of its own that can be removed
    property bool firstRow: false
    signal speedChosen(real speed)
    property bool measurable: false
    property bool measuring: false
    property string help
    signal reset()
    signal measure()

    implicitHeight: 88

    Rectangle {
        visible: !row.firstRow
        width: parent.width
        height: 1
        color: Qt.alpha(Kirigami.Theme.textColor, 0.08)
    }

    RowLayout {
        id: line
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.leftMargin: 14
        anchors.rightMargin: 14
        y: 6
        height: 44
        spacing: 12

        Kirigami.Icon {
            source: row.iconName
            fallback: "application-x-executable"
            Layout.preferredWidth: 24
            Layout.preferredHeight: 24
        }

        ColumnLayout {
            spacing: 0
            Layout.fillWidth: true

            PC.Label {
                text: row.name
                elide: Text.ElideRight
                Layout.fillWidth: true
            }
            PC.Label {
                visible: text.length > 0
                text: row.note
                elide: Text.ElideRight
                opacity: 0.65
                font: Kirigami.Theme.smallFont
                Layout.fillWidth: true
            }
        }

        PC.ToolButton {
            visible: row.measurable
            icon.name: "measure"
            display: PC.AbstractButton.IconOnly
            text: i18n("Measure %1", row.name)
            checked: row.measuring
            onClicked: row.measure()
            // Plasma's tooltip does not wrap, and this window is narrow.
            PC.ToolTip.text: row.help
            PC.ToolTip.visible: hovered
            PC.ToolTip.delay: 700
            PC.ToolTip.timeout: -1
        }
        PC.ToolButton {
            visible: row.own
            icon.name: "edit-undo"
            display: PC.AbstractButton.IconOnly
            text: i18n("Reset %1", row.name)
            onClicked: row.reset()
            PC.ToolTip.text: i18n("Reset")
            PC.ToolTip.visible: hovered
            PC.ToolTip.delay: 700
        }
        PC.Label {
            text: i18nc("speed", "%1%", slider.pressed || held.running ? slider.percent : Math.round(row.speed * 100))
            horizontalAlignment: Text.AlignRight
            font.features: ({ "tnum": 1 })
            Layout.preferredWidth: 46
        }
    }

    PC.Slider {
        id: slider
        readonly property int percent: Math.round(value)
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.leftMargin: 14
        anchors.rightMargin: 14
        anchors.top: line.bottom
        from: 2
        to: 300
        stepSize: 1
        // The list scrolls when the pointer is here. Plasma's slider has an area
        // of its own that would take the wheel and change the speed.
        Component.onCompleted: {
            for (const item of children) {
                if (item.wheelDelta !== undefined)
                    item.enabled = false;
            }
        }
        Accessible.name: i18n("Scroll speed of %1", row.name)
        onMoved: {
            held.restart();
            if (!send.running)
                send.start();
        }

        function nudge(by) {
            value = Math.max(from, Math.min(to, percent + by));
            moved();
        }
        Keys.onLeftPressed: nudge(-1)
        Keys.onRightPressed: nudge(1)

        Binding on value {
            value: Math.round(row.speed * 100)
            when: !slider.pressed && !held.running
            restoreMode: Binding.RestoreNone
        }
        Timer {
            id: send
            interval: 100
            onTriggered: row.speedChosen(slider.percent / 100)
        }
        // Until the service has answered.
        Timer {
            id: held
            interval: 500
        }
    }
}
