// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "appstate/whatsnewhistory.h"

#include <PhosphorControl/ModuleHost.h>
#include <PhosphorControl/PageController.h>

#include <QPointer>
#include <QString>
#include <QStringList>
#include <QVariantList>

namespace PhosphorControl {
class ApplicationController;
class PageRegistry;
class SearchController;
}

namespace Facet {

/// The page About, which belongs to Facet and not to a module. The modules
/// have no About page of their own: this page has one row for each of them.
class AboutPageController final : public PhosphorControl::PageController
{
    Q_OBJECT

    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(QString qtVersion READ qtVersion CONSTANT)
    Q_PROPERTY(QString desktop READ desktop CONSTANT)
    Q_PROPERTY(PhosphorControl::ModuleHost* modules READ modules CONSTANT)
    Q_PROPERTY(bool hasUnseenReleases READ hasUnseenReleases NOTIFY unseenReleasesChanged)
    Q_PROPERTY(QStringList unseenModuleIds READ unseenModuleIds NOTIFY unseenReleasesChanged)
    Q_PROPERTY(QVariantList apps READ apps NOTIFY appsChanged)
    Q_PROPERTY(Facet::WhatsNew* releaseNotes READ releaseNotes CONSTANT)

public:
    /// The page belongs to the controller of the window, which outlives both
    /// @p modules and @p whatsNew. It keeps its last values once they are gone.
    AboutPageController(PhosphorControl::ModuleHost* modules, WhatsNew* whatsNew, QObject* parent = nullptr);

    /// The page id, which is also the address of the page.
    [[nodiscard]] static QString pageId();

    /// The text of a button on another page that opens this page.
    [[nodiscard]] static QString openText();

    [[nodiscard]] QString version() const;
    [[nodiscard]] QString qtVersion() const;
    [[nodiscard]] QString desktop() const;
    [[nodiscard]] PhosphorControl::ModuleHost* modules() const;
    [[nodiscard]] bool hasUnseenReleases() const;
    [[nodiscard]] QStringList unseenModuleIds() const;
    /// The apps for the credits, in the order of the modules. Each map has
    /// `id`, `name`, `license`, `sourceUrl` and `documentationUrl`. A module
    /// that is a part of an app gives no license and no source, and it is not
    /// in the list.
    [[nodiscard]] QVariantList apps() const;

    /// The release notes of each app.
    [[nodiscard]] WhatsNew* releaseNotes() const;

    bool isDirty() const override;
    void apply() override;
    void discard() override;

Q_SIGNALS:
    void unseenReleasesChanged();
    void appsChanged();

private:
    void updateUnseenReleases();
    void updateApps();

    QPointer<PhosphorControl::ModuleHost> m_modules;
    QPointer<WhatsNew> m_whatsNew;
    bool m_hasUnseenReleases = false;
    QStringList m_unseenModuleIds;
    QVariantList m_apps;
};

/// The name of the desktop and the window system, for example
/// "Phosphor, Wayland". @p currentDesktop is the value of
/// XDG_CURRENT_DESKTOP, and @p platform is QGuiApplication::platformName().
[[nodiscard]] QString desktopText(const QString& currentDesktop, const QString& platform);

/// Registers the page About in @p controller, as the last entry below the
/// heading "System". Call it after ModuleHost::start(), which makes the
/// heading. Without a module in that category, the page goes to the top level.
/// @p search gets the words that find the page, and can be null.
void registerAboutPage(PhosphorControl::ApplicationController& controller, PhosphorControl::SearchController* search,
                       PhosphorControl::ModuleHost* modules, WhatsNew* whatsNew);

/// The address map of the host (SettingsHost::setAddressMap). The About page
/// of a module, `<module>:about`, opens the page About when @p registry does
/// not have it. Each other address stays as it is.
[[nodiscard]] QString mapAboutAddress(const PhosphorControl::PageRegistry& registry, const QString& address);

} // namespace Facet
