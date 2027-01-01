// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts

Item {
    id: root

    required property QtObject controller
    required property QtObject settingsApp

    objectName: "monocle-general-page"
    implicitHeight: contentColumn.implicitHeight

    ColumnLayout {
        id: contentColumn

        anchors.fill: parent
        spacing: 8

        QQC2.Label {
            objectName: "monocle-general-page-label"
            text: root.controller ? String(root.controller.modeLabel) : ""
        }
    }
}
