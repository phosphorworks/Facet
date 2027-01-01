// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import QtQuick.Templates as T
import Phosphor.Design as PhosphorDesign
import Phosphor.Style as PhosphorStyle

/**
 * Modal dialog listing keyboard shortcuts.
 *
 * Hosted as a modal QQC2.Popup on Overlay.overlay (matching ConfirmDialogs and
 * WhatsNewDialog) so Qt Quick handles modal focus trapping, focus restoration,
 * and overlay stacking. Built on Phosphor.Design.DialogCard, Keycap, and Fade.
 */
T.Popup {
    id: root

    /// The ModuleHost supplying module-contributed keyboard shortcut reference
    /// entries (`shortcutReferences`).
    required property QtObject modules

    readonly property real _hostWidth: QQC2.Overlay.overlay ? QQC2.Overlay.overlay.width : (parent ? parent.width : 540)
    readonly property real _hostHeight: QQC2.Overlay.overlay ? QQC2.Overlay.overlay.height : (parent ? parent.height : 520)
    readonly property real _maxHeight: Math.max(0, root._hostHeight - 2 * PhosphorDesign.Metrics.pageMargin)
    readonly property real _cardChromeHeight: 2 * PhosphorDesign.Metrics.space20 + PhosphorDesign.Metrics.lineHeading + PhosphorDesign.Metrics.lineBody + 3 * PhosphorDesign.Metrics.gapLoose + Math.max(PhosphorDesign.Metrics.controlHeight, PhosphorDesign.Metrics.targetMin) + 2 * PhosphorDesign.Metrics.space8 + 2 * PhosphorDesign.Metrics.lineWidth
    readonly property real _availableListHeight: Math.max(0, root._maxHeight - root._cardChromeHeight)

    /// Hoisted shortcuts model combining module-contributed entries with the
    /// built-in window navigation shortcuts. Rebuilds only when
    /// `modules.shortcutReferences` or language bindings change.
    readonly property var shortcutsModel: {
        const unassigned = i18nc("@info:shortcut no key is assigned", "Unassigned");
        const moduleEntries = (root.modules && root.modules.shortcutReferences) ? root.modules.shortcutReferences : [];
        const entries = [];
        for (let i = 0; i < moduleEntries.length; ++i) {
            const entry = moduleEntries[i];
            if (!entry || !entry.action)
                continue;
            const assigned = entry.key && String(entry.key).length > 0;
            entries.push({
                "keys": assigned ? root._splitKeys(String(entry.key)) : [unassigned],
                "unassigned": !assigned,
                "action": String(entry.action)
            });
        }
        entries.push({
            "keys": ["Ctrl", "PgUp"],
            "unassigned": false,
            "action": i18n("Previous page")
        }, {
            "keys": ["Ctrl", "PgDown"],
            "unassigned": false,
            "action": i18n("Next page")
        }, {
            "keys": ["Alt", "Left"],
            "unassigned": false,
            "action": i18n("Back")
        }, {
            "keys": ["Alt", "Right"],
            "unassigned": false,
            "action": i18n("Forward")
        }, {
            "keys": ["?"],
            "unassigned": false,
            "action": i18n("Toggle this overlay")
        });
        return entries;
    }

    function _splitKeys(chord: string): var {
        if (!chord || chord.length <= 1)
            return chord ? [chord] : [];
        const parts = [];
        let current = "";
        for (let i = 0; i < chord.length; ++i) {
            if (chord[i] === "+" && current.length > 0) {
                parts.push(current);
                current = "";
            } else {
                current += chord[i];
            }
        }
        if (current.length > 0)
            parts.push(current);
        return parts;
    }

    function _scrollBy(delta: real): void {
        const maxY = Math.max(0, listFlickable.contentHeight - listFlickable.height);
        listFlickable.contentY = Math.max(0, Math.min(maxY, listFlickable.contentY + delta));
    }

    parent: QQC2.Overlay.overlay
    anchors.centerIn: QQC2.Overlay.overlay
    width: Math.max(0, Math.min(540, root._hostWidth - 2 * PhosphorDesign.Metrics.pageMargin))
    height: Math.min(card.implicitHeight, root._maxHeight)
    clip: true
    modal: true
    dim: true
    focus: true
    padding: 0
    margins: 0
    closePolicy: QQC2.Popup.CloseOnEscape | QQC2.Popup.CloseOnPressOutside

    enter: Transition {
        PhosphorDesign.Fade {
            property: "opacity"
            from: 0
            to: 1
        }
    }

    exit: Transition {
        PhosphorDesign.Fade {
            property: "opacity"
            from: 1
            to: 0
        }
    }

    onAboutToShow: {
        listFlickable.contentY = 0;
        if (root.modules)
            root.modules.refreshShortcutReferences();
    }
    onOpened: card.forceActiveFocus()

    background: Item {}

    QQC2.Overlay.modal: Rectangle {
        color: PhosphorDesign.Theme.shade
    }

    contentItem: FocusScope {
        id: focusScope

        objectName: "shortcutOverlay"
        implicitWidth: card.implicitWidth
        implicitHeight: card.implicitHeight
        focus: true
        Accessible.role: Accessible.Dialog
        Accessible.name: i18n("Keyboard Shortcuts")
        Keys.onEscapePressed: event => {
            event.accepted = true;
            root.close();
        }
        Keys.onUpPressed: event => {
            root._scrollBy(-PhosphorDesign.Metrics.listRowHeight);
            event.accepted = true;
        }
        Keys.onDownPressed: event => {
            root._scrollBy(PhosphorDesign.Metrics.listRowHeight);
            event.accepted = true;
        }
        Keys.onPressed: event => {
            if (event.key === Qt.Key_PageUp) {
                root._scrollBy(-Math.max(PhosphorDesign.Metrics.listRowHeight, listFlickable.height - PhosphorDesign.Metrics.listRowHeight));
                event.accepted = true;
            } else if (event.key === Qt.Key_PageDown) {
                root._scrollBy(Math.max(PhosphorDesign.Metrics.listRowHeight, listFlickable.height - PhosphorDesign.Metrics.listRowHeight));
                event.accepted = true;
            } else if (event.key === Qt.Key_Home) {
                listFlickable.contentY = 0;
                event.accepted = true;
            } else if (event.key === Qt.Key_End) {
                listFlickable.contentY = Math.max(0, listFlickable.contentHeight - listFlickable.height);
                event.accepted = true;
            }
        }

        // Absorb pointer presses on the card so clicks on labels or margins never
        // fall through or dismiss the popup.
        MouseArea {
            anchors.fill: card
            acceptedButtons: Qt.AllButtons
        }

        PhosphorDesign.DialogCard {
            id: card

            width: focusScope.width
            height: Math.min(card.implicitHeight, root.availableHeight)
            clip: true
            title: i18n("Keyboard Shortcuts")
            text: i18n("Press ? or Escape to close")
            acceptText: i18n("Close")
            rejectText: ""
            defaultAnswer: "accept"
            onAccepted: root.close()
            onRejected: root.close()

            ColumnLayout {
                width: parent.width
                spacing: PhosphorDesign.Metrics.space8

                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: PhosphorDesign.Metrics.lineWidth
                    color: PhosphorDesign.Theme.line
                }

                Flickable {
                    id: listFlickable

                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.min(shortcutsColumn.implicitHeight, root._availableListHeight)
                    contentWidth: width
                    contentHeight: shortcutsColumn.implicitHeight
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds

                    QQC2.ScrollBar.vertical: PhosphorStyle.ScrollBar {
                        id: shortcutsScrollBar

                        policy: QQC2.ScrollBar.AsNeeded
                    }

                    ColumnLayout {
                        id: shortcutsColumn

                        width: listFlickable.width - (shortcutsScrollBar.visible && shortcutsScrollBar.size < 1 ? shortcutsScrollBar.width + PhosphorDesign.Metrics.space4 : 0)
                        spacing: PhosphorDesign.Metrics.space8

                        Repeater {
                            // Module-provided global shortcuts come from
                            // `modules.shortcutReferences` so the overlay stays truthful
                            // after the user remaps them. Window-local shortcuts (Back,
                            // Forward, Ctrl+PgUp/Down, and "?") stay inline here.
                            model: root.shortcutsModel

                            delegate: RowLayout {
                                id: shortcutRow

                                required property var modelData

                                Layout.fillWidth: true
                                spacing: PhosphorDesign.Metrics.gap

                                Text {
                                    text: shortcutRow.modelData.action
                                    textFormat: Text.PlainText
                                    Layout.fillWidth: true
                                    elide: Text.ElideRight
                                    color: PhosphorDesign.Theme.text
                                    font.family: PhosphorDesign.Metrics.fontUi
                                    font.pixelSize: PhosphorDesign.Metrics.textBody
                                    font.weight: PhosphorDesign.Metrics.weightBody
                                }

                                Row {
                                    Layout.alignment: Qt.AlignVCenter
                                    spacing: PhosphorDesign.Metrics.space4

                                    Repeater {
                                        model: shortcutRow.modelData.keys

                                        delegate: PhosphorDesign.Keycap {
                                            required property string modelData

                                            text: modelData
                                            dim: shortcutRow.modelData.unassigned
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: PhosphorDesign.Metrics.lineWidth
                    color: PhosphorDesign.Theme.line
                }
            }
        }
    }
}
