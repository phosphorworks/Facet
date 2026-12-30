// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import Phosphor.Design as PhosphorDesign
import Phosphor.Style as PhosphorStyle
import org.phosphor.control as PhosphorControl

/**
 * @brief Global settings search — header field + ranked results dropdown.
 *
 * Mounted in SettingsAppWindow's `headerExtras` slot. Binds the search field to
 * `searchController.query` and the dropdown to `searchController.results`;
 * selecting a result calls `host.navigateTo(address)`, which opens the page
 * and (for setting/section anchors) reveals the target. Results span both
 * simple and advanced mode: a mode-specific result carries a Simple/Advanced
 * chip, and activating one the live mode does not show flips
 * `registry.showAdvanced` before navigating.
 *
 * `searchOpen` exposes dropdown state so the host can suppress page-step
 * shortcuts while searching.
 */
Item {
    id: root

    /// The page registry of the window, which holds the simple or advanced
    /// mode (`showAdvanced`).
    required property PhosphorControl.PageRegistry registry
    /// The host tier (Facet::SettingsHost), which opens the address of a
    /// result.
    required property QtObject host
    readonly property bool searchOpen: resultsPopup.visible

    /// An action-kind result was selected. The host (Main.qml) dispatches
    /// the app-defined id — the search field never interprets it.
    signal actionTriggered(string actionId)

    implicitWidth: PhosphorDesign.Metrics.sidePanelWidth
    implicitHeight: field.implicitHeight

    function activate(index) {
        const list = searchController.results;
        if (index < 0 || index >= list.length)
            return;

        const entry = list[index];
        if (!entry)
            return;

        // Action entries carry a command id instead of a navigable address.
        if (entry.actionId) {
            const actionId = entry.actionId;
            root.dismiss();
            root.actionTriggered(actionId);
            return;
        }
        if (entry.address) {
            // A result the other mode owns (mode: 0 = both, 1 = simple-only,
            // 2 = advanced-only) switches the mode FIRST, so the page gate
            // cannot redirect the navigation away and an advanced-gated row
            // is actually rendered when the reveal fires. Main.qml persists
            // the flip via its showAdvancedChanged connection.
            if (entry.mode === 1 && root.registry.showAdvanced)
                root.registry.showAdvanced = false;
            else if (entry.mode === 2 && !root.registry.showAdvanced)
                root.registry.showAdvanced = true;
            root.host.navigateTo(entry.address);
            root.dismiss();
        }
    }

    function dismiss() {
        searchDebounce.stop();
        field.text = "";
        searchController.query = "";
        resultsPopup.close();
    }

    PhosphorDesign.SearchField {
        id: field

        anchors.fill: parent
        placeholderText: i18nc("@info:placeholder global settings search", "Search settings…")
        Accessible.name: i18n("Search settings")
        onTextChanged: {
            if (field.text.length === 0) {
                searchDebounce.stop();
                searchController.query = "";
                resultsPopup.close();
            } else {
                searchDebounce.restart();
            }
        }
        // Tab first completes the query to the top result's title
        // (accept-best-match), keeping focus in the field; a second Tab (already
        // at the top title) steps into the dropdown so the results stay
        // tab-cyclable instead of focus escaping to the settings window.
        Keys.onTabPressed: function (event) {
            const list = searchController.results;
            const top = list.length > 0 ? list[0].title : "";
            if (top.length > 0 && top !== field.text) {
                field.text = top;
                field.cursorPosition = field.text.length;
                event.accepted = true;
            } else if (resultsPopup.visible && resultsList.count > 0) {
                resultsList.currentIndex = 0;
                resultsList.forceActiveFocus();
                event.accepted = true;
            } else {
                event.accepted = false;
            }
        }
        // Shift+Tab from the field enters the dropdown from the bottom (keeps the
        // results tab-cyclable in reverse rather than leaving to the window).
        Keys.onBacktabPressed: function (event) {
            if (resultsPopup.visible && resultsList.count > 0) {
                resultsList.currentIndex = resultsList.count - 1;
                resultsList.forceActiveFocus();
                event.accepted = true;
            } else {
                event.accepted = false;
            }
        }
        Keys.onDownPressed: function (event) {
            if (resultsPopup.visible && resultsList.count > 0) {
                resultsList.currentIndex = 0;
                resultsList.forceActiveFocus();
                event.accepted = true;
            }
        }
        Keys.onEscapePressed: function (event) {
            const hadState = event.accepted || resultsPopup.visible || searchController.query.length > 0 || field.text.length > 0;
            if (hadState)
                root.dismiss();
            event.accepted = hadState;
        }
        onAccepted: {
            if (field.text.length > 0)
                root.activate(0);
        }
    }

    // Debounce live typing before re-querying the index (matches the per-page
    // filters' 150 ms cadence).
    Timer {
        id: searchDebounce

        interval: 150
        onTriggered: {
            searchController.query = field.text;
            if (field.text.length > 0)
                resultsPopup.open();
            else
                resultsPopup.close();
        }
    }

    PhosphorStyle.Popup {
        id: resultsPopup

        y: field.height + PhosphorDesign.Metrics.space4
        x: 0
        // Match the search field width so the dropdown aligns with the input.
        width: field.width
        padding: PhosphorDesign.Metrics.space6
        closePolicy: QQC2.Popup.CloseOnEscape | QQC2.Popup.CloseOnPressOutside

        contentItem: ColumnLayout {
            spacing: PhosphorDesign.Metrics.space4

            ListView {
                id: resultsList

                readonly property real _maxListHeight: {
                    const overlay = QQC2.Overlay.overlay;
                    const overlayAvail = overlay && overlay.height > 0 ? Math.max(PhosphorDesign.Metrics.listRowHeight, overlay.height - field.height - 4 * PhosphorDesign.Metrics.space16) : Math.round(9 * PhosphorDesign.Metrics.listRowHeight);
                    return Math.min(Math.round(9 * PhosphorDesign.Metrics.listRowHeight), overlayAvail);
                }

                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(contentHeight, _maxListHeight)
                clip: true
                model: searchController.results
                visible: count > 0
                keyNavigationEnabled: true

                QQC2.ScrollBar.vertical: PhosphorStyle.ScrollBar {
                    id: resultsScrollBar

                    policy: QQC2.ScrollBar.AsNeeded
                }

                Keys.onReturnPressed: root.activate(currentIndex)
                Keys.onEnterPressed: root.activate(currentIndex)
                Keys.onEscapePressed: function (event) {
                    root.dismiss();
                    event.accepted = true;
                }
                Keys.onUpPressed: function (event) {
                    if (currentIndex <= 0) {
                        field.forceActiveFocus();
                        event.accepted = true;
                    } else {
                        decrementCurrentIndex();
                        event.accepted = true;
                    }
                }
                // Tab/Shift+Tab cycle through results and wrap back to the field,
                // so focus stays within the search dropdown while it's open.
                Keys.onTabPressed: function (event) {
                    if (resultsList.currentIndex < resultsList.count - 1)
                        resultsList.incrementCurrentIndex();
                    else
                        field.forceActiveFocus();
                    event.accepted = true;
                }
                Keys.onBacktabPressed: function (event) {
                    if (resultsList.currentIndex > 0)
                        resultsList.decrementCurrentIndex();
                    else
                        field.forceActiveFocus();
                    event.accepted = true;
                }

                delegate: PhosphorStyle.ItemDelegate {
                    id: resultDelegate

                    required property int index
                    required property var modelData

                    // Mode badge text for a result only one mode shows;
                    // empty for a result reachable in both modes.
                    readonly property string modeLabel: modelData.mode === 1 ? i18nc("@info search result mode badge", "Simple") : modelData.mode === 2 ? i18nc("@info search result mode badge", "Advanced") : ""

                    // Reserve the scrollbar's gutter so the row content ends
                    // at the scrollbar's left edge instead of running beneath it.
                    width: ListView.view ? ListView.view.width - (resultsScrollBar.visible && resultsScrollBar.size < 1 ? resultsScrollBar.width : 0) : implicitWidth
                    highlighted: ListView.isCurrentItem
                    topPadding: PhosphorDesign.Metrics.space6
                    bottomPadding: PhosphorDesign.Metrics.space6
                    // Title, then breadcrumb, then the mode badge — each
                    // appended only when present, so screen readers hear the
                    // same context the row shows.
                    Accessible.name: {
                        var parts = [resultDelegate.modelData.title];
                        if (resultDelegate.modelData.subtitle.length > 0)
                            parts.push(resultDelegate.modelData.subtitle);
                        if (resultDelegate.modeLabel.length > 0)
                            parts.push(resultDelegate.modeLabel);
                        return parts.join(i18nc("@info:whatsthis joiner between search-result context parts", ", "));
                    }
                    onClicked: root.activate(resultDelegate.index)

                    contentItem: RowLayout {
                        spacing: PhosphorDesign.Metrics.space10

                        PhosphorDesign.ControlIcon {
                            name: resultDelegate.modelData.icon.length > 0 ? resultDelegate.modelData.icon : "tune"
                            Layout.alignment: Qt.AlignVCenter
                            sourceSize: Qt.size(PhosphorDesign.Metrics.iconSmall, PhosphorDesign.Metrics.iconSmall)
                            color: resultDelegate.highlighted ? PhosphorDesign.Theme.accent : PhosphorDesign.Theme.muted
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: PhosphorDesign.Metrics.space2

                            Text {
                                Layout.fillWidth: true
                                text: resultDelegate.modelData.title
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                color: PhosphorDesign.Theme.text
                                font.family: PhosphorDesign.Metrics.fontUi
                                font.pixelSize: PhosphorDesign.Metrics.textBody
                                font.weight: PhosphorDesign.Metrics.weightBody
                            }

                            Text {
                                Layout.fillWidth: true
                                visible: text.length > 0
                                text: resultDelegate.modelData.subtitle
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                color: PhosphorDesign.Theme.muted
                                font.family: PhosphorDesign.Metrics.fontUi
                                font.pixelSize: PhosphorDesign.Metrics.textLabel
                                font.weight: PhosphorDesign.Metrics.weightBody
                            }
                        }

                        // Mode badge: which mode owns this result. Activating
                        // it from the other mode switches automatically (see
                        // activate()), so the chip is information, not a
                        // warning.
                        PhosphorDesign.Chip {
                            visible: resultDelegate.modeLabel.length > 0
                            Layout.alignment: Qt.AlignVCenter
                            text: resultDelegate.modeLabel
                            tone: resultDelegate.highlighted ? "accent" : "neutral"
                        }
                    }
                }
            }

            // "Did you mean …" — clicking it re-runs the search with the
            // suggested term. Shown only on a zero-result query.
            PhosphorStyle.ItemDelegate {
                Layout.fillWidth: true
                visible: resultsList.count === 0 && searchController.suggestion.length > 0
                text: i18nc("@action search did-you-mean suggestion", "Did you mean “%1”?", searchController.suggestion)
                icon.name: "search"
                onClicked: {
                    field.text = searchController.suggestion;
                    searchDebounce.restart();
                }
            }

            // No results + no suggestion.
            PhosphorDesign.EmptyState {
                Layout.fillWidth: true
                visible: searchController.query.length > 0 && resultsList.count === 0 && searchController.suggestion.length === 0
                iconName: "search"
                text: i18nc("@info search empty state", "No matches for “%1”", searchController.query)
            }
        }
    }
}
