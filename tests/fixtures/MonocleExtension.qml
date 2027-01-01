// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls as QQC2

Item {
    id: root

    required property QtObject domain
    property QtObject settingsApp: null

    objectName: "monocle-general-summary-extension"
    implicitHeight: summaryLabel.implicitHeight

    QQC2.Label {
        id: summaryLabel

        objectName: "monocle-general-summary-label"
        width: root.width
        text: root.domain ? String(root.domain.summaryText) : ""
    }
}
