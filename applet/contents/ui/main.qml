// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.plasma.components as PC
import org.kde.plasma.plasmoid

PlasmoidItem {
    id: root

    Plasmoid.icon: "input-touchpad"
    toolTipSubText: i18n("Same touchpad scroll speed in every app")

    Service {
        id: service
    }

    fullRepresentation: Item {
        id: full
        Layout.preferredWidth: 420
        Layout.preferredHeight: 600
        Layout.minimumWidth: 340
        Layout.minimumHeight: 320

        Binding {
            target: service
            property: "open"
            value: full.visible && full.Window.visibility !== Window.Hidden
        }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 16
            spacing: 12

            Kirigami.Heading {
                text: i18n("Scroll speed")
                level: 2
            }

            PC.Label {
                visible: !service.connected || service.info.touchpads === 0
                text: service.connected ? i18n("No touchpad found") : i18n("The background service is not running. Sign out and in again to start it.")
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }

            Card {
                Layout.fillWidth: true
                enabled: service.connected

                Item {
                    width: parent.width
                    height: 84

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 14
                        anchors.rightMargin: 14
                        anchors.topMargin: 10
                        anchors.bottomMargin: 10
                        spacing: 4

                        RowLayout {
                            PC.Label {
                                text: i18n("Every app")
                                Layout.fillWidth: true
                            }
                            PC.Label {
                                text: i18nc("speed", "%1%", Math.round(slider.value * 100))
                                font.features: ({ "tnum": 1 })
                            }
                        }
                        PC.Slider {
                            id: slider
                            Layout.fillWidth: true
                            from: 0.2
                            to: 3
                            stepSize: 0.01
                            Accessible.name: i18n("Scroll speed of every app")
                            onMoved: send.restart()
                            Binding on value {
                                when: !slider.pressed && !send.running
                                value: service.info.master
                                restoreMode: Binding.RestoreNone
                            }
                            Timer {
                                id: send
                                interval: 120
                                onTriggered: service.setMaster(Math.round(slider.value * 100) / 100)
                            }
                        }
                    }
                }
            }

            Card {
                Layout.fillWidth: true
                enabled: service.connected

                RowLayout {
                    x: 14
                    width: parent.width - 28
                    height: 64
                    spacing: 12

                    ColumnLayout {
                        spacing: 0
                        Layout.fillWidth: true
                        PC.Label {
                            text: i18n("Match apps automatically")
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                        PC.Label {
                            text: service.info.matching ? i18n("Fast apps such as browsers are slowed to match the rest") : i18n("Every app scrolls at its own default speed")
                            elide: Text.ElideRight
                            opacity: 0.65
                            font: Kirigami.Theme.smallFont
                            Layout.fillWidth: true
                        }
                    }
                    PC.Switch {
                        Accessible.name: i18n("Match apps automatically")
                        onToggled: service.setMatching(checked)
                        Binding on checked {
                            value: service.info.matching
                            restoreMode: Binding.RestoreNone
                        }
                    }
                }
            }

            PC.Label {
                text: i18n("Apps")
                font.weight: Font.DemiBold
                Layout.topMargin: 4
            }
            PC.Label {
                text: service.info.matching ? i18n("The same finger movement scrolls some apps much further than others. 100% is an app's own speed, so Brave at 10% feels like Dolphin at 22%.")
                    : i18n("100% is an app's own speed. 50% scrolls half as far, and 200% twice as far.")
                wrapMode: Text.WordWrap
                opacity: 0.65
                font: Kirigami.Theme.smallFont
                Layout.fillWidth: true
                Layout.topMargin: -8
            }

            PC.ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: availableWidth
                enabled: service.connected

                Card {
                    width: parent.width
                    visible: service.info.list.length > 0

                    Repeater {
                        // The count, not the list, so a change of speed does not rebuild the rows.
                        model: service.info.list.length
                        AppRow {
                            required property int index
                            readonly property var app: service.info.list[index] ?? ({ id: "", name: "", icon: "", speed: 1, own: false, from: "", how: "", rule: false, last: false })
                            width: parent.width
                            firstRow: index === 0
                            name: app.name
                            iconName: app.icon
                            speed: app.speed
                            own: app.own
                            note: service.note(app)
                            help: service.measureHelp(app.name)
                            measurable: service.info.matching && !app.rule && app.how !== "same"
                            measuring: app.id === service.info.measuring
                            onMeasure: service.measure(app.id)
                            onSpeedChosen: speed => service.setApp(app.id, speed / service.info.master)
                            onReset: service.resetApp(app.id)
                        }
                    }
                }
            }
        }
    }
}
