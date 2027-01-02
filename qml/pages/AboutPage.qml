// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design as PhosphorDesign
import Phosphor.Settings as PhosphorSettings
import org.phosphor.control as PhosphorControl

// The page About of Facet: its version, the modules that it has, and where to get help. The
// modules have no About page of their own. The release notes of each app open in the place of
// the page, as its task (see PageHost of Phosphor.Settings). The credits are a dialog of the
// window.
Item {
    id: root

    // PageHost sets both.
    required property QtObject controller
    required property PhosphorControl.ApplicationController settingsApp
    readonly property Window hostWindow: root.Window.window

    property bool showsReleases: false
    readonly property string task: root.showsReleases ? i18n("What's new") : ""

    // The item that had the focus when the release notes opened.
    property Item _opener: null

    function showReleases(): void {
        root._opener = root.Window.activeFocusItem;
        root.controller.releaseNotes.prepareForOpen();
        root.showsReleases = true;
        notes.forceActiveFocus();
    }

    function endTask(takesFocus: bool): void {
        const opener = root._opener;
        root._opener = null;
        root.showsReleases = false;
        root.controller.releaseNotes.close();
        // The control that had the focus is gone with the release notes, so the page takes its place. The focus stays in
        // the sidebar or in the next page when it is there.
        if (takesFocus && opener)
            opener.forceActiveFocus();
        else if (notes.focus)
            about.focus = true;
    }

    function revealAnchor(anchorId: string): void {
        about.revealAnchor(anchorId);
    }

    PhosphorSettings.AboutPage {
        id: about

        objectName: "facetAboutPage"
        anchors.fill: parent
        visible: !root.showsReleases
        appName: i18n("Facet")
        appIcon: "facet"
        appVersion: root.controller.version
        license: "GPL-3.0-or-later"
        qtVersion: root.controller.qtVersion
        desktopInfo: root.controller.desktop
        moduleHost: root.controller.modules
        showWhatsNew: true
        hasUnseenReleases: root.controller.hasUnseenReleases
        unseenModuleIds: root.controller.unseenModuleIds
        docsUrl: "https://phosphor-works.org/facet/"
        sourceUrl: "https://github.com/phosphorworks/Facet"
        issueUrl: "https://github.com/phosphorworks/Facet/issues/new"
        communityUrl: "https://discord.gg/9CQzAptdJ5"
        showCredits: true
        onWhatsNewRequested: root.showReleases()
        onCreditsRequested: root.hostWindow.showCredits(root.controller.apps)
    }

    // Made again each time, so the search and the filter start empty.
    Loader {
        id: notes

        active: root.showsReleases
        visible: root.showsReleases
        width: Math.min(parent.width, PhosphorDesign.Metrics.pageWidth)
        height: Math.max(0, parent.height - PhosphorDesign.Metrics.space20)

        // A screen reader says the title when the release notes open.
        Accessible.role: Accessible.Grouping
        Accessible.name: root.task

        // The focus stays here, so the release notes get each key that scrolls them from here.
        Keys.forwardTo: notes.item ? [notes.item] : []

        // The field of the search takes Escape while it has text. A held key clears the text and does not also leave.
        Keys.onEscapePressed: event => {
            if (!event.isAutoRepeat)
                root.endTask(true);
        }

        // The Loader has the focus after the release notes open, and it is no stop of Tab. Without this, Tab starts at
        // the first control of the window.
        Keys.onTabPressed: notes.nextItemInFocusChain(true).forceActiveFocus(Qt.TabFocusReason)
        Keys.onBacktabPressed: notes.nextItemInFocusChain(false).forceActiveFocus(Qt.BacktabFocusReason)

        sourceComponent: PhosphorDesign.ReleaseNotes {
            objectName: "facetReleaseNotes"
            releases: root.controller.releaseNotes.releases
            failed: root.controller.releaseNotes.failed
            onIssueActivated: (number, name) => root.controller.releaseNotes.openIssue(number, name)
        }
    }
}
