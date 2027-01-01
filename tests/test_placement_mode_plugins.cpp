// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_placement_mode_plugins.cpp
 * @brief Integration tests for dynamic placement mode control-module plugins in Facet.
 *
 * 1. Removing a mode plugin hides its pages, sidebar rows, toggles, and extensions with zero warnings.
 *    Saving a change in Facet preserves the omitted mode's keys in `config.json`.
 * 2. Adding a mock fourth placement mode (`placement-monocle.so`) passes real ABI vetting.
 *    Facet shows its page in the sidebar and its extension in `placement:general`, and renders both QML views cleanly.
 */

#include "app/shellqmli18n.h"
#include "appstate/whatsnewhistory.h"

#include <settingshost.h>

#include <PhosphorAnimation/CurveLoader.h>
#include <PhosphorAnimation/CurveRegistry.h>
#include <PhosphorAnimation/PhosphorCurve.h>
#include <PhosphorAnimation/PhosphorProfileRegistry.h>
#include <PhosphorAnimation/ProfileLoader.h>
#include <PhosphorAnimation/QtQuickClockManager.h>
#include <PhosphorControl/ApplicationController.h>
#include <PhosphorControl/ExtensionSlotModel.h>
#include <PhosphorControl/ModuleHost.h>
#include <PhosphorControl/PageController.h>
#include <PhosphorControl/PageRegistry.h>
#include <PhosphorControl/PageToggle.h>
#include <PhosphorControl/SearchController.h>
#include <PhosphorPaths/QmlRuntime.h>
#include <PhosphorPaths/SuiteDirectories.h>
#include <PhosphorRegistry/PluginCatalog.h>

#include <QApplication>
#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QFileDevice>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMutex>
#include <QMutexLocker>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlError>
#include <QQmlIncubationController>
#include <QQmlPropertyMap>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSet>
#include <QSignalSpy>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>

#include <expected>
#include <unistd.h>

#ifndef P_PLACEMENT_MODULE_PLUGIN
#error "P_PLACEMENT_MODULE_PLUGIN must be defined by tests/CMakeLists.txt"
#endif
#ifndef P_MONOCLE_MODULE_PLUGIN
#error "P_MONOCLE_MODULE_PLUGIN must be defined by tests/CMakeLists.txt"
#endif
#ifndef P_MODULE_STAGING_DIR
#error "P_MODULE_STAGING_DIR must be defined by tests/CMakeLists.txt"
#endif
#ifndef P_QML_IMPORT_DIR
#error "P_QML_IMPORT_DIR must be defined by tests/CMakeLists.txt"
#endif

namespace {

struct PluginSpec
{
    QString fileName;
    QString sourcePath;
};

class ScopedEnvVar
{
public:
    ScopedEnvVar(const char* varName, const QByteArray& newValue)
        : m_name(varName)
        , m_wasSet(qEnvironmentVariableIsSet(varName))
        , m_previousValue(m_wasSet ? qgetenv(varName) : QByteArray())
    {
        qputenv(m_name.constData(), newValue);
    }

    ~ScopedEnvVar()
    {
        if (m_wasSet) {
            qputenv(m_name.constData(), m_previousValue);
        } else {
            qunsetenv(m_name.constData());
        }
    }

    ScopedEnvVar(const ScopedEnvVar&) = delete;
    ScopedEnvVar& operator=(const ScopedEnvVar&) = delete;

private:
    QByteArray m_name;
    bool m_wasSet = false;
    QByteArray m_previousValue;
};

struct MessageCapture
{
    struct Entry
    {
        QtMsgType type = QtDebugMsg;
        QString file;
        QString text;
    };

    static QMutex s_mutex;
    static QList<Entry> s_entries;
    static QtMessageHandler s_previous;

    MessageCapture()
    {
        QMutexLocker lock(&s_mutex);
        s_entries.clear();
        s_previous = qInstallMessageHandler(&MessageCapture::handle);
    }

    ~MessageCapture()
    {
        qInstallMessageHandler(s_previous);
        QMutexLocker lock(&s_mutex);
        s_previous = nullptr;
    }

    MessageCapture(const MessageCapture&) = delete;
    MessageCapture& operator=(const MessageCapture&) = delete;

    static void handle(QtMsgType type, const QMessageLogContext& context, const QString& message)
    {
        QtMessageHandler prev = nullptr;
        {
            QMutexLocker lock(&s_mutex);
            if (type != QtDebugMsg && type != QtInfoMsg) {
                s_entries.append(Entry{
                    .type = type,
                    .file = context.file != nullptr ? QString::fromUtf8(context.file) : QString(),
                    .text = message,
                });
            }
            prev = s_previous;
        }
        if (prev != nullptr) {
            prev(type, context, message);
        }
    }

    [[nodiscard]] QList<Entry> entries() const
    {
        QMutexLocker lock(&s_mutex);
        return s_entries;
    }

    [[nodiscard]] QStringList qmlWarnings() const
    {
        static const QRegularExpression qmlLocation(QStringLiteral("\\.qml:\\d+"));
        QStringList result;
        for (const Entry& entry : entries()) {
            if (entry.text.contains(qmlLocation) || entry.file.endsWith(QLatin1String(".qml"))) {
                result.append(entry.text);
            }
        }
        return result;
    }

    [[nodiscard]] QStringList warningsMentioning(const QStringList& tokens) const
    {
        QStringList result;
        for (const Entry& entry : entries()) {
            for (const QString& token : tokens) {
                if (entry.text.contains(token, Qt::CaseInsensitive)) {
                    result.append(entry.text);
                    break;
                }
            }
        }
        return result;
    }
};

QMutex MessageCapture::s_mutex;
QList<MessageCapture::Entry> MessageCapture::s_entries;
QtMessageHandler MessageCapture::s_previous = nullptr;

bool stageModules(const QString& controlDir, const QList<PluginSpec>& specs)
{
    if (!QDir().mkpath(controlDir)) {
        return false;
    }
    const QFileDevice::Permissions mode = QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner
        | QFileDevice::ReadGroup | QFileDevice::ExeGroup | QFileDevice::ReadOther | QFileDevice::ExeOther;
    if (!QFile::setPermissions(controlDir, mode)) {
        return false;
    }
    for (const PluginSpec& spec : specs) {
        const QString targetPath = controlDir + QLatin1Char('/') + spec.fileName;
        if (::link(QFile::encodeName(spec.sourcePath).constData(), QFile::encodeName(targetPath).constData()) != 0
            && !QFile::copy(spec.sourcePath, targetPath)) {
            return false;
        }
        if (!QFile::setPermissions(targetPath, mode)) {
            return false;
        }
    }
    return true;
}

bool writeJsonFile(const QString& filePath, const QJsonObject& object)
{
    if (!QDir().mkpath(QFileInfo(filePath).absolutePath())) {
        return false;
    }
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    const QByteArray bytes = QJsonDocument(object).toJson(QJsonDocument::Indented);
    return file.write(bytes) == bytes.size() && file.flush();
}

[[nodiscard]] std::expected<QJsonObject, QString> readJsonFile(const QString& filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        return std::unexpected(QStringLiteral("Failed to open %1: %2").arg(filePath, file.errorString()));
    }
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        return std::unexpected(QStringLiteral("Failed to parse %1: %2").arg(filePath, parseError.errorString()));
    }
    if (!doc.isObject()) {
        return std::unexpected(QStringLiteral("Expected JSON object root in %1").arg(filePath));
    }
    return doc.object();
}

QSet<QString> collectVisibleSidebarIds(PhosphorControl::PageRegistry* registry, bool advanced)
{
    QSet<QString> ids;
    if (registry == nullptr) {
        return ids;
    }
    registry->setShowAdvanced(advanced);
    const auto walk = [&](this const auto& self, const QList<PhosphorControl::PageRegistry::Entry>& entries) -> void {
        for (const PhosphorControl::PageRegistry::Entry& entry : entries) {
            ids.insert(entry.id);
            self(registry->visibleChildPages(entry.id));
        }
    };
    walk(registry->visibleChildPages(QString()));
    return ids;
}

bool navModelContainsId(const QVariantList& entries, const QString& targetId)
{
    for (const QVariant& itemVar : entries) {
        const QVariantMap item = itemVar.toMap();
        if (item.value(QStringLiteral("id")).toString() == targetId) {
            return true;
        }
        if (item.contains(QStringLiteral("children"))
            && navModelContainsId(item.value(QStringLiteral("children")).toList(), targetId)) {
            return true;
        }
    }
    return false;
}

QQuickItem* findQuickItem(QQuickItem* root, const QString& objectName)
{
    if (root == nullptr) {
        return nullptr;
    }
    if (root->objectName() == objectName) {
        return root;
    }
    const QList<QQuickItem*> children = root->childItems();
    for (QQuickItem* child : children) {
        if (QQuickItem* found = findQuickItem(child, objectName)) {
            return found;
        }
    }
    return nullptr;
}

bool waitForIdle(QQmlApplicationEngine& engine, int timeoutMs = 15000)
{
    constexpr int kIdlePasses = 6;
    constexpr int kPassMs = 10;
    QDeadlineTimer deadline(timeoutMs);
    int idlePasses = 0;
    while (idlePasses < kIdlePasses) {
        if (deadline.hasExpired()) {
            return false;
        }
        const QDeadlineTimer pass(kPassMs);
        while (!pass.hasExpired()) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, int(pass.remainingTime()));
        }
        QQmlIncubationController* incubation = engine.incubationController();
        const bool incubating = incubation != nullptr && incubation->incubatingObjectCount() > 0;
        idlePasses = incubating ? 0 : idlePasses + 1;
    }
    return true;
}

QString formatWarnings(const QList<QQmlError>& warnings)
{
    QStringList out;
    out.reserve(warnings.size());
    for (const QQmlError& err : warnings) {
        out.append(err.toString());
    }
    return out.join(QLatin1Char('\n'));
}

} // namespace

class TestPlacementModePlugins : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    /// Removing `placement-scrolling.so` hides its pages, sidebar entries, toggles,
    /// and extensions with zero load errors or warnings. Saving a change in Facet
    /// keeps the omitted mode's keys intact in `config.json`.
    void removedMode_hidesOmittedPluginAndPreservesConfigKeys()
    {
        QVERIFY(QDir().mkpath(QStringLiteral(P_MODULE_STAGING_DIR)));
        QTemporaryDir staging(QStringLiteral(P_MODULE_STAGING_DIR "/removed-mode-XXXXXX"));
        QVERIFY(staging.isValid());

        const QString controlDir = staging.filePath(QStringLiteral("control"));
        QList<PluginSpec> stagedModules{
            {QStringLiteral("placement.so"), QStringLiteral(P_PLACEMENT_MODULE_PLUGIN)},
        };
#ifdef P_SNAPPING_MODULE_PLUGIN
        stagedModules.append({QStringLiteral("placement-snapping.so"), QStringLiteral(P_SNAPPING_MODULE_PLUGIN)});
#endif
#ifdef P_TILING_MODULE_PLUGIN
        stagedModules.append({QStringLiteral("placement-tiling.so"), QStringLiteral(P_TILING_MODULE_PLUGIN)});
#endif
        QVERIFY(stageModules(controlDir, stagedModules));

        // Point XDG_CONFIG_HOME to our staging directory and seed config.json with
        // keys for the omitted placement-scrolling mode. Also seed an omitted
        // monocle entry under Placement.EnabledModes.
        const QString xdgConfigHome = staging.filePath(QStringLiteral("xdg-config"));
        const QString configPath = xdgConfigHome + QStringLiteral("/phosphor-works/facet-page-check/config.json");
        const QJsonObject seededConfig{
            {QStringLiteral("Version"), 1},
            {QStringLiteral("Placement"),
             QJsonObject{
                 {QStringLiteral("EnabledModes"),
                  QJsonObject{
                      {QStringLiteral("scrolling"), false},
                      {QStringLiteral("monocle"), true},
                  }},
             }},
            {QStringLiteral("Scrolling"),
             QJsonObject{
                 {QStringLiteral("AlwaysCenterSingleColumn"), true},
                 {QStringLiteral("DefaultColumnWidthValue"), 0.65},
                 {QStringLiteral("Behavior"),
                  QJsonObject{
                      {QStringLiteral("GroupSameAppAsTabs"), true},
                  }},
             }},
        };
        QVERIFY(writeJsonFile(configPath, seededConfig));

        const ScopedEnvVar configHomeGuard("XDG_CONFIG_HOME", xdgConfigHome.toUtf8());

        MessageCapture messages;

        PhosphorControl::ApplicationController app;
        PhosphorControl::SearchController search(&app);
        Facet::SettingsHost host(&app);
        PhosphorControl::ModuleHost* modules = host.modules();
        modules->setSearchPaths({{controlDir, PhosphorRegistry::PluginOrigin::Development}});
        modules->setSentinelPath(staging.filePath(QStringLiteral("control-loading")));
        modules->setSearchController(&search);
        modules->setLiveReload(false);
        modules->setLocale(QLocale::c());
        modules->setPrimaryModule(QStringLiteral("placement"));
        modules->start();

        // Zero refused modules or refused extensions.
        QVERIFY2(modules->refusedModules().isEmpty(), "No staged module should be refused");
        QVERIFY2(modules->refusedExtensions().isEmpty(), "No extension should be refused");

        // ModuleHost discovers the present modules. Omitted mode plugins stay absent.
        const QStringList ids = modules->moduleIds();
        QVERIFY(ids.contains(QStringLiteral("placement")));
#ifdef P_SNAPPING_MODULE_PLUGIN
        QVERIFY(ids.contains(QStringLiteral("placement-snapping")));
#else
        QVERIFY(!ids.contains(QStringLiteral("placement-snapping")));
#endif
#ifdef P_TILING_MODULE_PLUGIN
        QVERIFY(ids.contains(QStringLiteral("placement-tiling")));
#else
        QVERIFY(!ids.contains(QStringLiteral("placement-tiling")));
#endif
        QVERIFY(!ids.contains(QStringLiteral("placement-scrolling")));
        QVERIFY(!ids.contains(QStringLiteral("placement-monocle")));

        for (const QString& id : ids) {
            QString error;
            QVERIFY2(modules->loadModule(id, &error),
                     qPrintable(QStringLiteral("Module %1 failed to load: %2").arg(id, error)));
        }

        // Zero warnings or errors mentioning the omitted mode plugins.
        const QStringList omittedWarnings =
            messages.warningsMentioning({QStringLiteral("placement-scrolling"), QStringLiteral("placement-monocle")});
        QVERIFY2(omittedWarnings.isEmpty(), qPrintable(omittedWarnings.join(QLatin1Char('\n'))));

        // Core placement pages and any present optional mode plugins' pages are
        // registered, bound, and visible in the sidebar.
        const QSet<QString> simpleSidebar = collectVisibleSidebarIds(app.registry(), false);
        const QSet<QString> advancedSidebar = collectVisibleSidebarIds(app.registry(), true);
        QStringList expectedPresentPages{
            QStringLiteral("placement:overview"),
            QStringLiteral("placement:general"),
            QStringLiteral("placement:rules"),
        };
#ifdef P_SNAPPING_MODULE_PLUGIN
        expectedPresentPages.append({
            QStringLiteral("placement-snapping:snapping-general"),
            QStringLiteral("placement-snapping:snapping-layouts"),
        });
#endif
#ifdef P_TILING_MODULE_PLUGIN
        expectedPresentPages.append({
            QStringLiteral("placement-tiling:tiling-general"),
            QStringLiteral("placement-tiling:tiling-algorithms"),
        });
#endif
        for (const QString& pageId : expectedPresentPages) {
            QVERIFY2(app.registry()->hasPage(pageId), qPrintable(QStringLiteral("Missing page %1").arg(pageId)));
            QVERIFY2(app.registry()->controller(pageId) != nullptr,
                     qPrintable(QStringLiteral("Null controller for %1").arg(pageId)));
            QVERIFY2(simpleSidebar.contains(pageId) || advancedSidebar.contains(pageId),
                     qPrintable(QStringLiteral("Expected %1 visible in sidebar").arg(pageId)));
        }
#ifdef P_SNAPPING_MODULE_PLUGIN
        QVERIFY(app.pageToggle(QStringLiteral("placement-snapping:snapping")) != nullptr);
#else
        QCOMPARE(app.pageToggle(QStringLiteral("placement-snapping:snapping")), nullptr);
#endif
#ifdef P_TILING_MODULE_PLUGIN
        QVERIFY(app.pageToggle(QStringLiteral("placement-tiling:tiling")) != nullptr);
#else
        QCOMPARE(app.pageToggle(QStringLiteral("placement-tiling:tiling")), nullptr);
#endif

        // Omitted mode plugins register no pages, no sidebar rows, no toggles,
        // and no extensions anywhere in Facet.
        for (const PhosphorControl::PageRegistry::Entry& entry : app.registry()->allPagesRef()) {
            QVERIFY2(!entry.id.startsWith(QStringLiteral("placement-scrolling:")),
                     qPrintable(QStringLiteral("Unexpected omitted-mode page %1").arg(entry.id)));
            QVERIFY2(!entry.id.startsWith(QStringLiteral("placement-monocle:")),
                     qPrintable(QStringLiteral("Unexpected omitted-mode page %1").arg(entry.id)));
            for (const QString& extId : modules->extensionsOn(entry.id)) {
                QVERIFY2(!extId.startsWith(QStringLiteral("placement-scrolling:")),
                         qPrintable(QStringLiteral("Unexpected omitted-mode extension %1 on %2").arg(extId, entry.id)));
                QVERIFY2(!extId.startsWith(QStringLiteral("placement-monocle:")),
                         qPrintable(QStringLiteral("Unexpected omitted-mode extension %1 on %2").arg(extId, entry.id)));
            }
        }
        for (const QSet<QString>& sidebarSet : {simpleSidebar, advancedSidebar}) {
            for (const QString& id : sidebarSet) {
                QVERIFY2(!id.startsWith(QStringLiteral("placement-scrolling:")),
                         qPrintable(QStringLiteral("Omitted mode visible in sidebar: %1").arg(id)));
                QVERIFY2(!id.startsWith(QStringLiteral("placement-monocle:")),
                         qPrintable(QStringLiteral("Omitted mode visible in sidebar: %1").arg(id)));
            }
        }
        QCOMPARE(app.pageToggle(QStringLiteral("placement-scrolling:scrolling")), nullptr);
        QCOMPARE(app.pageToggle(QStringLiteral("placement-monocle:monocle")), nullptr);

        PhosphorControl::ExtensionSlotModel generalAfterOsd;
        generalAfterOsd.setSettingsApp(&app);
        generalAfterOsd.setPageId(QStringLiteral("placement:general"));
        generalAfterOsd.setSlotId(QStringLiteral("after:onScreenDisplay"));
        QCOMPARE(generalAfterOsd.count(), 0);

        // Global search returns no entries from omitted mode plugins.
        search.setLimit(-1);
        for (const QString& query : {QStringLiteral("scrolling"), QStringLiteral("monocle")}) {
            search.setQuery(query);
            const QVariantList hits = search.results();
            for (const QVariant& itemVar : hits) {
                const QVariantMap hit = itemVar.toMap();
                const QString pageId = hit.value(QStringLiteral("pageId")).toString();
                const QString address = hit.value(QStringLiteral("address")).toString();
                QVERIFY2(!pageId.startsWith(QStringLiteral("placement-scrolling:")),
                         qPrintable(QStringLiteral("Unexpected search pageId %1 for query %2").arg(pageId, query)));
                QVERIFY2(!pageId.startsWith(QStringLiteral("placement-monocle:")),
                         qPrintable(QStringLiteral("Unexpected search pageId %1 for query %2").arg(pageId, query)));
                QVERIFY2(!address.contains(QStringLiteral("placement-scrolling:")),
                         qPrintable(QStringLiteral("Unexpected search address %1 for query %2").arg(address, query)));
                QVERIFY2(!address.contains(QStringLiteral("placement-monocle:")),
                         qPrintable(QStringLiteral("Unexpected search address %1 for query %2").arg(address, query)));
            }
        }

        // Apply a real edit on placement:general through Facet and verify that
        // the edit persists while every omitted-mode key in config.json stays
        // intact.
        app.setCurrentPageId(QStringLiteral("placement:general"));
        PhosphorControl::PageController* generalController =
            app.registry()->controller(QStringLiteral("placement:general"));
        QVERIFY(generalController != nullptr);
        auto* generalValues = generalController->property("values").value<QQmlPropertyMap*>();
        QVERIFY(generalValues != nullptr);
        QCOMPARE(generalValues->value(QStringLiteral("showOsd")).toBool(), true);
        generalValues->setProperty("showOsd", false);
        QTRY_VERIFY(app.isDirty());

        QSignalSpy applySpy(&app, &PhosphorControl::ApplicationController::applyAllComplete);
        QVERIFY(applySpy.isValid());
        app.applyAllAsync();
        QTRY_COMPARE(applySpy.count(), 1);
        const QList<QVariant> applyArgs = applySpy.takeFirst();
        QCOMPARE(applyArgs.at(0).toBool(), true);
        const QStringList applyErrors = applyArgs.at(1).toStringList();
        QVERIFY2(applyErrors.isEmpty(), qPrintable(applyErrors.join(QLatin1Char('\n'))));
        QTRY_VERIFY(!app.isApplying());
        QTRY_VERIFY(!app.isDirty());

        const std::expected<QJsonObject, QString> saved = readJsonFile(configPath);
        QVERIFY2(saved.has_value(), qPrintable(saved.has_value() ? QString() : saved.error()));
        const QJsonObject& savedConfig = *saved;

        // The Facet edit landed in config.json.
        const QJsonObject savedSnapping = savedConfig.value(QStringLiteral("Snapping")).toObject();
        const QJsonObject savedEffects = savedSnapping.value(QStringLiteral("Effects")).toObject();
        QVERIFY(savedEffects.contains(QStringLiteral("ShowOsd")));
        QCOMPARE(savedEffects.value(QStringLiteral("ShowOsd")).toBool(), false);

        // Omitted mode keys under Placement.EnabledModes and Scrolling.*
        // survived the save untouched.
        const QJsonObject savedPlacement = savedConfig.value(QStringLiteral("Placement")).toObject();
        const QJsonObject savedEnabledModes = savedPlacement.value(QStringLiteral("EnabledModes")).toObject();
        QVERIFY(savedEnabledModes.contains(QStringLiteral("scrolling")));
        QCOMPARE(savedEnabledModes.value(QStringLiteral("scrolling")).toBool(), false);
        QVERIFY(savedEnabledModes.contains(QStringLiteral("monocle")));
        QCOMPARE(savedEnabledModes.value(QStringLiteral("monocle")).toBool(), true);

        const QJsonObject savedScrolling = savedConfig.value(QStringLiteral("Scrolling")).toObject();
        QVERIFY(savedScrolling.contains(QStringLiteral("AlwaysCenterSingleColumn")));
        QCOMPARE(savedScrolling.value(QStringLiteral("AlwaysCenterSingleColumn")).toBool(), true);
        QVERIFY(savedScrolling.contains(QStringLiteral("DefaultColumnWidthValue")));
        QVERIFY(qFuzzyCompare(savedScrolling.value(QStringLiteral("DefaultColumnWidthValue")).toDouble(), 0.65));

        const QJsonObject savedScrollingBehavior = savedScrolling.value(QStringLiteral("Behavior")).toObject();
        QVERIFY(savedScrollingBehavior.contains(QStringLiteral("GroupSameAppAsTabs")));
        QCOMPARE(savedScrollingBehavior.value(QStringLiteral("GroupSameAppAsTabs")).toBool(), true);

        const QStringList finalOmittedWarnings =
            messages.warningsMentioning({QStringLiteral("placement-scrolling"), QStringLiteral("placement-monocle")});
        QVERIFY2(finalOmittedWarnings.isEmpty(), qPrintable(finalOmittedWarnings.join(QLatin1Char('\n'))));
    }

    /// ModuleHost discovers a mock fourth placement mode (`placement-monocle.so`)
    /// with real ABI metadata and accepts it through ABI vetting. Facet shows its
    /// page in the sidebar and its extension in `placement:general`'s
    /// `after:onScreenDisplay` slot. Both QML views instantiate with zero warnings.
    void fourthDynamicMode_discoversPassesAbiAndInstantiatesPageAndExtension()
    {
        QVERIFY(QDir().mkpath(QStringLiteral(P_MODULE_STAGING_DIR)));
        QTemporaryDir staging(QStringLiteral(P_MODULE_STAGING_DIR "/fourth-mode-XXXXXX"));
        QVERIFY(staging.isValid());

        const QString controlDir = staging.filePath(QStringLiteral("control"));
        QList<PluginSpec> stagedModules{
            {QStringLiteral("placement.so"), QStringLiteral(P_PLACEMENT_MODULE_PLUGIN)},
        };
#ifdef P_SNAPPING_MODULE_PLUGIN
        stagedModules.append({QStringLiteral("placement-snapping.so"), QStringLiteral(P_SNAPPING_MODULE_PLUGIN)});
#endif
#ifdef P_TILING_MODULE_PLUGIN
        stagedModules.append({QStringLiteral("placement-tiling.so"), QStringLiteral(P_TILING_MODULE_PLUGIN)});
#endif
#ifdef P_SCROLLING_MODULE_PLUGIN
        stagedModules.append({QStringLiteral("placement-scrolling.so"), QStringLiteral(P_SCROLLING_MODULE_PLUGIN)});
#endif
        stagedModules.append({QStringLiteral("placement-monocle.so"), QStringLiteral(P_MONOCLE_MODULE_PLUGIN)});
        QVERIFY(stageModules(controlDir, stagedModules));

        const QString xdgConfigHome = staging.filePath(QStringLiteral("xdg-config"));
        QVERIFY(QDir().mkpath(xdgConfigHome));
        const ScopedEnvVar configHomeGuard("XDG_CONFIG_HOME", xdgConfigHome.toUtf8());

        MessageCapture messages;

        PhosphorControl::ApplicationController controller;
        PhosphorControl::SearchController search(&controller);
        Facet::SettingsHost host(&controller);
        PhosphorControl::ModuleHost* modules = host.modules();
        modules->setSearchPaths({{controlDir, PhosphorRegistry::PluginOrigin::Development}});
        modules->setSentinelPath(staging.filePath(QStringLiteral("control-loading")));
        modules->setSearchController(&search);
        modules->setLiveReload(false);
        modules->setLocale(QLocale::c());
        modules->setPrimaryModule(QStringLiteral("placement"));
        modules->setPlaceholderPageSource(QUrl(QStringLiteral("qrc:/qt/qml/Phosphor/Settings/ModulePage.qml")));
        modules->start();

        // Real ABI vetting accepted every staged control module, including the
        // dynamically added placement-monocle plugin.
        QVERIFY2(modules->refusedModules().isEmpty(),
                 "No staged module (including placement-monocle) should be refused");
        QVERIFY2(modules->refusedExtensions().isEmpty(), "placement-monocle extension should resolve cleanly");

        const QStringList ids = modules->moduleIds();
        QVERIFY(ids.contains(QStringLiteral("placement")));
#ifdef P_SNAPPING_MODULE_PLUGIN
        QVERIFY(ids.contains(QStringLiteral("placement-snapping")));
#endif
#ifdef P_TILING_MODULE_PLUGIN
        QVERIFY(ids.contains(QStringLiteral("placement-tiling")));
#endif
#ifdef P_SCROLLING_MODULE_PLUGIN
        QVERIFY(ids.contains(QStringLiteral("placement-scrolling")));
#endif
        QVERIFY(ids.contains(QStringLiteral("placement-monocle")));

        // Metadata placed the 4th mode's group, page, and extension before
        // dlopen.
        QCOMPARE(modules->state(QStringLiteral("placement-monocle")),
                 PhosphorControl::ModuleHost::ModuleState::Available);
        QVERIFY(controller.registry()->hasPage(QStringLiteral("placement-monocle:monocle")));
        QVERIFY(controller.registry()->hasPage(QStringLiteral("placement-monocle:monocle-general")));
        QVERIFY(modules->extensionsOn(QStringLiteral("placement:general"))
                    .contains(QStringLiteral("placement-monocle:general-summary")));

        controller.registry()->setShowAdvanced(false);
        host.navigateTo(host.defaultStartAddress());

        Facet::WhatsNew whatsNew(modules, {}, staging.filePath(QStringLiteral("whatsnew-state")));

        QList<QQmlError> qmlWarnings;
        {
            QQmlApplicationEngine engine;
            engine.addImportPath(QStringLiteral(P_QML_IMPORT_DIR));
            QObject::connect(&engine, &QQmlEngine::warnings, &engine, [&qmlWarnings](const QList<QQmlError>& warnings) {
                qmlWarnings.append(warnings);
            });

            if (auto* theme =
                    engine.singletonInstance<QObject*>(QStringLiteral("Phosphor.Design"), QStringLiteral("Theme"))) {
                theme->setProperty("scheme", QStringLiteral("system"));
                theme->setProperty("material", QStringLiteral("solid"));
            }

            auto* localizedContext = new Facet::ShellLocalizedContext(&engine);
            engine.rootContext()->setContextObject(localizedContext);
            engine.rootContext()->setContextProperty(QStringLiteral("searchController"), &search);
            engine.setInitialProperties({
                {QStringLiteral("controller"), QVariant::fromValue<QObject*>(&controller)},
                {QStringLiteral("host"), QVariant::fromValue<QObject*>(&host)},
                {QStringLiteral("whatsNew"), QVariant::fromValue<QObject*>(&whatsNew)},
            });
            engine.loadFromModule(QStringLiteral("org.phosphor.facet"), QStringLiteral("Main"));
            QVERIFY2(!engine.rootObjects().isEmpty(), qPrintable(formatWarnings(qmlWarnings)));

            auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
            QVERIFY(window != nullptr);
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QVERIFY(waitForIdle(engine));

            // 1. Dynamic 4th mode appears in Facet's sidebar in both Simple
            // and Advanced modes.
            QObject* sidebar = window->property("sidebar").value<QObject*>();
            QVERIFY(sidebar != nullptr);

            QTRY_VERIFY(navModelContainsId(sidebar->property("navModel").toList(),
                                           QStringLiteral("placement-monocle:monocle-general")));

            controller.registry()->setShowAdvanced(true);
            QTRY_COMPARE(sidebar->property("flattenTree").toBool(), false);
            QTRY_VERIFY(navModelContainsId(sidebar->property("navModel").toList(),
                                           QStringLiteral("placement-monocle:monocle-general")));

            controller.registry()->setShowAdvanced(false);
            QTRY_COMPARE(sidebar->property("flattenTree").toBool(), true);

            // 2. Navigating to the 4th mode's settings page loads the plugin
            // dynamically and instantiates its QML page cleanly.
            host.navigateTo(QStringLiteral("placement-monocle:monocle-general"));
            QCOMPARE(controller.currentPageId(), QStringLiteral("placement-monocle:monocle-general"));
            QCOMPARE(modules->state(QStringLiteral("placement-monocle")),
                     PhosphorControl::ModuleHost::ModuleState::Loaded);
            QVERIFY(controller.pageToggle(QStringLiteral("placement-monocle:monocle")) != nullptr);

            QPointer<QQuickItem> monoclePage;
            QTRY_VERIFY((monoclePage = findQuickItem(window->contentItem(), QStringLiteral("monocle-general-page")))
                        != nullptr);
            QVERIFY(waitForIdle(engine));
            QVERIFY(monoclePage != nullptr);
            QVERIFY(monoclePage->isVisible());

            QQuickItem* monoclePageLabel = findQuickItem(monoclePage, QStringLiteral("monocle-general-page-label"));
            QVERIFY(monoclePageLabel != nullptr);
            QCOMPARE(monoclePageLabel->property("text").toString(), QStringLiteral("Monocle mode settings"));

            // 3. Navigating to core placement:general populates its
            // after:onScreenDisplay ExtensionSlotModel and renders the 4th
            // mode's extension frame and QML without errors.
            host.navigateTo(QStringLiteral("placement:general"));
            QCOMPARE(controller.currentPageId(), QStringLiteral("placement:general"));
            QCOMPARE(modules->state(QStringLiteral("placement")), PhosphorControl::ModuleHost::ModuleState::Loaded);

            PhosphorControl::ExtensionSlotModel afterOsdModel;
            afterOsdModel.setSettingsApp(&controller);
            afterOsdModel.setPageId(QStringLiteral("placement:general"));
            afterOsdModel.setSlotId(QStringLiteral("after:onScreenDisplay"));
            QCOMPARE(afterOsdModel.count(), 1);
            QCOMPARE(afterOsdModel.indexOfExtension(QStringLiteral("placement-monocle:general-summary")), 0);
            const QModelIndex extIdx = afterOsdModel.index(0, 0);
            QCOMPARE(afterOsdModel.data(extIdx, PhosphorControl::ExtensionSlotModel::ModuleIdRole).toString(),
                     QStringLiteral("placement-monocle"));
            QCOMPARE(afterOsdModel.data(extIdx, PhosphorControl::ExtensionSlotModel::ModuleNameRole).toString(),
                     QStringLiteral("Monocle"));
            QCOMPARE(afterOsdModel.data(extIdx, PhosphorControl::ExtensionSlotModel::FailedRole).toBool(), false);
            QVERIFY(afterOsdModel.data(extIdx, PhosphorControl::ExtensionSlotModel::DomainRole).value<QObject*>()
                    != nullptr);

            QPointer<QQuickItem> extFrame;
            QTRY_VERIFY((extFrame = findQuickItem(window->contentItem(),
                                                  QStringLiteral("module-extension:placement-monocle:general-summary")))
                        != nullptr);
            QVERIFY(waitForIdle(engine));
            QVERIFY(extFrame != nullptr);
            QVERIFY(extFrame->isVisible());

            QQuickItem* extCaption = findQuickItem(extFrame, QStringLiteral("module-extension-caption"));
            QVERIFY(extCaption != nullptr);
            QVERIFY(extCaption->property("text").toString().contains(QStringLiteral("Monocle")));

            QQuickItem* extError = findQuickItem(extFrame, QStringLiteral("module-extension-error"));
            QVERIFY(extError == nullptr || !extError->isVisible());

            QQuickItem* extContent = nullptr;
            QTRY_VERIFY((extContent = findQuickItem(extFrame, QStringLiteral("monocle-general-summary-extension")))
                        != nullptr);
            QVERIFY(extContent->isVisible());

            QQuickItem* extLabel = findQuickItem(extContent, QStringLiteral("monocle-general-summary-label"));
            QVERIFY(extLabel != nullptr);
            QCOMPARE(extLabel->property("text").toString(), QStringLiteral("Monocle placement extension"));

            // 4. Global search indexes both the dynamic 4th mode's page and
            // its extension entry on placement:general.
            search.setLimit(-1);
            search.setQuery(QStringLiteral("monocle"));
            const QVariantList hits = search.results();
            bool sawPageHit = false;
            bool sawExtensionHit = false;
            for (const QVariant& itemVar : hits) {
                const QVariantMap hit = itemVar.toMap();
                const QString pageId = hit.value(QStringLiteral("pageId")).toString();
                const QString address = hit.value(QStringLiteral("address")).toString();
                if (pageId == QLatin1String("placement-monocle:monocle-general")) {
                    sawPageHit = true;
                }
                if (pageId == QLatin1String("placement:general")
                    && address.contains(QStringLiteral("placement-monocle:monocleSummary"))) {
                    sawExtensionHit = true;
                }
            }
            QVERIFY2(sawPageHit, "Expected search hit for placement-monocle:monocle-general");
            QVERIFY2(sawExtensionHit, "Expected search hit for placement-monocle extension on placement:general");

            window->close();
            QCoreApplication::processEvents();
        }
        QCoreApplication::processEvents();

        QVERIFY2(qmlWarnings.isEmpty(), qPrintable(formatWarnings(qmlWarnings)));
        const QStringList capturedQmlWarnings = messages.qmlWarnings();
        QVERIFY2(capturedQmlWarnings.isEmpty(), qPrintable(capturedQmlWarnings.join(QLatin1Char('\n'))));
        const QStringList monocleWarnings = messages.warningsMentioning({QStringLiteral("placement-monocle")});
        QVERIFY2(monocleWarnings.isEmpty(), qPrintable(monocleWarnings.join(QLatin1Char('\n'))));
    }
};

int main(int argc, char* argv[])
{
    PhosphorPaths::setAppDirectoryName(QStringLiteral("facet"));
    PhosphorPaths::applyQmlRuntimeFixes();
    QApplication app(argc, argv);
    Facet::SettingsHost::setUpStyle();

    PhosphorAnimation::CurveRegistry curveRegistry;
    PhosphorAnimation::PhosphorProfileRegistry profileRegistry;
    PhosphorAnimation::CurveLoader curveLoader(curveRegistry);
    curveLoader.loadLibraryBuiltins();
    PhosphorAnimation::ProfileLoader profileLoader(profileRegistry, curveRegistry);
    profileLoader.loadLibraryBuiltins();
    PhosphorAnimation::QtQuickClockManager clockManager;
    PhosphorAnimation::PhosphorCurve::setDefaultRegistry(&curveRegistry);
    PhosphorAnimation::PhosphorProfileRegistry::setDefaultRegistry(&profileRegistry);
    PhosphorAnimation::QtQuickClockManager::setDefaultManager(&clockManager);
    const auto unpublishAnimationDefaults = qScopeGuard([] {
        PhosphorAnimation::PhosphorCurve::setDefaultRegistry(nullptr);
        PhosphorAnimation::PhosphorProfileRegistry::setDefaultRegistry(nullptr);
        PhosphorAnimation::QtQuickClockManager::setDefaultManager(nullptr);
    });

    TestPlacementModePlugins tc;
    return QTest::qExec(&tc, argc, argv);
}

#include "test_placement_mode_plugins.moc"
