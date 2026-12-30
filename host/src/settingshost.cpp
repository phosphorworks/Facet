// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "settingshost.h"

#include "hostidentity.h"
#include "hostlogging.h"

#include <PhosphorControl/ApplicationController.h>
#include <PhosphorControl/ModuleHost.h>
#include <PhosphorControl/PageRegistry.h>
#include <PhosphorPaths/Translations.h>

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QLibraryInfo>
#include <QQmlEngine>
#include <QQuickStyle>

namespace Facet {

void SettingsHost::setUpApplication(QGuiApplication& app, const HostOptions& options)
{
    PhosphorPaths::loadTranslations(&app, options.appCatalogs, options.commonCatalogs);

    app.setApplicationName(options.applicationName);
    app.setApplicationVersion(options.version);
    app.setOrganizationName(QStringLiteral("phosphor-works"));
    app.setOrganizationDomain(QStringLiteral("phosphor-works.org"));
    app.setDesktopFileName(HostIdentity::AppId);
    QGuiApplication::setWindowIcon(QIcon::fromTheme(HostIdentity::AppId));
}

QStringList SettingsHost::styleImportPaths()
{
    QStringList importPaths;
    for (const char* envVar : {"QML_IMPORT_PATH", "NIXPKGS_QT6_QML_IMPORT_PATH", "QML2_IMPORT_PATH"}) {
        const QString value = qEnvironmentVariable(envVar);
        if (!value.isEmpty()) {
            importPaths.append(value.split(QDir::listSeparator(), Qt::SkipEmptyParts));
        }
    }
    const QString qtImports = QLibraryInfo::path(QLibraryInfo::QmlImportsPath);
    if (!qtImports.isEmpty()) {
        importPaths.append(qtImports);
    }
    return importPaths;
}

QString SettingsHost::defaultStyleForImportPaths(const QStringList& importPaths)
{
    for (const QString& importPath : importPaths) {
        if (importPath.isEmpty()) {
            continue;
        }
        if (QFileInfo(QDir(importPath).filePath(QStringLiteral("org/kde/desktop/qmldir"))).isFile()) {
            return QStringLiteral("org.kde.desktop");
        }
    }
    return QStringLiteral("Fusion");
}

void SettingsHost::setUpStyle()
{
    if (!qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_STYLE")) {
        return;
    }

    // Legacy Kirigami control modules rely on Kirigami's PlatformPluginFactory,
    // which only recognizes styles it knows about. Setting Phosphor.Style as
    // the global QQuickStyle makes Kirigami fall back to its hardcoded light
    // BasicTheme while Phosphor.Style draws light-on-dark labels, producing
    // white-on-white cards in dark mode. Facet's own shell and ported modules
    // import Phosphor.Design and Phosphor.Style explicitly, so keep
    // org.kde.desktop (or Fusion when qqc2-desktop-style is absent) as the
    // global style until all shipped modules finish porting to Phosphor.Design.
    QQuickStyle::setStyle(defaultStyleForImportPaths(styleImportPaths()));
}

bool SettingsHost::addSharedQmlImportDirectory(QQmlEngine& engine, const QString& relativeDirectory)
{
    const QString directory = QDir::cleanPath(QDir(QCoreApplication::applicationDirPath()).filePath(relativeDirectory));
    if (!QFileInfo::exists(directory)) {
        qCWarning(lcHost) << "The QML import directory" << directory
                          << "is missing: the shared QML modules will not load";
        return false;
    }
    engine.addImportPath(directory);
    return true;
}

SettingsHost::SettingsHost(PhosphorControl::ApplicationController* controller, QObject* parent)
    : QObject(parent)
    , m_controller(controller)
    , m_modules(new PhosphorControl::ModuleHost(controller, this))
{
    Q_ASSERT(controller);
    // A quit that is not a close of the window: the window asks the user
    // about the staged edits only when the user closes it.
    if (QCoreApplication* application = QCoreApplication::instance()) {
        connect(application, &QCoreApplication::aboutToQuit, this, &SettingsHost::discardStagedEdits);
    }
}

SettingsHost::~SettingsHost()
{
    // Before the controller goes: its config backends save what is staged in
    // them when they are destroyed.
    discardStagedEdits();
}

void SettingsHost::discardStagedEdits()
{
    if (!m_controller) {
        return;
    }
    // discardAll() refuses while an async batch waits for a domain, and the
    // event loop no longer runs to finish it.
    if (m_controller->isApplying() || m_controller->isDiscarding()) {
        qCInfo(lcHost) << "Stopping the save or discard that still waits, because the application ends";
        m_controller->forceResetAsyncState();
    }
    if (m_controller->isDirty()) {
        qCInfo(lcHost) << "Discarding the unsaved changes, because the application ends";
        m_controller->discardAll();
    }
}

PhosphorControl::ApplicationController* SettingsHost::controller() const
{
    return m_controller;
}

void SettingsHost::setNavigator(Navigator navigator)
{
    m_navigator = std::move(navigator);
}

void SettingsHost::setAddressMap(AddressMap map)
{
    m_addressMap = std::move(map);
}

void SettingsHost::navigateTo(const QString& address)
{
    if (address.isEmpty()) {
        return;
    }
    QString target;
    constexpr QLatin1String kModulePrefix("@module/");
    if (address.startsWith(kModulePrefix)) {
        const QString moduleId = address.mid(kModulePrefix.size());
        target = firstPageForModule(moduleId);
        if (target.isEmpty()) {
            qCWarning(lcHost) << "No navigable page found for module:" << moduleId;
            return;
        }
    } else {
        target = m_modules ? m_modules->resolvePageAlias(address) : address;
        // When --module qualified a legacy alias (e.g. "placement:tiling") that
        // is not itself a page id or qualified alias, fall back to resolving
        // the unqualified alias while keeping any "#anchor" suffix.
        if (m_modules && target == address) {
            const qsizetype hash = address.indexOf(QLatin1Char('#'));
            const QString pagePart = hash < 0 ? address : address.left(hash);
            const qsizetype colon = pagePart.indexOf(QLatin1Char(':'));
            const bool isKnownPage =
                m_controller && m_controller->registry() && m_controller->registry()->hasPage(pagePart);
            if (colon > 0 && !isKnownPage) {
                const QString requestedPrefix = pagePart.left(colon + 1);
                const QString unqualified = address.mid(colon + 1);
                const QString aliased = m_modules->resolvePageAlias(unqualified);
                if (aliased != unqualified && aliased.startsWith(requestedPrefix)) {
                    target = aliased;
                }
            }
        }
    }
    if (m_addressMap) {
        target = m_addressMap(target);
    }
    if (m_navigator) {
        m_navigator(target);
    } else {
        navigateController(target);
    }
}

QString SettingsHost::defaultStartAddress() const
{
    if (!m_controller || !m_controller->registry()) {
        return {};
    }
    const PhosphorControl::PageRegistry* registry = m_controller->registry();
    const bool advanced = registry->showAdvanced();
    QString fallback;
    for (const PhosphorControl::PageRegistry::Entry* entry : registry->pagesInTreeOrder()) {
        if (!entry || entry->qmlSource.isEmpty() || entry->isHidden) {
            continue;
        }
        if (registry->allowedInMode(entry->id, advanced)) {
            return entry->id;
        }
        if (fallback.isEmpty() && registry->allowedInMode(entry->id, !advanced)) {
            fallback = entry->id;
        }
    }
    return fallback;
}

QString SettingsHost::firstPageForModule(const QString& moduleId) const
{
    if (moduleId.isEmpty() || !m_controller || !m_controller->registry()) {
        return {};
    }
    const PhosphorControl::PageRegistry* registry = m_controller->registry();
    const bool advanced = registry->showAdvanced();
    const QString prefix = moduleId + QLatin1Char(':');
    QString fallback;
    for (const PhosphorControl::PageRegistry::Entry* entry : registry->pagesInTreeOrder()) {
        if (!entry || entry->qmlSource.isEmpty() || entry->isHidden) {
            continue;
        }
        if (!entry->id.startsWith(prefix)) {
            continue;
        }
        if (registry->allowedInMode(entry->id, advanced)) {
            return entry->id;
        }
        if (fallback.isEmpty() && registry->allowedInMode(entry->id, !advanced)) {
            fallback = entry->id;
        }
    }
    if (!fallback.isEmpty()) {
        return fallback;
    }
    const QString refusedId = PhosphorControl::ModuleHost::refusedPageId(moduleId);
    if (registry->hasPage(refusedId)
        && (registry->allowedInMode(refusedId, advanced) || registry->allowedInMode(refusedId, !advanced))) {
        return refusedId;
    }
    return {};
}

void SettingsHost::navigateController(const QString& address)
{
    if (!m_controller) {
        return;
    }
    const qsizetype hash = address.indexOf(QLatin1Char('#'));
    const QString page = hash < 0 ? address : address.left(hash);
    const QString anchor = hash < 0 ? QString() : address.mid(hash + 1);
    if (PhosphorControl::PageRegistry* registry = m_controller->registry()) {
        const bool advanced = registry->showAdvanced();
        if (registry->hasPage(page) && !registry->allowedInMode(page, advanced)
            && registry->allowedInMode(page, !advanced)) {
            registry->setShowAdvanced(!advanced);
        }
    }
    // The anchor first: the page takes it when it is built, and the page
    // change below builds it.
    m_controller->setPendingAnchor(page, anchor);
    m_controller->setCurrentPageId(page);
}

HostLaunchController::AcquireResult
SettingsHost::claimInstance(const QStringList& arguments, const QString& activationToken, const QString& socketPath)
{
    if (!m_launcher) {
        const QString resolvedPath = socketPath.isEmpty()
            ? HostLaunchController::defaultSocketPath(QCoreApplication::applicationName())
            : socketPath;
        m_launcher = new HostLaunchController(
            resolvedPath,
            [this](const QString& address) {
                navigateTo(address);
            },
            this);
    }
    return m_launcher->acquireOrForward(arguments, activationToken);
}

} // namespace Facet
