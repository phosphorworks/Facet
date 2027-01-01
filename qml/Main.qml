// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import Phosphor.Design as PhosphorDesign
import Phosphor.Settings as PhosphorSettings
import Phosphor.Style as PhosphorStyle

// The window of the settings app. The chrome (sidebar, breadcrumbs, module
// header controls, the apply and discard footer, the notices of the modules)
// comes from PhosphorSettings.SettingsAppWindow, over the ApplicationController
// that the modules register their pages into. This file holds only the
// app-neutral shell around it: the global search, the shortcut overlay, What is
// new, the credits, the simple or advanced mode, the window geometry, the page-step
// shortcuts and the page Reset and Discard.
PhosphorSettings.SettingsAppWindow {
    id: window

    /// The host tier (Facet::SettingsHost): opens a search result and exposes
    /// ModuleHost (`host.modules`).
    required property QtObject host
    /// Aggregated release notes across installed modules (WhatsNew).
    required property QtObject whatsNew

    /// True while the global search dropdown is open: it suppresses the
    /// page-step shortcuts, so that the arrow keys and Enter drive the
    /// results list.
    property bool _searchOpen: false
    // Counts the dirtyPagesChanged of the controller, so that a binding over
    // controller.isPageOwnDirty() runs again (the page actions menu).
    property int _dirtyPagesRevision: 0
    // Counts pageRegistered signals on the registry so flat title overrides
    // stay in sync if a module page registers after startup.
    property int _pagesRevision: 0
    // Whether the current page has something to reset. canResetPage()
    // notifies nothing: the revision re-runs the binding.
    readonly property bool _canResetCurrentPage: {
        void window._dirtyPagesRevision;
        return window.controller.canResetPage(window.controller.currentPageId);
    }
    // The guard of the page-step shortcuts and the history inputs.
    readonly property bool _navShortcutsEnabled: window.active && !whatsNewDialog.visible && !creditsDialog.visible && !confirmDialogs.anyOpen && !window.closeDialog.visible && !shortcutOverlay.visible && !window._searchOpen && !pageActionsMenu.visible
    // Per-page unseen release badge counts for SettingsSidebar.badgeCounts.
    readonly property var _unseenBadgeCounts: {
        const counts = {};
        if (!window.whatsNew || !window.whatsNew.hasUnseen)
            return counts;
        const summaries = (window.host && window.host.modules && window.host.modules.moduleSummaries) ? window.host.modules.moduleSummaries : [];
        for (let i = 0; i < summaries.length; ++i) {
            const id = summaries[i] && summaries[i].id ? String(summaries[i].id) : "";
            if (id.length > 0 && window.whatsNew.isModuleUnseen(id))
                counts[id + ":about"] = 1;
        }
        if (window.whatsNew.unseenAppCount > 0)
            counts["about"] = window.whatsNew.unseenAppCount;
        return counts;
    }
    // Per-page display titles for Simple mode (flattened sidebar and
    // breadcrumbs). Flattening dissolves collapsible module headers, so the
    // `<id>:about` page of a module that still has one is a bare "About" row
    // under Apps. Qualify each one with its module's display name.
    readonly property var _flatTitleOverrides: {
        void window._pagesRevision;
        const overrides = {
            "placement:window-appearance": flatTitleLabelsObject.windowAppearance
        };
        const summaries = (window.host && window.host.modules && window.host.modules.moduleSummaries) ? window.host.modules.moduleSummaries : [];
        for (let i = 0; i < summaries.length; ++i) {
            const summary = summaries[i];
            const id = summary && summary.id ? String(summary.id) : "";
            const name = summary && summary.name ? String(summary.name).trim() : "";
            if (id.length > 0 && name.length > 0)
                overrides[id + ":about"] = window._aboutFlatTitle(name);
        }
        const registry = window.controller ? window.controller.registry : null;
        const pages = registry ? registry.allPagesData() : [];
        const aboutSuffix = ":about";
        for (let i = 0; i < pages.length; ++i) {
            const page = pages[i];
            const pageId = page && page.id ? String(page.id) : "";
            if (!pageId.endsWith(aboutSuffix) || pageId.length <= aboutSuffix.length || Object.prototype.hasOwnProperty.call(overrides, pageId))
                continue;
            const moduleId = pageId.slice(0, pageId.length - aboutSuffix.length);
            let moduleName = "";
            if (!moduleId.startsWith("@category/")) {
                const moduleEntry = registry.pageData(moduleId);
                if (moduleEntry && moduleEntry.title)
                    moduleName = String(moduleEntry.title).trim();
            }
            if (moduleName.length === 0 && page.parentId) {
                const parentId = String(page.parentId);
                if (!parentId.startsWith("@category/")) {
                    const parentEntry = registry.pageData(parentId);
                    if (parentEntry && parentEntry.title)
                        moduleName = String(parentEntry.title).trim();
                }
            }
            if (moduleName.length > 0)
                overrides[pageId] = window._aboutFlatTitle(moduleName);
        }
        return overrides;
    }

    function _aboutFlatTitle(moduleName: string): string {
        return i18n("About %1", moduleName);
    }

    function _bumpPagesRevision(): void {
        ++window._pagesRevision;
    }

    // Called by the About page.
    function showWhatsNew(): void {
        whatsNewDialog.open();
    }

    // Called by the About page, with the apps that have a module.
    function showCredits(apps: var): void {
        creditsDialog.apps = apps;
        creditsDialog.open();
    }

    // Called by module pages to show a passive toast notification.
    function showToast(msg: string): void {
        window.showPassiveNotification(msg);
    }

    // Drill into the deepest non-collapsible ancestor of the current page so
    // the sidebar opens at the right level. Inline-collapsible ancestors stay
    // where they are: the sidebar expands them. Runs at start, when the page
    // changes from outside the sidebar (a deep link, a search result), and
    // after a mode change.
    function _drillIntoActivePage() {
        // The flat rail of the simple mode has no drill scopes.
        if (window.sidebar.flattenTree)
            return;
        // A plain array, so the active page can be appended below.
        const chain = Array.from(window.controller.parentChainFor(window.controller.currentPageId));
        // A drill parent with a page of its own is a scope as well as a page:
        // its row opens the page and drills in. Restore that scope, rather
        // than the one around it.
        const active = window.controller.registry.pageData(window.controller.currentPageId);
        if (active && active.id && active.isCollapsible !== true && active.hasQmlSource && window.controller.registry.childPagesData(active.id).length > 0)
            chain.push(active.id);
        for (let i = chain.length - 1; i >= 0; --i) {
            const entry = window.controller.registry.pageData(chain[i]);
            if (entry && entry.id && entry.isCollapsible !== true) {
                if (window.sidebar.currentParentId !== chain[i])
                    window.sidebar.drillInto(chain[i]);
                if (window.sidebar.currentParentId === chain[i])
                    return;
            }
        }
        // No non-collapsible ancestor: the page is at the top level.
        while (window.sidebar.currentParentId !== "") {
            const before = window.sidebar.currentParentId;
            window.sidebar.drillOut();
            if (window.sidebar.currentParentId === before)
                break;
        }
    }

    visible: true
    title: i18n("Facet")
    // The close prompt offers Apply, Discard and Cancel.
    closePromptShowsApply: true
    // The message of the modules names what Save applies, such as a staged
    // profile.
    unsavedChangesMessage: window.controller.unsavedChangesMessage
    // The history inputs (Alt+Left, Alt+Right, the mouse buttons) follow the
    // guard of the page-step shortcuts.
    navigationShortcutsEnabled: window._navShortcutsEnabled

    // The global search in the header. It replaces the page filter of the
    // sidebar (`sidebar.searchEnabled: false` below).
    headerExtras: Component {
        GlobalSearchField {
            registry: window.controller.registry
            host: window.host
            onSearchOpenChanged: window._searchOpen = searchOpen
            // A header delegate destroyed with the dropdown open must not
            // leave the page-step shortcuts off for the session.
            Component.onDestruction: window._searchOpen = false
            // The commands of the window. Their ids come from
            // addShellSearchEntries (app/shellsearch.cpp).
            onActionTriggered: actionId => {
                if (actionId === "show-shortcut-overlay")
                    shortcutOverlay.open();
            }
        }
    }

    // The breadcrumb row: the button of the shortcut overlay, and the page
    // actions (Reset the page to its defaults, Discard its unsaved changes).
    breadcrumbTrailing: Component {
        Row {
            spacing: PhosphorDesign.Metrics.space4

            // The "?" shortcut is invisible until you know it, so the overlay
            // has a permanent button too.
            PhosphorDesign.IconButton {
                id: shortcutsButton

                iconName: "keyboard"
                text: i18n("Keyboard shortcuts")
                onClicked: shortcutOverlay.visible ? shortcutOverlay.close() : shortcutOverlay.open()

                PhosphorStyle.ToolTip {
                    parent: shortcutsButton
                    visible: shortcutsButton.hovered
                    delay: 500
                    text: i18nc("@info:tooltip, ? is the keyboard shortcut", "Keyboard shortcuts (?)")
                }
            }

            PhosphorDesign.IconButton {
                id: pageActionsButton

                visible: window.controller.currentPageId.length > 0
                iconName: "more"
                text: i18n("Page actions")
                // The Menu lives at the window root, not inside this delegate.
                onClicked: pageActionsMenu.popup(pageActionsButton, 0, pageActionsButton.height)

                PhosphorStyle.ToolTip {
                    parent: pageActionsButton
                    visible: pageActionsButton.hovered
                    delay: 500
                    text: i18n("Page actions")
                }
            }
        }
    }

    // A change of the mode (the footer switch, or a search result of the
    // other mode) opens the sidebar at the level of the page. UiMode in
    // main.cpp keeps the mode between runs.
    Connections {
        function onShowAdvancedChanged() {
            // Deferred: `sidebar.flattenTree` binds to the same property, and
            // nothing orders that binding against this handler.
            Qt.callLater(window._drillIntoActivePage);
        }

        function onPageRegistered() {
            Qt.callLater(window._bumpPagesRevision);
        }

        target: window.controller.registry
    }

    // A page that opens from outside the sidebar (a deep link, a search
    // result) opens the sidebar at its level.
    Connections {
        function onCurrentPageIdChanged() {
            window._drillIntoActivePage();
            const page = window.controller.currentPageId;
            if ((page === "about" || page.endsWith(":about")) && !whatsNewDialog.visible)
                window.whatsNew.refresh();
        }

        function onDirtyPagesChanged() {
            ++window._dirtyPagesRevision;
        }

        target: window.controller
    }

    onActiveChanged: {
        if (window.active && !whatsNewDialog.visible)
            window.whatsNew.refresh();
    }

    Component.onCompleted: {
        // The mark of Facet, from svg/mark/mono/facet.svg of the branding repository. Phosphor.Design holds only the
        // mark of the suite, and each app registers its own.
        PhosphorDesign.Icons.register("facet", {
            "box": [240, 240, 544],
            "d": "M554.7 408.9L615.1 469.3L615.1 554.7L554.7 615.1L469.3 615.1L408.9 554.7L408.9 469.3L469.3 408.9ZM469.3 392.2L512 250.5L554.7 392.2ZM566.5 397.1L696.9 327.1L626.9 457.5ZM631.8 469.3L773.5 512L631.8 554.7ZM626.9 566.5L696.9 696.9L566.5 626.9ZM554.7 631.8L512 773.5L469.3 631.8ZM457.5 626.9L327.1 696.9L397.1 566.5ZM392.2 554.7L250.5 512L392.2 469.3ZM397.1 457.5L327.1 327.1L457.5 397.1Z"
        });
        var geo = WindowGeometry.load();
        if (geo.width > 0 && geo.height > 0) {
            window.width = geo.width;
            window.height = geo.height;
        }
        if (geo.hasPosition) {
            window.x = geo.x;
            window.y = geo.y;
        }
        window._drillIntoActivePage();
    }

    // The onClosing of SettingsAppWindow asks about the unsaved changes. A
    // Connections adds to the closing signal and does not replace that
    // handler.
    Connections {
        function onClosing(close) {
            // Only a close that happens keeps the geometry, not one that the
            // prompt canceled.
            if (!close.accepted)
                return;

            WindowGeometry.save(window.x, window.y, window.width, window.height);
        }

        // A Save on close that failed keeps the window open. Say why, so the
        // user is not asked the same question again with no reason.
        function onApplyOnCloseFailed(dirtyPageIds, errors) {
            const titles = [];
            for (let i = 0; i < dirtyPageIds.length; ++i) {
                const path = window.controller.titlePathFor(dirtyPageIds[i]);
                if (path.length > 0)
                    titles.push(path);
                else if (dirtyPageIds[i])
                    titles.push(dirtyPageIds[i]);
            }
            // The error of a domain says more than the title of its page.
            if (errors && errors.length > 0)
                window.showToast(i18n("Save did not complete. %1", errors.join(". ")));
            else if (titles.length === 0)
                window.showToast(i18n("Save did not complete. Some pages still have unsaved changes."));
            else
                window.showToast(i18n("Save did not complete. Still unsaved on: %1", titles.join(", ")));
        }

        function onDiscardOnCloseFailed(errors) {
            // Shown before the deferred close, so the user sees it.
            const detail = (errors && errors.length > 0) ? errors.join(". ") : i18n("No details were reported.");
            window.showToast(i18n("Discard did not complete. %1", detail));
        }

        target: window
    }

    Shortcut {
        sequence: "Ctrl+PgUp"
        // A history input that a page holds (a text field) keeps these keys.
        enabled: window._navShortcutsEnabled && !window.historyInputHeld
        onActivated: window.controller.gotoPreviousPage()
    }

    Shortcut {
        sequence: "Ctrl+PgDown"
        enabled: window._navShortcutsEnabled && !window.historyInputHeld
        onActivated: window.controller.gotoNextPage()
    }

    Shortcut {
        sequence: "?"
        enabled: {
            if (whatsNewDialog.visible || creditsDialog.visible || confirmDialogs.anyOpen || window.closeDialog.visible || pageActionsMenu.visible || window._searchOpen || window.historyInputHeld)
                return false;

            // `?` is a character in a text field: no overlay while one has
            // the focus. The Accessible.role check catches TextField and
            // TextArea, which report EditableText or PasswordText.
            var item = window.activeFocusItem;
            if (!item)
                return true;

            if (item instanceof TextInput || item instanceof TextEdit)
                return false;

            var role = item.Accessible.role;
            if (role === Accessible.EditableText || role === Accessible.PasswordText)
                return false;

            return true;
        }
        onActivated: shortcutOverlay.visible ? shortcutOverlay.close() : shortcutOverlay.open()
    }

    PhosphorStyle.Menu {
        id: pageActionsMenu

        PhosphorStyle.MenuItem {
            text: i18n("Reset page to defaults")
            Accessible.name: text
            icon.name: "restart"
            // Only on a page that has something to reset. canResetPage()
            // notifies nothing: the revision re-runs the binding.
            visible: window._canResetCurrentPage
            height: visible ? implicitHeight : 0
            // Disabled too, so that the keys of the menu skip it.
            enabled: window._canResetCurrentPage && !window.controller.applying && !window.controller.discarding
            onTriggered: confirmDialogs.resetPage.open()
        }

        PhosphorStyle.MenuItem {
            text: i18n("Discard changes on this page")
            Accessible.name: text
            icon.name: "undo"
            // isPageOwnDirty() notifies nothing: the revision re-runs the
            // binding on each dirtyPagesChanged of the controller.
            enabled: {
                void window._dirtyPagesRevision;
                return !window.controller.applying && !window.controller.discarding && window.controller.isPageOwnDirty(window.controller.currentPageId);
            }
            onTriggered: confirmDialogs.discardPage.open()
        }
    }

    ConfirmDialogs {
        id: confirmDialogs

        controller: window.controller
    }

    WhatsNewDialog {
        id: whatsNewDialog

        whatsNew: window.whatsNew
    }

    CreditsDialog {
        id: creditsDialog
    }

    KeyboardShortcutOverlay {
        id: shortcutOverlay

        modules: window.host.modules
    }

    QtObject {
        id: flatTitleLabelsObject

        readonly property string windowAppearance: i18n("Appearance")
    }

    sidebar.searchEnabled: false
    // A row whose page, or a page under it, has unsaved changes shows a badge.
    // This includes the hidden pages that a row of the simple mode stands for.
    sidebar.dirtyBadges: true
    sidebar.badgeCounts: window._unseenBadgeCounts
    sidebar.flattenTree: !window.controller.registry.showAdvanced
    sidebar.flatTitleOverrides: window._flatTitleOverrides

    // The switch of the simple and the advanced mode, at the foot of the
    // sidebar.
    sidebar.footerContent: Component {
        Item {
            id: advancedModeFooter

            property bool compact: false

            readonly property string modeLabel: window.controller.registry.showAdvanced ? i18n("Advanced") : i18n("Simple")

            implicitHeight: advancedModeRow.implicitHeight + PhosphorDesign.Metrics.space16

            RowLayout {
                id: advancedModeRow

                anchors.fill: parent
                anchors.leftMargin: advancedModeFooter.compact ? PhosphorDesign.Metrics.space4 : PhosphorDesign.Metrics.pad
                anchors.rightMargin: advancedModeFooter.compact ? PhosphorDesign.Metrics.space4 : PhosphorDesign.Metrics.pad
                anchors.topMargin: PhosphorDesign.Metrics.space8
                anchors.bottomMargin: PhosphorDesign.Metrics.space8
                spacing: advancedModeFooter.compact ? 0 : PhosphorDesign.Metrics.gap

                Item {
                    visible: advancedModeFooter.compact
                    Layout.fillWidth: true
                }

                Text {
                    visible: !advancedModeFooter.compact
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignVCenter
                    text: advancedModeFooter.modeLabel
                    textFormat: Text.PlainText
                    color: PhosphorDesign.Theme.text
                    font.family: PhosphorDesign.Metrics.fontUi
                    font.pixelSize: PhosphorDesign.Metrics.textBody
                    font.weight: PhosphorDesign.Metrics.weightBody
                    elide: Text.ElideRight
                }

                PhosphorStyle.Switch {
                    id: advancedModeSwitch

                    Layout.alignment: Qt.AlignVCenter
                    checked: window.controller.registry.showAdvanced
                    Accessible.name: i18n("Toggle advanced settings")
                    onToggled: window.controller.registry.showAdvanced = checked

                    PhosphorStyle.ToolTip {
                        parent: advancedModeSwitch
                        text: advancedModeFooter.modeLabel
                        visible: advancedModeFooter.compact && advancedModeSwitch.hovered
                        delay: 500
                    }
                }

                Item {
                    visible: advancedModeFooter.compact
                    Layout.fillWidth: true
                }
            }
        }
    }
}
