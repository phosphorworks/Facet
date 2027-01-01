// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Templates as T
import Phosphor.Design as PhosphorDesign
import Phosphor.Style as PhosphorStyle

// The credits, opened from the About page: who makes the suite, what it builds on, and one line
// with the license and the links for each app that has a module.
T.Popup {
    id: root

    // The apps of AboutPageController: { id, name, license, sourceUrl, documentationUrl }.
    property var apps: []
    // A test sets this to false and reads linkActivated.
    property bool openLinksExternally: true

    signal linkActivated(string url)

    readonly property real _hostWidth: QQC2.Overlay.overlay ? QQC2.Overlay.overlay.width : (parent ? parent.width : 600)
    readonly property real _hostHeight: QQC2.Overlay.overlay ? QQC2.Overlay.overlay.height : (parent ? parent.height : 640)
    readonly property real _maxHeight: Math.max(0, root._hostHeight - 2 * PhosphorDesign.Metrics.space16)
    // The title and the button of the card, with the space around them.
    readonly property real _cardChromeHeight: 2 * PhosphorDesign.Metrics.space20 + PhosphorDesign.Metrics.lineHeading + 2 * PhosphorDesign.Metrics.gapLoose + PhosphorDesign.Metrics.controlHeight

    function _open(url: string): void {
        root.linkActivated(url);
        if (root.openLinksExternally)
            Qt.openUrlExternally(url);
    }

    component Paragraph: Text {
        width: parent.width
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        Accessible.role: Accessible.StaticText
        Accessible.name: text
        color: PhosphorDesign.Theme.muted
        font.family: PhosphorDesign.Metrics.fontUi
        font.pixelSize: PhosphorDesign.Metrics.textBody
        font.weight: PhosphorDesign.Metrics.weightBody
        lineHeight: PhosphorDesign.Metrics.lineBody
        lineHeightMode: Text.FixedHeight
    }

    anchors.centerIn: QQC2.Overlay.overlay
    width: Math.max(0, Math.min(600, root._hostWidth - 2 * PhosphorDesign.Metrics.space16))
    height: Math.min(card.implicitHeight, root._maxHeight)
    modal: true
    dim: true
    focus: true
    padding: 0
    margins: 0
    closePolicy: QQC2.Popup.CloseOnEscape | QQC2.Popup.CloseOnPressOutside

    onAboutToShow: flick.contentY = 0
    onOpened: card.forceActiveFocus(Qt.PopupFocusReason)

    background: Item {}
    QQC2.Overlay.modal: Rectangle {
        color: PhosphorDesign.Theme.shade
    }

    contentItem: PhosphorDesign.DialogCard {
        id: card

        objectName: "creditsCard"
        title: i18n("Credits")
        acceptText: i18n("Close")
        rejectText: ""
        onAccepted: root.close()
        onRejected: root.close()
        // The links and the button of the card send these keys here too.
        Keys.onUpPressed: flick._scrollBy(-PhosphorDesign.Metrics.controlHeight)
        Keys.onDownPressed: flick._scrollBy(PhosphorDesign.Metrics.controlHeight)

        Flickable {
            id: flick

            width: parent.width
            height: Math.max(0, Math.min(column.implicitHeight, root._maxHeight - root._cardChromeHeight))
            contentHeight: column.implicitHeight
            QQC2.ScrollBar.vertical: PhosphorStyle.ScrollBar {}
            boundsBehavior: Flickable.StopAtBounds
            clip: contentHeight > height

            function _scrollBy(distance: real): void {
                contentY = Math.max(0, Math.min(contentHeight - height, contentY + distance));
            }

            // A link that takes the keyboard outside the part that shows comes into it, with its ring.
            function _show(item: Item): void {
                const ring = PhosphorDesign.Metrics.focusOffset;
                const top = item.mapToItem(column, 0, 0).y - ring;
                const bottom = top + item.height + 2 * ring;
                if (top < contentY)
                    contentY = Math.max(0, top);
                else if (bottom > contentY + height)
                    contentY = Math.min(contentHeight, bottom) - height;
            }

            Column {
                id: column

                width: parent.width
                spacing: PhosphorDesign.Metrics.gapLoose

                Column {
                    width: parent.width
                    spacing: PhosphorDesign.Metrics.space8

                    Paragraph {
                        objectName: "creditsTeam"
                        text: i18n("Created by the Phosphor Works Team")
                        color: PhosphorDesign.Theme.text
                        font.weight: PhosphorDesign.Metrics.weightStrong
                    }

                    Paragraph {
                        objectName: "creditsInspiration"
                        text: i18n("Snapping is inspired by FancyZones and scrolling by the niri compositor.")
                    }

                    Paragraph {
                        objectName: "creditsStack"
                        text: i18n("Built with Qt, KDE Frameworks, Vulkan and Wayland.")
                    }
                }

                PhosphorDesign.SettingGroup {
                    width: parent.width
                    visible: appRows.count > 0

                    Repeater {
                        id: appRows

                        model: root.apps

                        PhosphorDesign.SettingRow {
                            id: appRow

                            required property var modelData

                            objectName: "creditsApp:" + appRow.modelData.id
                            text: appRow.modelData.name

                            TextMetrics {
                                id: nameMetrics

                                text: appRow.text
                                font.family: PhosphorDesign.Metrics.fontUi
                                font.pixelSize: PhosphorDesign.Metrics.textBody
                                font.weight: PhosphorDesign.Metrics.weightBody
                            }

                            // One line, as long as the name has its room. In a narrow window the license goes above the links.
                            Grid {
                                readonly property real _lineWidth: Math.ceil(nameMetrics.advanceWidth) + PhosphorDesign.Metrics.space16 + licenseText.implicitWidth + columnSpacing + links.implicitWidth

                                // An empty second column still has its space.
                                columns: licenseText.text === "" || links.implicitWidth === 0 || _lineWidth > appRow.width ? 1 : 2
                                columnSpacing: PhosphorDesign.Metrics.space8
                                rowSpacing: PhosphorDesign.Metrics.space8
                                horizontalItemAlignment: Grid.AlignRight
                                verticalItemAlignment: Grid.AlignVCenter

                                Text {
                                    id: licenseText

                                    objectName: "creditsLicense:" + appRow.modelData.id
                                    visible: text !== ""
                                    text: appRow.modelData.license
                                    textFormat: Text.PlainText
                                    Accessible.role: Accessible.StaticText
                                    Accessible.name: text
                                    color: PhosphorDesign.Theme.muted
                                    font.family: PhosphorDesign.Metrics.fontMono
                                    font.pixelSize: PhosphorDesign.Metrics.textLabel
                                    font.weight: PhosphorDesign.Metrics.weightBody
                                }

                                Row {
                                    id: links

                                    spacing: PhosphorDesign.Metrics.space8

                                    LinkButton {
                                        objectName: "creditsDocumentation:" + appRow.modelData.id
                                        text: i18n("Documentation")
                                        url: appRow.modelData.documentationUrl
                                        Accessible.name: i18n("Documentation of %1", appRow.modelData.name)
                                    }

                                    LinkButton {
                                        objectName: "creditsSource:" + appRow.modelData.id
                                        text: i18n("Source code")
                                        url: appRow.modelData.sourceUrl
                                        Accessible.name: i18n("Source code of %1", appRow.modelData.name)
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    component LinkButton: PhosphorDesign.PushButton {
        required property string url

        visible: url !== ""
        onClicked: root._open(url)
        onActiveFocusChanged: {
            if (activeFocus)
                flick._show(this);
        }
    }
}
