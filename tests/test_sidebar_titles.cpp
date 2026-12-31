// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_sidebar_titles.cpp
 * @brief Verifies that multiple modules registering `<module>:about` pages
 *        render distinct, unambiguous sidebar rows under "Apps" in both
 *        Simple (flattened) and Advanced (tree) modes in Main.qml.
 */

#include "app/shellqmli18n.h"
#include "appstate/whatsnewhistory.h"

#include <settingshost.h>

#include <PhosphorControl/ApplicationController.h>
#include <PhosphorControl/ModuleHost.h>
#include <PhosphorControl/PageController.h>
#include <PhosphorControl/PageRegistry.h>
#include <PhosphorControl/SearchController.h>
#include <PhosphorPaths/QmlRuntime.h>
#include <PhosphorRegistry/PluginCatalog.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QLocale>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlError>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSet>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <memory>

#include <unistd.h>

using namespace Facet;

namespace {

QString stagedTestModulePluginDir()
{
    static std::unique_ptr<QTemporaryDir> staging;
    static const QString dir = [] {
        if (!QDir().mkpath(QStringLiteral(P_MODULE_STAGING_DIR))) {
            return QString();
        }
        staging =
            std::make_unique<QTemporaryDir>(QStringLiteral(P_MODULE_STAGING_DIR "/sidebar-titles-plugins-XXXXXX"));
        if (!staging->isValid()) {
            return QString();
        }
        const QString controlDir = staging->filePath(QStringLiteral("control"));
        if (!QDir().mkpath(controlDir)) {
            return QString();
        }
        const QString target = controlDir + QStringLiteral("/testapp.so");
        const QString source = QStringLiteral(P_TEST_MODULE_PLUGIN);
        if (::link(QFile::encodeName(source).constData(), QFile::encodeName(target).constData()) != 0
            && !QFile::copy(source, target)) {
            return QString();
        }
        const QFileDevice::Permissions mode = QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner
            | QFileDevice::ReadGroup | QFileDevice::ExeGroup | QFileDevice::ReadOther | QFileDevice::ExeOther;
        QFile::setPermissions(controlDir, mode);
        QFile::setPermissions(target, mode);
        return controlDir;
    }();
    return dir;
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

class StubPageController final : public PhosphorControl::PageController
{
public:
    using PhosphorControl::PageController::PageController;

    bool isDirty() const override
    {
        return false;
    }

    void apply() override
    {
    }

    void discard() override
    {
    }
};

void registerEntry(PhosphorControl::ApplicationController& controller, const QString& id, const QString& parentId,
                   const QString& title, const QUrl& qmlSource, bool isCollapsible)
{
    auto* pageController = new StubPageController(id, &controller);
    PhosphorControl::PageRegistry::Entry entry;
    entry.id = id;
    entry.parentId = parentId;
    entry.title = title;
    entry.iconSource = QStringLiteral("help-about");
    entry.qmlSource = qmlSource;
    entry.controller = pageController;
    entry.isCollapsible = isCollapsible;
    QVERIFY2(controller.registry()->registerPage(std::move(entry)), qPrintable(id));
}

QVariantList entriesUnderHeading(const QVariantList& navModel, const QString& headingText)
{
    QVariantList result;
    bool inSection = false;
    for (const QVariant& itemVar : navModel) {
        const QVariantMap item = itemVar.toMap();
        if (item.value(QStringLiteral("heading")).toBool()) {
            if (inSection) {
                break;
            }
            if (item.value(QStringLiteral("text")).toString() == headingText) {
                inSection = true;
            }
            continue;
        }
        if (inSection && !item.value(QStringLiteral("divider")).toBool()) {
            result.append(item);
        }
    }
    return result;
}

QVariantMap findEntryById(const QVariantList& entries, const QString& id)
{
    for (const QVariant& itemVar : entries) {
        const QVariantMap item = itemVar.toMap();
        if (item.value(QStringLiteral("id")).toString() == id) {
            return item;
        }
    }
    return {};
}

QVariantMap findEntryByText(const QVariantList& entries, const QString& text)
{
    for (const QVariant& itemVar : entries) {
        const QVariantMap item = itemVar.toMap();
        if (item.value(QStringLiteral("text")).toString() == text) {
            return item;
        }
    }
    return {};
}

} // namespace

class TestSidebarTitles : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void aboutPages_distinctLabelsInSimpleAndAdvancedModes()
    {
        const QString pluginDir = stagedTestModulePluginDir();
        QVERIFY(!pluginDir.isEmpty());

        QTemporaryDir stateDir;
        QVERIFY(stateDir.isValid());

        PhosphorControl::ApplicationController controller;
        PhosphorControl::SearchController searchController(&controller);
        SettingsHost host(&controller);

        PhosphorControl::ModuleHost* modules = host.modules();
        modules->setSearchPaths({{pluginDir, PhosphorRegistry::PluginOrigin::Development}});
        modules->setSentinelPath(stateDir.filePath(QStringLiteral("control-loading")));
        modules->setLiveReload(false);
        modules->setLocale(QLocale::c());
        modules->setPlaceholderPageSource(QUrl(QStringLiteral("qrc:/qt/qml/Phosphor/Settings/ModulePage.qml")));
        modules->start();
        QVERIFY(modules->moduleIds().contains(QStringLiteral("testapp")));

        const QString stubPagePath = stateDir.filePath(QStringLiteral("StubPage.qml"));
        {
            QFile stubFile(stubPagePath);
            QVERIFY(stubFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
            stubFile.write("import QtQuick\nItem {}\n");
        }
        const QUrl dummyPageUrl = QUrl::fromLocalFile(stubPagePath);

        // Preserve the existing placement:window-appearance flat override.
        registerEntry(controller, QStringLiteral("placement:decorations"), QString(), QStringLiteral("Decorations"),
                      QUrl(), false);
        registerEntry(controller, QStringLiteral("placement:window-appearance"),
                      QStringLiteral("placement:decorations"), QStringLiteral("General"), dummyPageUrl, false);

        // Register two additional modules under @category/apps (created by
        // ModuleHost for testapp) whose about pages both declare title "About".
        QVERIFY(controller.registry()->hasPage(QStringLiteral("@category/apps")));
        registerEntry(controller, QStringLiteral("alpha"), QStringLiteral("@category/apps"), QStringLiteral("Alpha"),
                      QUrl(), true);
        registerEntry(controller, QStringLiteral("alpha:general"), QStringLiteral("alpha"), QStringLiteral("General"),
                      dummyPageUrl, false);
        registerEntry(controller, QStringLiteral("alpha:about"), QStringLiteral("alpha"), QStringLiteral("About"),
                      dummyPageUrl, false);

        registerEntry(controller, QStringLiteral("beta"), QStringLiteral("@category/apps"), QStringLiteral("Beta"),
                      QUrl(), true);
        registerEntry(controller, QStringLiteral("beta:about"), QStringLiteral("beta"), QStringLiteral("About"),
                      dummyPageUrl, false);

        // Start in Simple mode (flattenTree: true).
        controller.registry()->setShowAdvanced(false);
        controller.setCurrentPageId(QStringLiteral("alpha:general"));

        WhatsNew whatsNew(modules, {}, stateDir.filePath(QStringLiteral("state")));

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

            auto* localizedContext = new ShellLocalizedContext(&engine);
            engine.rootContext()->setContextObject(localizedContext);
            engine.rootContext()->setContextProperty(QStringLiteral("searchController"), &searchController);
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

            QObject* sidebar = window->property("sidebar").value<QObject*>();
            QVERIFY(sidebar != nullptr);

            // ── Simple mode (flattened sidebar) ──────────────────────────────
            QCOMPARE(sidebar->property("flattenTree").toBool(), true);

            const QVariantMap overrides = sidebar->property("flatTitleOverrides").toMap();
            QCOMPARE(overrides.value(QStringLiteral("placement:window-appearance")).toString(),
                     QStringLiteral("Appearance"));
            QCOMPARE(overrides.value(QStringLiteral("testapp:about")).toString(), QStringLiteral("About TestApp"));
            QCOMPARE(overrides.value(QStringLiteral("alpha:about")).toString(), QStringLiteral("About Alpha"));
            QCOMPARE(overrides.value(QStringLiteral("beta:about")).toString(), QStringLiteral("About Beta"));

            QVariantList simpleNav;
            QTRY_VERIFY(!(simpleNav = sidebar->property("navModel").toList()).isEmpty());

            const QVariantList simpleApps = entriesUnderHeading(simpleNav, QStringLiteral("Apps"));
            QVERIFY2(!simpleApps.isEmpty(), "Expected Apps section in Simple mode sidebar");

            QCOMPARE(findEntryById(simpleApps, QStringLiteral("alpha:about")).value(QStringLiteral("text")).toString(),
                     QStringLiteral("About Alpha"));
            QCOMPARE(findEntryById(simpleApps, QStringLiteral("beta:about")).value(QStringLiteral("text")).toString(),
                     QStringLiteral("About Beta"));
            QCOMPARE(
                findEntryById(simpleApps, QStringLiteral("testapp:about")).value(QStringLiteral("text")).toString(),
                QStringLiteral("About TestApp"));
            QCOMPARE(
                findEntryById(simpleApps, QStringLiteral("alpha:general")).value(QStringLiteral("text")).toString(),
                QStringLiteral("General"));
            QCOMPARE(findEntryById(simpleNav, QStringLiteral("placement:window-appearance"))
                         .value(QStringLiteral("text"))
                         .toString(),
                     QStringLiteral("Appearance"));

            QSet<QString> seenSimpleTexts;
            for (const QVariant& itemVar : simpleApps) {
                const QString text = itemVar.toMap().value(QStringLiteral("text")).toString();
                QVERIFY2(text != QLatin1String("About"),
                         "Found bare unqualified 'About' row under Apps in Simple mode");
                QVERIFY2(!seenSimpleTexts.contains(text),
                         qPrintable(QStringLiteral("Duplicate row label under Apps in Simple mode: %1").arg(text)));
                seenSimpleTexts.insert(text);
            }

            // Breadcrumbs in Simple mode use the same flat title override.
            QObject* breadcrumbs = window->findChild<QObject*>(QStringLiteral("windowBreadcrumbs"));
            QVERIFY(breadcrumbs != nullptr);
            controller.setCurrentPageId(QStringLiteral("alpha:about"));
            QTRY_COMPARE(breadcrumbs->property("segments").toList().size(), 1);
            QCOMPARE(
                breadcrumbs->property("segments").toList().first().toMap().value(QStringLiteral("title")).toString(),
                QStringLiteral("About Alpha"));

            // Late-registered module gets its flat About title dynamically.
            registerEntry(controller, QStringLiteral("gamma"), QStringLiteral("@category/apps"),
                          QStringLiteral("Gamma"), QUrl(), true);
            registerEntry(controller, QStringLiteral("gamma:about"), QStringLiteral("gamma"), QStringLiteral("About"),
                          dummyPageUrl, false);
            QTRY_COMPARE(
                findEntryById(entriesUnderHeading(sidebar->property("navModel").toList(), QStringLiteral("Apps")),
                              QStringLiteral("gamma:about"))
                    .value(QStringLiteral("text"))
                    .toString(),
                QStringLiteral("About Gamma"));

            // ── Advanced mode (hierarchical tree sidebar) ────────────────────
            controller.registry()->setShowAdvanced(true);
            QTRY_COMPARE(sidebar->property("flattenTree").toBool(), false);

            QVariantList advancedApps;
            QTRY_VERIFY(
                !(advancedApps = entriesUnderHeading(sidebar->property("navModel").toList(), QStringLiteral("Apps")))
                     .isEmpty()
                && findEntryByText(advancedApps, QStringLiteral("Alpha")).contains(QStringLiteral("children")));

            // Under Apps in Advanced mode, every module is its own distinct
            // section (no two bare "About" siblings at the same level).
            QSet<QString> seenAdvancedTopTexts;
            for (const QVariant& itemVar : advancedApps) {
                const QVariantMap item = itemVar.toMap();
                const QString text = item.value(QStringLiteral("text")).toString();
                QVERIFY2(text != QLatin1String("About"), "Found bare direct 'About' row under Apps in Advanced mode");
                QVERIFY2(
                    !seenAdvancedTopTexts.contains(text),
                    qPrintable(QStringLiteral("Duplicate top-level entry under Apps in Advanced mode: %1").arg(text)));
                seenAdvancedTopTexts.insert(text);
            }

            const QList<QPair<QString, QString>> expectedModules = {
                {QStringLiteral("Alpha"), QStringLiteral("alpha:about")},
                {QStringLiteral("Beta"), QStringLiteral("beta:about")},
                {QStringLiteral("Gamma"), QStringLiteral("gamma:about")},
                {QStringLiteral("TestApp"), QStringLiteral("testapp:about")},
            };
            for (const auto& [moduleName, aboutId] : expectedModules) {
                const QVariantMap section = findEntryByText(advancedApps, moduleName);
                QVERIFY2(!section.isEmpty(), qPrintable(QStringLiteral("Missing module section: %1").arg(moduleName)));
                const QVariantList children = section.value(QStringLiteral("children")).toList();
                const QVariantMap aboutLeaf = findEntryById(children, aboutId);
                QVERIFY2(!aboutLeaf.isEmpty(),
                         qPrintable(QStringLiteral("Missing %1 under %2").arg(aboutId, moduleName)));
                QCOMPARE(aboutLeaf.value(QStringLiteral("text")).toString(), QStringLiteral("About"));
            }

            // Advanced-mode breadcrumbs show the hierarchical trail without the flat override.
            controller.setCurrentPageId(QStringLiteral("alpha:about"));
            QTRY_COMPARE(breadcrumbs->property("segments").toList().size(), 3);
            const QVariantList advSegs = breadcrumbs->property("segments").toList();
            QCOMPARE(advSegs.at(0).toMap().value(QStringLiteral("title")).toString(), QStringLiteral("Apps"));
            QCOMPARE(advSegs.at(1).toMap().value(QStringLiteral("title")).toString(), QStringLiteral("Alpha"));
            QCOMPARE(advSegs.at(2).toMap().value(QStringLiteral("title")).toString(), QStringLiteral("About"));

            // Switching back to Simple mode restores the flat override in sidebar and breadcrumbs.
            controller.registry()->setShowAdvanced(false);
            QTRY_COMPARE(sidebar->property("flattenTree").toBool(), true);
            QTRY_COMPARE(breadcrumbs->property("segments").toList().size(), 1);
            QCOMPARE(
                breadcrumbs->property("segments").toList().first().toMap().value(QStringLiteral("title")).toString(),
                QStringLiteral("About Alpha"));

            // Edge cases:
            // (a) Non-Apps category module gets its flat About title too.
            registerEntry(controller, QStringLiteral("@category/system"), QString(), QStringLiteral("System"), QUrl(),
                          false);
            registerEntry(controller, QStringLiteral("systool"), QStringLiteral("@category/system"),
                          QStringLiteral("SysTool"), QUrl(), true);
            registerEntry(controller, QStringLiteral("systool:about"), QStringLiteral("systool"),
                          QStringLiteral("About"), dummyPageUrl, false);
            QTRY_COMPARE(
                sidebar->property("flatTitleOverrides").toMap().value(QStringLiteral("systool:about")).toString(),
                QStringLiteral("About SysTool"));

            // (b) Orphan :about directly under @category/apps and whitespace-only module titles
            // produce no bogus "About Apps" or "About " override.
            registerEntry(controller, QStringLiteral("orphan:about"), QStringLiteral("@category/apps"),
                          QStringLiteral("About"), dummyPageUrl, false);
            registerEntry(controller, QStringLiteral("blank"), QStringLiteral("@category/apps"), QStringLiteral("   "),
                          QUrl(), true);
            registerEntry(controller, QStringLiteral("blank:about"), QStringLiteral("blank"), QStringLiteral("About"),
                          dummyPageUrl, false);
            // Register a sentinel valid module after them so we know the coalesced Qt.callLater ran.
            registerEntry(controller, QStringLiteral("delta"), QStringLiteral("@category/apps"),
                          QStringLiteral("Delta"), QUrl(), true);
            registerEntry(controller, QStringLiteral("delta:about"), QStringLiteral("delta"), QStringLiteral("About"),
                          dummyPageUrl, false);
            QTRY_COMPARE(
                sidebar->property("flatTitleOverrides").toMap().value(QStringLiteral("delta:about")).toString(),
                QStringLiteral("About Delta"));
            const QVariantMap finalOverrides = sidebar->property("flatTitleOverrides").toMap();
            QVERIFY(!finalOverrides.contains(QStringLiteral("orphan:about")));
            QVERIFY(!finalOverrides.contains(QStringLiteral("blank:about")));

            window->close();
            QCoreApplication::processEvents();
        }
        QCoreApplication::processEvents();
        QVERIFY2(qmlWarnings.isEmpty(), qPrintable(formatWarnings(qmlWarnings)));
    }
};

int main(int argc, char* argv[])
{
    PhosphorPaths::applyQmlRuntimeFixes();
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    QGuiApplication app(argc, argv);
    TestSidebarTitles tc;
    return QTest::qExec(&tc, argc, argv);
}

#include "test_sidebar_titles.moc"
