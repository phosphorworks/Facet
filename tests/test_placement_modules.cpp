// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_placement_modules.cpp
 * @brief Coexistence and isolation smoke tests for the split placement control
 *        modules (`placement.so`, `placement-snapping.so`,
 *        `placement-tiling.so`, `placement-scrolling.so`) hosted by Facet.
 */

#include <settingshost.h>

#include <PhosphorControl/ApplicationController.h>
#include <PhosphorControl/ConfigPageController.h>
#include <PhosphorControl/ModuleHost.h>
#include <PhosphorControl/ModuleMetadata.h>
#include <PhosphorControl/PageController.h>
#include <PhosphorControl/PageRegistry.h>
#include <PhosphorControl/PageToggle.h>
#include <PhosphorControl/SearchController.h>
#include <PhosphorRegistry/PluginCatalog.h>

#include <QDir>
#include <QFile>
#include <QFileDevice>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMap>
#include <QPair>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QTest>
#include <QVariant>
#include <QVariantMap>

#include <functional>
#include <utility>
#include <unistd.h>

#ifndef P_PLACEMENT_MODULE_PLUGIN
#error "P_PLACEMENT_MODULE_PLUGIN must be defined by tests/CMakeLists.txt"
#endif
#ifndef P_SNAPPING_MODULE_PLUGIN
#error "P_SNAPPING_MODULE_PLUGIN must be defined by tests/CMakeLists.txt"
#endif
#ifndef P_PLACEMENT_METADATA_JSON
#error "P_PLACEMENT_METADATA_JSON must be defined by tests/CMakeLists.txt"
#endif
#ifndef P_SNAPPING_METADATA_JSON
#error "P_SNAPPING_METADATA_JSON must be defined by tests/CMakeLists.txt"
#endif
#ifndef P_MODULE_STAGING_DIR
#error "P_MODULE_STAGING_DIR must be defined by tests/CMakeLists.txt"
#endif

namespace {

struct PluginSpec
{
    QString fileName;
    QString sourcePath;
};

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

/// The groups that the sidebar shows two times in advanced mode: the group of a mode module, and the group with the
/// old pages of `placement`. Step 9 of phosphorworks/workspace#57, the page "Window behavior", takes the old pages.
/// Then the double is gone, this test fails, and the mode must leave the list.
QStringList knownDoubles(const QStringList& modes)
{
    QStringList doubles;
    for (const QString& mode : modes) {
        doubles.append(QStringLiteral("placement-%1:%1 and placement:%1").arg(mode));
    }
    doubles.sort();
    return doubles;
}

/// No page id is there two times. In advanced mode, exactly the siblings in @p advancedDoubles have the same title.
void assertZeroRegistryDuplicates(PhosphorControl::PageRegistry* registry, const QStringList& advancedDoubles = {})
{
    QVERIFY(registry != nullptr);

    QSet<QString> allIds;
    for (const PhosphorControl::PageRegistry::Entry& entry : registry->allPagesRef()) {
        QVERIFY2(!entry.id.isEmpty(), "Registered page id must not be empty");
        QVERIFY2(!allIds.contains(entry.id), qPrintable(QStringLiteral("Duplicate page id: %1").arg(entry.id)));
        allIds.insert(entry.id);
    }

    // Verify zero duplicate sidebar ids or sibling titles in both simple and
    // advanced modes.
    for (const bool advanced : {false, true}) {
        registry->setShowAdvanced(advanced);
        QSet<QString> seenSidebarIds;
        QMap<QPair<QString, QString>, QStringList> siblingIds;
        QString walkError;

        std::function<void(const QString&, const QList<PhosphorControl::PageRegistry::Entry>&)> walk =
            [&](const QString& parentId, const QList<PhosphorControl::PageRegistry::Entry>& entries) {
                for (const PhosphorControl::PageRegistry::Entry& entry : entries) {
                    if (!walkError.isEmpty()) {
                        return;
                    }
                    if (seenSidebarIds.contains(entry.id)) {
                        walkError =
                            QStringLiteral("Duplicate sidebar page id %1 (advanced=%2)").arg(entry.id).arg(advanced);
                        return;
                    }
                    seenSidebarIds.insert(entry.id);

                    siblingIds[{parentId, entry.title}].append(entry.id);

                    walk(entry.id, registry->visibleChildPages(entry.id));
                }
            };

        walk(QString(), registry->visibleChildPages(QString()));
        QVERIFY2(walkError.isEmpty(), qPrintable(walkError));
        QStringList doubles;
        for (const QStringList& ids : std::as_const(siblingIds)) {
            if (ids.size() > 1) {
                doubles.append(ids.join(QStringLiteral(" and ")));
            }
        }
        doubles.sort();
        QCOMPARE(doubles, advanced ? advancedDoubles : QStringList());
        QVERIFY2(!seenSidebarIds.isEmpty(),
                 qPrintable(QStringLiteral("Expected visible sidebar pages (advanced=%1)").arg(advanced)));
    }
}

void assertZeroSearchDuplicates(PhosphorControl::SearchController& search, const QStringList& queries,
                                const QStringList& forbiddenPages)
{
    search.setLimit(-1);
    for (const QString& query : queries) {
        search.setQuery(query);
        const QVariantList results = search.results();
        QVERIFY2(!results.isEmpty(), qPrintable(QStringLiteral("Expected search hits for query '%1'").arg(query)));
        QSet<QString> seenResults;
        for (const QVariant& item : results) {
            const QVariantMap map = item.toMap();
            const QString pageId = map.value(QStringLiteral("pageId")).toString();
            const QString address = map.value(QStringLiteral("address")).toString();
            const QString title = map.value(QStringLiteral("title")).toString();
            const int kind = map.value(QStringLiteral("kind")).toInt();

            QVERIFY2(!forbiddenPages.contains(pageId),
                     qPrintable(QStringLiteral("Search query '%1' returned forbidden page '%2'").arg(query, pageId)));

            const QString key = QStringLiteral("%1|%2|%3").arg(kind).arg(address, title);
            QVERIFY2(!seenResults.contains(key),
                     qPrintable(QStringLiteral("Duplicate search result for query '%1': %2").arg(query, key)));
            seenResults.insert(key);
        }
    }
}

void assertZeroDuplicateModeToggles(PhosphorControl::ApplicationController& app)
{
    QSet<QString> toggleNames;
    for (const PhosphorControl::PageRegistry::Entry& entry : app.registry()->allPagesRef()) {
        PhosphorControl::PageToggle* toggle = app.pageToggle(entry.id);
        if (toggle == nullptr) {
            continue;
        }
        const QString name = toggle->accessibleName();
        QVERIFY2(!name.isEmpty(), qPrintable(QStringLiteral("Empty toggle accessibleName on %1").arg(entry.id)));
        QVERIFY2(!toggleNames.contains(name),
                 qPrintable(QStringLiteral("Duplicate mode toggle '%1' on page %2").arg(name, entry.id)));
        toggleNames.insert(name);
    }
}

} // namespace

class TestPlacementModules : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    /// Generated metadata JSON for the present placement control modules parses
    /// cleanly with zero errors or warnings.
    void metadata_allPresentPlacementModulesParseCleanly()
    {
        struct MetadataCase
        {
            QString expectedId;
            QString path;
        };
        const QList<MetadataCase> cases{
            {QStringLiteral("placement"), QStringLiteral(P_PLACEMENT_METADATA_JSON)},
            {QStringLiteral("placement-snapping"), QStringLiteral(P_SNAPPING_METADATA_JSON)},
#ifdef P_TILING_METADATA_JSON
            {QStringLiteral("placement-tiling"), QStringLiteral(P_TILING_METADATA_JSON)},
#endif
#ifdef P_SCROLLING_METADATA_JSON
            {QStringLiteral("placement-scrolling"), QStringLiteral(P_SCROLLING_METADATA_JSON)},
#endif
        };
        for (const MetadataCase& entry : cases) {
            QFile file(entry.path);
            QVERIFY2(file.open(QIODevice::ReadOnly), qPrintable(entry.path));
            QJsonParseError parseError;
            const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
            QCOMPARE(parseError.error, QJsonParseError::NoError);
            QVERIFY(doc.isObject());

            QStringList errors;
            QStringList warnings;
            const PhosphorControl::ModuleMetadata metadata =
                PhosphorControl::ModuleMetadata::parse(doc.object(), QLocale::c(), &errors, &warnings);
            QVERIFY2(errors.isEmpty(), qPrintable(errors.join(QLatin1Char('\n'))));
            QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join(QLatin1Char('\n'))));
            QCOMPARE(metadata.id, entry.expectedId);
            QVERIFY(!metadata.pages.isEmpty());
        }
    }

    /// All present placement modules load together cleanly with zero duplicate
    /// page IDs, zero duplicate sidebar/search entries, and zero duplicate
    /// mode toggles.
    void coexistence_allPresentModulesLoadWithZeroDuplicates()
    {
        QVERIFY(QDir().mkpath(QStringLiteral(P_MODULE_STAGING_DIR)));
        QTemporaryDir staging(QStringLiteral(P_MODULE_STAGING_DIR "/all-present-XXXXXX"));
        QVERIFY(staging.isValid());
        const QString controlDir = staging.filePath(QStringLiteral("control"));
        const QList<PluginSpec> stagedModules{
            {QStringLiteral("placement.so"), QStringLiteral(P_PLACEMENT_MODULE_PLUGIN)},
            {QStringLiteral("placement-snapping.so"), QStringLiteral(P_SNAPPING_MODULE_PLUGIN)},
#ifdef P_TILING_MODULE_PLUGIN
            {QStringLiteral("placement-tiling.so"), QStringLiteral(P_TILING_MODULE_PLUGIN)},
#endif
#ifdef P_SCROLLING_MODULE_PLUGIN
            {QStringLiteral("placement-scrolling.so"), QStringLiteral(P_SCROLLING_MODULE_PLUGIN)},
#endif
        };
        QVERIFY(stageModules(controlDir, stagedModules));

        PhosphorControl::ApplicationController app;
        PhosphorControl::SearchController search(&app);
        Facet::SettingsHost host(&app);
        PhosphorControl::ModuleHost* modules = host.modules();
        modules->setSearchPaths({{controlDir, PhosphorRegistry::PluginOrigin::Development}});
        modules->setSentinelPath(staging.filePath(QStringLiteral("control-loading")));
        modules->setConfigRedirect(staging.filePath(QStringLiteral("config")));
        modules->setSearchController(&search);
        modules->setLiveReload(false);
        modules->setLocale(QLocale::c());
        modules->setPrimaryModule(QStringLiteral("placement"));
        modules->start();

        QVERIFY2(modules->refusedModules().isEmpty(), "No staged placement module should be refused");
        const QStringList ids = modules->moduleIds();
        QVERIFY(ids.contains(QStringLiteral("placement")));
        QVERIFY(ids.contains(QStringLiteral("placement-snapping")));
#ifdef P_TILING_MODULE_PLUGIN
        QVERIFY(ids.contains(QStringLiteral("placement-tiling")));
#else
        QVERIFY(!ids.contains(QStringLiteral("placement-tiling")));
#endif
#ifdef P_SCROLLING_MODULE_PLUGIN
        QVERIFY(ids.contains(QStringLiteral("placement-scrolling")));
#else
        QVERIFY(!ids.contains(QStringLiteral("placement-scrolling")));
#endif

        for (const QString& id : ids) {
            QString error;
            QVERIFY2(modules->loadModule(id, &error),
                     qPrintable(QStringLiteral("Module %1 failed to load: %2").arg(id, error)));
        }

        // Standalone mode pages are registered and bound.
        const QStringList standalonePages{
            QStringLiteral("placement-snapping:snapping-general"),
            QStringLiteral("placement-snapping:snapping-layouts"),
#ifdef P_TILING_MODULE_PLUGIN
            QStringLiteral("placement-tiling:tiling-general"),
            QStringLiteral("placement-tiling:tiling-algorithms"),
#endif
#ifdef P_SCROLLING_MODULE_PLUGIN
            QStringLiteral("placement-scrolling:scrolling-general"),
            QStringLiteral("placement-scrolling:scrolling-columns"),
            QStringLiteral("placement-scrolling:scrolling-templates"),
            QStringLiteral("placement-scrolling:scrolling-tabs"),
#endif
        };
        for (const QString& pageId : standalonePages) {
            QVERIFY2(app.registry()->hasPage(pageId), qPrintable(QStringLiteral("Missing page %1").arg(pageId)));
            QVERIFY2(app.registry()->controller(pageId) != nullptr,
                     qPrintable(QStringLiteral("Null controller for %1").arg(pageId)));
        }

        // Superseded legacy mode pages in placement.so are omitted.
        const QStringList supersededPages{
            QStringLiteral("placement:snapping-simple"),     QStringLiteral("placement:snapping-layouts"),
#ifdef P_TILING_MODULE_PLUGIN
            QStringLiteral("placement:tiling-simple"),       QStringLiteral("placement:tiling-algorithm"),
            QStringLiteral("placement:tiling-library"),
#endif
#ifdef P_SCROLLING_MODULE_PLUGIN
            QStringLiteral("placement:scrolling-simple"),    QStringLiteral("placement:scrolling-columns"),
            QStringLiteral("placement:scrolling-templates"), QStringLiteral("placement:scrolling-tabs"),
#endif
        };
        const QStringList omitted = modules->omittedPages(QStringLiteral("placement"));
        for (const QString& pageId : supersededPages) {
            QVERIFY2(omitted.contains(pageId), qPrintable(QStringLiteral("Expected %1 to be omitted").arg(pageId)));
            const PhosphorControl::PageRegistry::Entry entry = app.registry()->entry(pageId);
            QVERIFY2(!entry.id.isEmpty() && entry.isHidden,
                     qPrintable(QStringLiteral("Superseded page %1 must be hidden").arg(pageId)));
            QVERIFY2(!app.registry()->allowedInMode(pageId, false) && !app.registry()->allowedInMode(pageId, true),
                     qPrintable(QStringLiteral("Superseded page %1 must not be allowed in any mode").arg(pageId)));
            QCOMPARE(qobject_cast<PhosphorControl::ConfigPageController*>(app.registry()->controller(pageId)), nullptr);
        }

        // Standalone modules exclusively own their mode toggles.
        QVERIFY(app.pageToggle(QStringLiteral("placement-snapping:snapping")) != nullptr);
        QCOMPARE(app.pageToggle(QStringLiteral("placement:snapping")), nullptr);
#ifdef P_TILING_MODULE_PLUGIN
        QVERIFY(app.pageToggle(QStringLiteral("placement-tiling:tiling")) != nullptr);
        QCOMPARE(app.pageToggle(QStringLiteral("placement:tiling")), nullptr);
#else
        QCOMPARE(app.pageToggle(QStringLiteral("placement-tiling:tiling")), nullptr);
#endif
#ifdef P_SCROLLING_MODULE_PLUGIN
        QVERIFY(app.pageToggle(QStringLiteral("placement-scrolling:scrolling")) != nullptr);
        QCOMPARE(app.pageToggle(QStringLiteral("placement:scrolling")), nullptr);
#else
        QCOMPARE(app.pageToggle(QStringLiteral("placement-scrolling:scrolling")), nullptr);
#endif

        QStringList doubleModes{QStringLiteral("snapping")};
#ifdef P_TILING_MODULE_PLUGIN
        doubleModes.append(QStringLiteral("tiling"));
#endif
#ifdef P_SCROLLING_MODULE_PLUGIN
        doubleModes.append(QStringLiteral("scrolling"));
#endif
        assertZeroRegistryDuplicates(app.registry(), knownDoubles(doubleModes));
        assertZeroDuplicateModeToggles(app);
        assertZeroSearchDuplicates(search,
                                   {QStringLiteral("snapping"), QStringLiteral("tiling"), QStringLiteral("scrolling"),
                                    QStringLiteral("layout"), QStringLiteral("algorithm"), QStringLiteral("template"),
                                    QStringLiteral("column"), QStringLiteral("tab"), QStringLiteral("gap")},
                                   supersededPages);
    }

    /// Removing one standalone mode plugin (`placement-scrolling.so`) from a
    /// staged module directory loads the remaining modules cleanly without
    /// errors and omits the missing module's pages.
    void isolation_removingOneModePluginLoadsCleanlyAndHidesMissingMode()
    {
        QVERIFY(QDir().mkpath(QStringLiteral(P_MODULE_STAGING_DIR)));

        // Case 1: placement.so + placement-snapping.so (+ placement-tiling.so
        // when present), without placement-scrolling.so.
        {
            QTemporaryDir staging(QStringLiteral(P_MODULE_STAGING_DIR "/without-scrolling-XXXXXX"));
            QVERIFY(staging.isValid());
            const QString controlDir = staging.filePath(QStringLiteral("control"));
            const QList<PluginSpec> stagedModules{
                {QStringLiteral("placement.so"), QStringLiteral(P_PLACEMENT_MODULE_PLUGIN)},
                {QStringLiteral("placement-snapping.so"), QStringLiteral(P_SNAPPING_MODULE_PLUGIN)},
#ifdef P_TILING_MODULE_PLUGIN
                {QStringLiteral("placement-tiling.so"), QStringLiteral(P_TILING_MODULE_PLUGIN)},
#endif
            };
            QVERIFY(stageModules(controlDir, stagedModules));

            PhosphorControl::ApplicationController app;
            PhosphorControl::SearchController search(&app);
            Facet::SettingsHost host(&app);
            PhosphorControl::ModuleHost* modules = host.modules();
            modules->setSearchPaths({{controlDir, PhosphorRegistry::PluginOrigin::Development}});
            modules->setSentinelPath(staging.filePath(QStringLiteral("control-loading")));
            modules->setConfigRedirect(staging.filePath(QStringLiteral("config")));
            modules->setSearchController(&search);
            modules->setLiveReload(false);
            modules->setLocale(QLocale::c());
            modules->setPrimaryModule(QStringLiteral("placement"));
            modules->start();

            QVERIFY(modules->refusedModules().isEmpty());
            const QStringList ids = modules->moduleIds();
            QVERIFY(ids.contains(QStringLiteral("placement")));
            QVERIFY(ids.contains(QStringLiteral("placement-snapping")));
#ifdef P_TILING_MODULE_PLUGIN
            QVERIFY(ids.contains(QStringLiteral("placement-tiling")));
#else
            QVERIFY(!ids.contains(QStringLiteral("placement-tiling")));
#endif
            QVERIFY(!ids.contains(QStringLiteral("placement-scrolling")));

            for (const QString& id : ids) {
                QString error;
                QVERIFY2(modules->loadModule(id, &error),
                         qPrintable(QStringLiteral("Module %1 failed to load: %2").arg(id, error)));
            }

            // Missing standalone modules register no pages and no toggle.
            for (const PhosphorControl::PageRegistry::Entry& entry : app.registry()->allPagesRef()) {
                QVERIFY2(!entry.id.startsWith(QStringLiteral("placement-scrolling:")),
                         qPrintable(QStringLiteral("Unexpected missing-module page %1").arg(entry.id)));
#ifndef P_TILING_MODULE_PLUGIN
                QVERIFY2(!entry.id.startsWith(QStringLiteral("placement-tiling:")),
                         qPrintable(QStringLiteral("Unexpected missing-module page %1").arg(entry.id)));
#endif
            }
            QCOMPARE(app.pageToggle(QStringLiteral("placement-scrolling:scrolling")), nullptr);
#ifndef P_TILING_MODULE_PLUGIN
            QCOMPARE(app.pageToggle(QStringLiteral("placement-tiling:tiling")), nullptr);
#endif

            // Present standalone modules keep exclusive ownership of their toggles.
            QVERIFY(app.pageToggle(QStringLiteral("placement-snapping:snapping")) != nullptr);
            QCOMPARE(app.pageToggle(QStringLiteral("placement:snapping")), nullptr);
#ifdef P_TILING_MODULE_PLUGIN
            QVERIFY(app.pageToggle(QStringLiteral("placement-tiling:tiling")) != nullptr);
            QCOMPARE(app.pageToggle(QStringLiteral("placement:tiling")), nullptr);
#endif

            QStringList doubleModes{QStringLiteral("snapping")};
#ifdef P_TILING_MODULE_PLUGIN
            doubleModes.append(QStringLiteral("tiling"));
#endif
            assertZeroRegistryDuplicates(app.registry(), knownDoubles(doubleModes));
            assertZeroDuplicateModeToggles(app);
            QStringList forbiddenPages{
                QStringLiteral("placement:snapping-simple"),
                QStringLiteral("placement:snapping-layouts"),
#ifdef P_TILING_MODULE_PLUGIN
                QStringLiteral("placement:tiling-simple"),
                QStringLiteral("placement:tiling-algorithm"),
                QStringLiteral("placement:tiling-library"),
#else
                QStringLiteral("placement-tiling:tiling-general"),
                QStringLiteral("placement-tiling:tiling-algorithms"),
#endif
                QStringLiteral("placement-scrolling:scrolling-general"),
                QStringLiteral("placement-scrolling:scrolling-columns"),
                QStringLiteral("placement-scrolling:scrolling-templates"),
                QStringLiteral("placement-scrolling:scrolling-tabs"),
            };
            assertZeroSearchDuplicates(search,
                                       {QStringLiteral("snapping"), QStringLiteral("tiling"),
                                        QStringLiteral("scrolling"), QStringLiteral("layout")},
                                       forbiddenPages);
        }

        // Case 2: Standalone mode plugins without placement-scrolling.so (and
        // without legacy placement.so): missing mode pages vanish completely.
        {
            QTemporaryDir staging(QStringLiteral(P_MODULE_STAGING_DIR "/standalone-two-modes-XXXXXX"));
            QVERIFY(staging.isValid());
            const QString controlDir = staging.filePath(QStringLiteral("control"));
            const QList<PluginSpec> stagedModules{
                {QStringLiteral("placement-snapping.so"), QStringLiteral(P_SNAPPING_MODULE_PLUGIN)},
#ifdef P_TILING_MODULE_PLUGIN
                {QStringLiteral("placement-tiling.so"), QStringLiteral(P_TILING_MODULE_PLUGIN)},
#endif
            };
            QVERIFY(stageModules(controlDir, stagedModules));

            PhosphorControl::ApplicationController app;
            PhosphorControl::SearchController search(&app);
            Facet::SettingsHost host(&app);
            PhosphorControl::ModuleHost* modules = host.modules();
            modules->setSearchPaths({{controlDir, PhosphorRegistry::PluginOrigin::Development}});
            modules->setSentinelPath(staging.filePath(QStringLiteral("control-loading")));
            modules->setConfigRedirect(staging.filePath(QStringLiteral("config")));
            modules->setSearchController(&search);
            modules->setLiveReload(false);
            modules->setLocale(QLocale::c());
            modules->start();

            QVERIFY(modules->refusedModules().isEmpty());
            const QStringList ids = modules->moduleIds();
            QVERIFY(ids.contains(QStringLiteral("placement-snapping")));
#ifdef P_TILING_MODULE_PLUGIN
            QVERIFY(ids.contains(QStringLiteral("placement-tiling")));
#else
            QVERIFY(!ids.contains(QStringLiteral("placement-tiling")));
#endif
            QVERIFY(!ids.contains(QStringLiteral("placement-scrolling")));

            for (const QString& id : ids) {
                QString error;
                QVERIFY2(modules->loadModule(id, &error),
                         qPrintable(QStringLiteral("Module %1 failed to load: %2").arg(id, error)));
            }

            QVERIFY(app.registry()->hasPage(QStringLiteral("placement-snapping:snapping-general")));
#ifdef P_TILING_MODULE_PLUGIN
            QVERIFY(app.registry()->hasPage(QStringLiteral("placement-tiling:tiling-general")));
#endif
            for (const PhosphorControl::PageRegistry::Entry& entry : app.registry()->allPagesRef()) {
                QVERIFY2(!entry.id.contains(QStringLiteral("scrolling")),
                         qPrintable(QStringLiteral("Unexpected scrolling page %1").arg(entry.id)));
#ifndef P_TILING_MODULE_PLUGIN
                QVERIFY2(!entry.id.contains(QStringLiteral("tiling")),
                         qPrintable(QStringLiteral("Unexpected tiling page %1").arg(entry.id)));
#endif
            }

            assertZeroRegistryDuplicates(app.registry());
            assertZeroDuplicateModeToggles(app);
            QStringList searchQueries{QStringLiteral("snapping")};
#ifdef P_TILING_MODULE_PLUGIN
            searchQueries.append(QStringLiteral("tiling"));
#endif
            assertZeroSearchDuplicates(search, searchQueries, {});
            search.setLimit(-1);
            search.setQuery(QStringLiteral("scrolling"));
            QVERIFY(search.results().isEmpty());
#ifndef P_TILING_MODULE_PLUGIN
            search.setQuery(QStringLiteral("tiling"));
            QVERIFY(search.results().isEmpty());
#endif
        }
    }
};

QTEST_MAIN(TestPlacementModules)
#include "test_placement_modules.moc"
