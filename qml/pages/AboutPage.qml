// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Settings as PhosphorSettings
import org.phosphor.control as PhosphorControl

// The page About of Facet: its version, the modules that it has, and where to get help. The
// modules have no About page of their own. The release notes and the credits are dialogs of the
// window.
PhosphorSettings.AboutPage {
    id: root

    // PageHost sets both.
    required property QtObject controller
    required property PhosphorControl.ApplicationController settingsApp
    readonly property Window hostWindow: root.Window.window

    objectName: "facetAboutPage"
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
    onWhatsNewRequested: root.hostWindow.showWhatsNew()
    onCreditsRequested: root.hostWindow.showCredits(root.controller.apps)
}
