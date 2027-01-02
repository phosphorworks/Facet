// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "aboutpage.h"

#include <PhosphorControl/ApplicationController.h>
#include <PhosphorControl/ModuleMetadata.h>
#include <PhosphorControl/PageRegistry.h>
#include <PhosphorControl/SearchController.h>
#include <hosti18n.h>

#include <QCoreApplication>
#include <QGuiApplication>
#include <QUrl>
#include <QVariantMap>

#include <optional>
#include <utility>

namespace Facet {

AboutPageController::AboutPageController(PhosphorControl::ModuleHost* modules, WhatsNew* whatsNew, QObject* parent)
    : PhosphorControl::PageController(pageId(), parent)
    , m_modules(modules)
    , m_whatsNew(whatsNew)
{
    connect(m_whatsNew, &WhatsNew::hasUnseenChanged, this, &AboutPageController::updateUnseenReleases);
    // The ids of the unseen modules come from the list of the modules too.
    connect(m_modules, &PhosphorControl::ModuleHost::modulesChanged, this, &AboutPageController::updateUnseenReleases);
    connect(m_modules, &PhosphorControl::ModuleHost::modulesChanged, this, &AboutPageController::updateApps);
    updateUnseenReleases();
    updateApps();
}

QString AboutPageController::pageId()
{
    return QStringLiteral("about");
}

QString AboutPageController::openText()
{
    return HostI18n::tr("Open About", "button that opens the page about this app");
}

QString AboutPageController::version() const
{
    return QCoreApplication::applicationVersion();
}

QString AboutPageController::qtVersion() const
{
    return QString::fromLatin1(qVersion());
}

QString AboutPageController::desktop() const
{
    return desktopText(qEnvironmentVariable("XDG_CURRENT_DESKTOP"), QGuiApplication::platformName());
}

PhosphorControl::ModuleHost* AboutPageController::modules() const
{
    return m_modules;
}

bool AboutPageController::hasUnseenReleases() const
{
    return m_hasUnseenReleases;
}

QStringList AboutPageController::unseenModuleIds() const
{
    return m_unseenModuleIds;
}

QVariantList AboutPageController::apps() const
{
    return m_apps;
}

WhatsNew* AboutPageController::releaseNotes() const
{
    return m_whatsNew;
}

void AboutPageController::updateUnseenReleases()
{
    if (!m_modules || !m_whatsNew) {
        return;
    }
    const bool hasUnseen = m_whatsNew->hasUnseen();
    QStringList ids = m_modules->moduleIds();
    ids.removeIf([this](const QString& id) {
        return !m_whatsNew->isModuleUnseen(id);
    });
    if (hasUnseen == m_hasUnseenReleases && ids == m_unseenModuleIds) {
        return;
    }
    m_hasUnseenReleases = hasUnseen;
    m_unseenModuleIds = std::move(ids);
    Q_EMIT unseenReleasesChanged();
}

void AboutPageController::updateApps()
{
    if (!m_modules) {
        return;
    }
    QVariantList list;
    const QVariantList summaries = m_modules->moduleSummaries();
    for (const QVariant& entry : summaries) {
        const QVariantMap summary = entry.toMap();
        const QString id = summary.value(QStringLiteral("id")).toString();
        const std::optional<PhosphorControl::ModuleMetadata> metadata = m_modules->metadata(id);
        if (!metadata || (metadata->license.isEmpty() && metadata->sourceUrl.isEmpty())) {
            continue;
        }
        list.append(QVariantMap{
            {QStringLiteral("id"), id},
            // The name of the app, or the id when the metadata has no name.
            {QStringLiteral("name"), summary.value(QStringLiteral("name"))},
            {QStringLiteral("license"), metadata->license},
            {QStringLiteral("sourceUrl"), metadata->sourceUrl},
            {QStringLiteral("documentationUrl"), metadata->documentationUrl},
        });
    }
    if (list == m_apps) {
        return;
    }
    m_apps = std::move(list);
    Q_EMIT appsChanged();
}

bool AboutPageController::isDirty() const
{
    return false;
}

void AboutPageController::apply()
{
}

void AboutPageController::discard()
{
}

QString desktopText(const QString& currentDesktop, const QString& platform)
{
    QStringList parts;
    // The first name is the desktop itself, and the others are what it is like.
    const QString name = currentDesktop.section(QLatin1Char(':'), 0, 0).trimmed();
    if (!name.isEmpty()) {
        parts.append(name);
    }
    if (platform.startsWith(QLatin1String("wayland"))) {
        parts.append(QStringLiteral("Wayland"));
    } else if (platform == QLatin1String("xcb")) {
        parts.append(QStringLiteral("X11"));
    } else if (!platform.isEmpty()) {
        parts.append(platform);
    }
    return parts.join(QLatin1String(", "));
}

void registerAboutPage(PhosphorControl::ApplicationController& controller, PhosphorControl::SearchController* search,
                       PhosphorControl::ModuleHost* modules, WhatsNew* whatsNew)
{
    const QString system = PhosphorControl::ModuleHost::categoryNodeId(QStringLiteral("system"));
    const QString parent = controller.registry()->hasPage(system) ? system : QString();
    controller.registerPage(new AboutPageController(modules, whatsNew, &controller), parent,
                            HostI18n::tr("About", "the page about this app"),
                            QUrl(QStringLiteral("qrc:/qt/qml/org/phosphor/facet/qml/pages/AboutPage.qml")),
                            QStringLiteral("info"));
    controller.registry()->setPassesContext(AboutPageController::pageId(), true);
    if (search) {
        search->setPageKeywords(AboutPageController::pageId(),
                                {HostI18n::tr("version"), HostI18n::tr("license"), HostI18n::tr("credits"),
                                 HostI18n::tr("release notes"), HostI18n::tr("documentation"),
                                 HostI18n::tr("source code"), HostI18n::tr("report a problem"),
                                 HostI18n::tr("community"), HostI18n::tr("modules")});
    }
}

QString mapAboutAddress(const PhosphorControl::PageRegistry& registry, const QString& address)
{
    const QString page = address.section(QLatin1Char('#'), 0, 0);
    if (page.endsWith(QLatin1String(":about")) && !registry.hasPage(page)) {
        return AboutPageController::pageId();
    }
    return address;
}

} // namespace Facet
