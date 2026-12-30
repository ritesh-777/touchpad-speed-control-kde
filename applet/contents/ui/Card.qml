// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import org.kde.kirigami as Kirigami

// A rounded panel in the colours of the current theme.
Rectangle {
    default property alias content: body.data
    implicitHeight: body.implicitHeight
    radius: 8
    color: Qt.alpha(Kirigami.Theme.textColor, 0.05)
    border.width: 1
    border.color: Qt.alpha(Kirigami.Theme.textColor, 0.08)

    Column {
        id: body
        width: parent.width
    }
}
