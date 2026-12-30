// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Templates as T
import Phosphor.Design as PhosphorDesign
import org.phosphor.control as PhosphorControl

// The confirmation prompts of the window: the page Reset and Discard. Each one
// is a two-choice "are you sure" over a destructive action, declared at the
// window root so the page-nav shortcut guard can see whether any is open.
//
// Hosted as a non-visual holder. Each QQC2.Popup parents to Overlay.overlay
// over a Theme.shade scrim and hosts a Phosphor.Design.DialogCard.
Item {
    id: root

    /// The ApplicationController of the window: the current page, and its
    /// Reset and Discard (resetCurrentPage, discardCurrentPage).
    required property PhosphorControl.ApplicationController controller

    property alias resetPage: resetPageConfirmDialog
    property alias discardPage: discardPageConfirmDialog

    readonly property bool anyOpen: resetPageConfirmDialog.visible || discardPageConfirmDialog.visible

    // True when the current page stands in for its whole feature area, as a
    // condensed simple page does. Its Reset and Discard then also reach the
    // pages of the area that are hidden now. Set when a prompt opens.
    property bool _coversArea: false

    function _pageCoversArea(): bool {
        const page = root.controller.registry.controller(root.controller.currentPageId);
        return page !== null && typeof page.coversItsGroup === "function" && page.coversItsGroup();
    }

    component ConfirmPopup: T.Popup {
        id: popup

        property string title
        property string subtitle
        property string acceptText

        signal confirmed

        modal: true
        dim: true
        focus: true
        padding: 0
        closePolicy: QQC2.Popup.CloseOnEscape
        parent: QQC2.Overlay.overlay
        anchors.centerIn: QQC2.Overlay.overlay
        width: {
            const host = QQC2.Overlay.overlay ?? parent;
            return Math.min(card.implicitWidth, host && host.width > 0 ? Math.max(280, host.width - 2 * PhosphorDesign.Metrics.pageMargin) : card.implicitWidth);
        }
        height: card.implicitHeight

        onOpened: card.forceActiveFocus()

        background: Item {}

        QQC2.Overlay.modal: Rectangle {
            color: PhosphorDesign.Theme.shade
        }

        contentItem: PhosphorDesign.DialogCard {
            id: card

            width: popup.width
            title: popup.title
            text: popup.subtitle
            acceptText: popup.acceptText
            rejectText: i18n("Cancel")
            defaultAnswer: "reject"
            onAccepted: {
                popup.close();
                popup.confirmed();
            }
            onRejected: popup.close()
        }
    }

    // A prompt names the page that was current when it opened. A deep link
    // of a second launch can change the page while a prompt is open, so the
    // prompt closes instead of acting on another page.
    Connections {
        function onCurrentPageIdChanged() {
            resetPageConfirmDialog.close();
            discardPageConfirmDialog.close();
        }

        target: root.controller
    }

    ConfirmPopup {
        id: resetPageConfirmDialog

        onAboutToShow: root._coversArea = root._pageCoversArea()

        title: i18n("Reset Page to Defaults")
        subtitle: root._coversArea ? i18n("Reset the settings of this feature area to their default values, including the settings on pages that are hidden now? You can still review the result and Save or Discard afterwards.") : i18n("Reset the settings on this page to their default values? You can still review the result and Save or Discard afterwards.")
        acceptText: i18n("Reset Page")
        onConfirmed: {
            // Every domain of the current page, staged for Save or Discard.
            root.controller.resetCurrentPage();
        }
    }

    // Per-page Discard: reverts the unsaved edits of the current page to the
    // saved values, and keeps the changes of the other pages.
    ConfirmPopup {
        id: discardPageConfirmDialog

        onAboutToShow: root._coversArea = root._pageCoversArea()

        title: i18n("Discard Page Changes")
        subtitle: root._coversArea ? i18n("Discarding here also drops the unsaved changes on the other pages in this feature area, including any that are hidden right now. Changes elsewhere are kept.") : i18n("Discard the unsaved changes on this page? Changes on other pages are kept.")
        acceptText: i18n("Discard")
        onConfirmed: {
            // The page and the sections that modules add to it.
            root.controller.discardCurrentPage();
        }
    }
}
