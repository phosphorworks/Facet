// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_about_page.cpp
 * @brief The page About of Facet in the real Main.qml: its place, its rows,
 *        its badges, the credits, and the old addresses that open it.
 *
 * With FACET_ABOUT_PICTURES set to a directory, pictures() writes one picture
 * for each state there.
 */

#include "app/aboutpage.h"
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

#include <QAccessible>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QLocale>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlError>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <memory>
#include <utility>

#include <unistd.h>

using namespace Facet;

namespace {

bool stagePlugin(const QString& source, const QString& target)
{
    if (::link(QFile::encodeName(source).constData(), QFile::encodeName(target).constData()) != 0
        && !QFile::copy(source, target)) {
        return false;
    }
    return QFile::setPermissions(target,
                                 QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner
                                     | QFileDevice::ReadGroup | QFileDevice::ExeGroup | QFileDevice::ReadOther
                                     | QFileDevice::ExeOther);
}

bool writeFile(const QString& path, const QByteArray& bytes)
{
    QFile file(path);
    return QDir().mkpath(QFileInfo(path).absolutePath()) && file.open(QIODevice::WriteOnly | QIODevice::Truncate)
        && file.write(bytes) == bytes.size();
}

// A copy of the plugin @p source for an API of the modules that this program
// does not have, with another id and app name. The catalog refuses it. The
// metadata of a plugin is CBOR: the integer 1 is one byte after its key.
bool stageOtherApiPlugin(const QString& source, const QString& target)
{
    QFile plugin(source);
    if (!plugin.open(QIODevice::ReadOnly)) {
        return false;
    }
    QByteArray bytes = plugin.readAll();
    for (const auto& [from, to] : {std::pair{QByteArrayLiteral("ApiVersion\x01"), QByteArrayLiteral("ApiVersion\x09")},
                                   std::pair{QByteArrayLiteral("aliastest"), QByteArrayLiteral("oldmodule")},
                                   std::pair{QByteArrayLiteral("Alias App"), QByteArrayLiteral("Older App")}}) {
        if (!bytes.contains(from)) {
            return false;
        }
        bytes.replace(from, to);
    }
    return writeFile(target, bytes)
        && QFile::setPermissions(target, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
}

// The first item below @p root with @p name. Repeater delegates are children
// of their parent item and not of the Repeater, so this walks the items.
QQuickItem* findItem(QQuickItem* root, const QString& name)
{
    if (!root || root->objectName() == name) {
        return root;
    }
    const QList<QQuickItem*> children = root->childItems();
    for (QQuickItem* child : children) {
        if (QQuickItem* const found = findItem(child, name)) {
            return found;
        }
    }
    return nullptr;
}

QString textOf(QQuickItem* root, const QString& name)
{
    QQuickItem* const item = findItem(root, name);
    return item ? item->property("text").toString() : QStringLiteral("no item %1").arg(name);
}

bool isShown(QQuickItem* root, const QString& name)
{
    QQuickItem* const item = findItem(root, name);
    return item && item->isVisible();
}

class StubPage final : public PhosphorControl::PageController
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

void registerStub(PhosphorControl::ApplicationController& controller, const QString& id, const QString& parentId,
                  const QUrl& qmlSource = {})
{
    PhosphorControl::PageRegistry::Entry entry;
    entry.id = id;
    entry.parentId = parentId;
    entry.title = id;
    entry.qmlSource = qmlSource;
    entry.controller = new StubPage(id, &controller);
    QVERIFY2(controller.registry()->registerPage(std::move(entry)), qPrintable(id));
}

} // namespace

// Not in the namespace without a name: a lambda that holds a Window gives -Wsubobject-linkage in a unity build.
namespace AboutPageTest {

// Main.qml with two modules, as main.cpp builds it. The module testapp has
// license, source, documentation and release notes. The module aliastest has
// an app name of its own, license and source.
struct Window
{
    QTemporaryDir root{QStringLiteral(P_MODULE_STAGING_DIR "/about-XXXXXX")};
    QList<QQmlError> warnings;
    PhosphorControl::ApplicationController controller;
    PhosphorControl::SearchController search{&controller};
    std::unique_ptr<SettingsHost> host;
    std::unique_ptr<WhatsNew> whatsNew;
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow* window = nullptr;

    ~Window()
    {
        if (window) {
            window->close();
        }
        QCoreApplication::processEvents();
    }

    // The modules on the disk, and the host and the release notes over them.
    // The modules are not started yet.
    bool stage()
    {
        const QString plugins = root.filePath(QStringLiteral("control"));
        const QString data = root.filePath(QStringLiteral("data"));
        const QString state = root.filePath(QStringLiteral("state"));
        QFile notes(QStringLiteral(P_SOURCE_DIR "/tests/fixtures/whatsnew.json"));
        if (!root.isValid() || !QDir().mkpath(plugins) || !notes.open(QIODevice::ReadOnly)
            || !QFile::setPermissions(plugins, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner)
            || !stagePlugin(QStringLiteral(P_TEST_MODULE_PLUGIN), plugins + QStringLiteral("/testapp.so"))
            || !stagePlugin(QStringLiteral(P_ALIAS_MODULE_PLUGIN), plugins + QStringLiteral("/aliastest.so"))
            || !writeFile(data + QStringLiteral("/phosphor-works/testapp/whatsnew.json"), notes.readAll())
            || !writeFile(state + QStringLiteral("/phosphor-works/testapp/whatsnew.json"),
                          R"({"lastSeenVersion":"3.6.3","lastNotifiedVersion":"3.6.3"})")) {
            return false;
        }

        host = std::make_unique<SettingsHost>(&controller);
        PhosphorControl::ModuleHost* const modules = host->modules();
        modules->setSearchPaths({{plugins, PhosphorRegistry::PluginOrigin::Development}});
        modules->setSentinelPath(root.filePath(QStringLiteral("control-loading")));
        modules->setLiveReload(false);
        modules->setLocale(QLocale::c());
        modules->setSearchController(&search);
        modules->setPlaceholderPageSource(QUrl(QStringLiteral("qrc:/qt/qml/Phosphor/Settings/ModulePage.qml")));
        host->setModulesPage(AboutPageController::pageId(), AboutPageController::openText());
        whatsNew = std::make_unique<WhatsNew>(modules, QStringList{data}, state);
        return true;
    }

    // Adds a module that the host refuses. Call it after stage().
    bool stageRefused()
    {
        return stageOtherApiPlugin(QStringLiteral(P_ALIAS_MODULE_PLUGIN),
                                   root.filePath(QStringLiteral("control/oldmodule.so")));
    }

    bool open()
    {
        if (!host && !stage()) {
            return false;
        }
        PhosphorControl::ModuleHost* const modules = host->modules();
        modules->start();
        registerAboutPage(controller, &search, modules, whatsNew.get());
        host->setAddressMap([this](const QString& address) {
            return mapAboutAddress(*controller.registry(), address);
        });

        engine = std::make_unique<QQmlApplicationEngine>();
        engine->addImportPath(QStringLiteral(P_QML_IMPORT_DIR));
        QObject::connect(engine.get(), &QQmlEngine::warnings, engine.get(), [this](const QList<QQmlError>& list) {
            warnings.append(list);
        });
        setScheme(QStringLiteral("dark"));
        engine->rootContext()->setContextObject(new ShellLocalizedContext(engine.get()));
        engine->rootContext()->setContextProperty(QStringLiteral("searchController"), &search);
        engine->setInitialProperties({
            {QStringLiteral("controller"), QVariant::fromValue<QObject*>(&controller)},
            {QStringLiteral("host"), QVariant::fromValue<QObject*>(host.get())},
            {QStringLiteral("whatsNew"), QVariant::fromValue<QObject*>(whatsNew.get())},
        });
        engine->loadFromModule(QStringLiteral("org.phosphor.facet"), QStringLiteral("Main"));
        window =
            engine->rootObjects().isEmpty() ? nullptr : qobject_cast<QQuickWindow*>(engine->rootObjects().constFirst());
        return window && QTest::qWaitForWindowExposed(window);
    }

    // A page after About, for the key for the next page. The pages before it belong to modules that hide them when they
    // load, and then About opens again.
    bool addPage()
    {
        const QString path = root.filePath(QStringLiteral("StubPage.qml"));
        if (!writeFile(path, "import QtQuick\nItem {}\n")) {
            return false;
        }
        registerStub(controller, QStringLiteral("other"), QString(), QUrl::fromLocalFile(path));
        return controller.registry()->hasPage(QStringLiteral("other"));
    }

    void setScheme(const QString& scheme) const
    {
        if (auto* const theme =
                engine->singletonInstance<QObject*>(QStringLiteral("Phosphor.Design"), QStringLiteral("Theme"))) {
            theme->setProperty("scheme", scheme);
            theme->setProperty("material", QStringLiteral("solid"));
        }
    }

    // The page once its Loader is ready. The Loader has the page as a child
    // before the page has its rows.
    [[nodiscard]] QQuickItem* page() const
    {
        QQuickItem* const item = findItem(window->contentItem(), QStringLiteral("facetAboutPage"));
        constexpr int kLoaderReady = 1;
        const QQuickItem* const loader = item && item->parentItem() ? item->parentItem()->parentItem() : nullptr;
        return loader && loader->property("status").toInt() == kLoaderReady ? item : nullptr;
    }

    // The release notes, while the page shows them.
    [[nodiscard]] QQuickItem* notes() const
    {
        return findItem(window->contentItem(), QStringLiteral("facetReleaseNotes"));
    }

    [[nodiscard]] QString title() const
    {
        return textOf(window->contentItem(), QStringLiteral("breadcrumbCurrent"));
    }

    // Opens the page, and then the release notes with the button of their row.
    bool openNotes()
    {
        controller.setCurrentPageId(QStringLiteral("about"));
        if (!QTest::qWaitFor([this] {
                return page() != nullptr;
            })) {
            return false;
        }
        return QMetaObject::invokeMethod(findItem(page(), QStringLiteral("aboutLinkButton:whatsNew")), "click")
            && notes();
    }

    // The popup whose content has the object name @p name.
    [[nodiscard]] QObject* popup(const QString& name) const
    {
        const QList<QObject*> objects = window->findChildren<QObject*>();
        for (QObject* const object : objects) {
            auto* const content =
                object->inherits("QQuickPopup") ? object->property("contentItem").value<QQuickItem*>() : nullptr;
            if (content && findItem(content, name)) {
                return object;
            }
        }
        return nullptr;
    }

    [[nodiscard]] QObject* credits() const
    {
        return popup(QStringLiteral("creditsCard"));
    }

    [[nodiscard]] QString problems() const
    {
        QStringList lines;
        for (const QQmlError& warning : warnings) {
            lines.append(warning.toString());
        }
        return lines.join(QLatin1Char('\n'));
    }
};

} // namespace AboutPageTest

using AboutPageTest::Window;

namespace {

QStringList ringsIn(QQuickItem* root)
{
    QStringList found;
    if (!root || !root->isVisible()) {
        return found;
    }
    if (root->metaObject()->indexOfProperty("around") >= 0 && root->metaObject()->indexOfProperty("target") >= 0) {
        const auto* const target = root->property("target").value<QQuickItem*>();
        found.append(target ? target->objectName() : QString());
    }
    const QList<QQuickItem*> children = root->childItems();
    for (QQuickItem* const child : children) {
        found.append(ringsIn(child));
    }
    return found;
}

// The apps of the suite, as the credits get them.
QVariantList suiteApps()
{
    const auto app = [](const QString& id, const QString& name, bool hasDocumentation) {
        return QVariantMap{
            {QStringLiteral("id"), id},
            {QStringLiteral("name"), name},
            {QStringLiteral("license"), QStringLiteral("GPL-3.0-or-later")},
            {QStringLiteral("sourceUrl"), QString(QStringLiteral("https://github.com/phosphorworks/") + name)},
            {QStringLiteral("documentationUrl"),
             hasDocumentation ? QString(QStringLiteral("https://phosphor-works.org/") + id) : QString()},
        };
    };
    return {app(QStringLiteral("plasmazones"), QStringLiteral("PlasmaZones"), true),
            app(QStringLiteral("phosphor"), QStringLiteral("Phosphor"), true),
            app(QStringLiteral("lambent"), QStringLiteral("Lambent"), false),
            app(QStringLiteral("afterglow"), QStringLiteral("Afterglow"), false)};
}

} // namespace

class TestAboutPage : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void desktopNamesTheDesktopAndTheWindowSystem_data()
    {
        QTest::addColumn<QString>("desktop");
        QTest::addColumn<QString>("platform");
        QTest::addColumn<QString>("expected");
        const QString wayland = QStringLiteral("wayland");
        QTest::newRow("phosphor") << QStringLiteral("Phosphor") << wayland << QStringLiteral("Phosphor, Wayland");
        QTest::newRow("first of a list") << QStringLiteral("KDE:wlroots") << wayland << QStringLiteral("KDE, Wayland");
        QTest::newRow("egl") << QStringLiteral("KDE") << QStringLiteral("wayland-egl")
                             << QStringLiteral("KDE, Wayland");
        QTest::newRow("x11") << QStringLiteral("KDE") << QStringLiteral("xcb") << QStringLiteral("KDE, X11");
        QTest::newRow("other platform") << QString() << QStringLiteral("offscreen") << QStringLiteral("offscreen");
        QTest::newRow("no name") << QString() << wayland << QStringLiteral("Wayland");
        QTest::newRow("nothing") << QString() << QString() << QString();
    }

    void desktopNamesTheDesktopAndTheWindowSystem()
    {
        QFETCH(QString, desktop);
        QFETCH(QString, platform);
        QFETCH(QString, expected);
        QCOMPARE(desktopText(desktop, platform), expected);
    }

    void thePageGoesBelowSystem()
    {
        PhosphorControl::ApplicationController controller;
        PhosphorControl::ModuleHost modules(&controller);
        WhatsNew whatsNew(&modules, {}, QString());
        const QString system = PhosphorControl::ModuleHost::categoryNodeId(QStringLiteral("system"));
        registerStub(controller, system, QString());
        registerStub(controller, QStringLiteral("power"), system);
        registerAboutPage(controller, nullptr, &modules, &whatsNew);
        QCOMPARE(controller.registry()->entry(QStringLiteral("about")).parentId, system);
        QCOMPARE(controller.registry()->childPages(system).constLast().id, QStringLiteral("about"));
    }

    void oldAddressesOpenThePage()
    {
        PhosphorControl::ApplicationController controller;
        PhosphorControl::ModuleHost modules(&controller);
        WhatsNew whatsNew(&modules, {}, QString());
        registerAboutPage(controller, nullptr, &modules, &whatsNew);
        registerStub(controller, QStringLiteral("other:about"), QString());
        const auto map = [&controller](const char* address) {
            return mapAboutAddress(*controller.registry(), QString::fromLatin1(address));
        };
        const QString about = QStringLiteral("about");
        QCOMPARE(map("about"), about);
        QCOMPARE(map("plasmazones:about"), about);
        QCOMPARE(map("phosphor:about"), about);
        QCOMPARE(map("plasmazones:about#credits"), about);
        // A module that still has the page keeps it.
        QCOMPARE(map("other:about"), QStringLiteral("other:about"));
        QCOMPARE(map("other:general"), QStringLiteral("other:general"));
        QCOMPARE(map("other:aboutface"), QStringLiteral("other:aboutface"));
        QCOMPARE(map(""), QString());
    }

    // The page is made before the modules are known, and follows them.
    void thePageFollowsTheModules()
    {
        Window w;
        QVERIFY(w.stage());
        AboutPageController page(w.host->modules(), w.whatsNew.get());
        QSignalSpy apps(&page, &AboutPageController::appsChanged);
        QSignalSpy unseen(&page, &AboutPageController::unseenReleasesChanged);
        QCOMPARE(page.apps(), QVariantList());
        QVERIFY(!page.hasUnseenReleases());

        w.host->modules()->start();
        QCOMPARE(apps.size(), 1);
        QCOMPARE(page.apps().size(), 2);
        QVERIFY(page.hasUnseenReleases());
        QCOMPARE(page.unseenModuleIds(), QStringList{QStringLiteral("testapp")});
        QVERIFY(!unseen.isEmpty());

        // The same modules again are no change.
        apps.clear();
        unseen.clear();
        Q_EMIT w.host->modules()->modulesChanged();
        QCOMPARE(apps.size(), 0);
        QCOMPARE(unseen.size(), 0);

        w.whatsNew->markAllSeen();
        QCOMPARE(unseen.size(), 1);
        QVERIFY(!page.hasUnseenReleases());
        QCOMPARE(page.unseenModuleIds(), QStringList());
    }

    // `facet --module <id>` for a module with no page in the sidebar.
    void aModuleWithoutAPageOpensThePage()
    {
        Window w;
        QVERIFY(w.stage());
        w.host->modules()->start();
        registerAboutPage(w.controller, &w.search, w.host->modules(), w.whatsNew.get());
        // The module leaves out its only page when it loads.
        QVERIFY(w.host->modules()->loadModule(QStringLiteral("aliastest")));
        QCOMPARE(w.host->firstPageForModule(QStringLiteral("aliastest")), QString());
        w.host->navigateTo(QStringLiteral("@module/aliastest"));
        QCOMPARE(w.controller.currentPageId(), QStringLiteral("about"));
    }

    // A module that is turned off after a crash and has no page of its own.
    void aSectionThatDoesNotLoadOpensThePage()
    {
        Window w;
        QVERIFY(w.stage());
        QVERIFY(stagePlugin(QStringLiteral(P_MONOCLE_MODULE_PLUGIN),
                            w.root.filePath(QStringLiteral("control/placement-monocle.so"))));
        QVERIFY(stagePlugin(QStringLiteral(P_SECTION_MODULE_PLUGIN),
                            w.root.filePath(QStringLiteral("control/sectiontest.so"))));
        QVERIFY(writeFile(w.root.filePath(QStringLiteral("control-loading")), R"({"disabled":["sectiontest"]})"));
        QVERIFY2(w.open(), qPrintable(w.problems()));
        w.controller.setCurrentPageId(QStringLiteral("placement-monocle:monocle-general"));
        const auto button = [&w] {
            return findItem(w.window->contentItem(), QStringLiteral("module-extension-open-module"));
        };
        QTRY_VERIFY(button() && button()->isVisible());
        QCOMPARE(button()->property("text").toString(), QStringLiteral("Open About"));
        QVERIFY(QMetaObject::invokeMethod(button(), "click"));
        QCOMPARE(w.controller.currentPageId(), QStringLiteral("about"));
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.problems()));
    }

    void aRefusedModuleHasARowAndNoCredits()
    {
        Window w;
        QVERIFY(w.stage());
        QVERIFY(w.stageRefused());
        QVERIFY2(w.open(), qPrintable(w.problems()));
        w.controller.setCurrentPageId(QStringLiteral("about"));
        QTRY_VERIFY(w.page());
        QQuickItem* const page = w.page();
        QCOMPARE(textOf(page, QStringLiteral("aboutModuleRow:oldmodule")), QStringLiteral("Older App"));
        QCOMPARE(textOf(page, QStringLiteral("aboutModuleChip:oldmodule")), QStringLiteral("Incompatible version"));
        QVERIFY(isShown(page, QStringLiteral("aboutModuleChip:oldmodule")));
        QVERIFY(!isShown(page, QStringLiteral("aboutModuleRetry:oldmodule")));

        QVERIFY(QMetaObject::invokeMethod(findItem(page, QStringLiteral("aboutLinkButton:credits")), "click"));
        QTRY_VERIFY(w.credits() && w.credits()->property("opened").toBool());
        auto* const card = w.credits()->property("contentItem").value<QQuickItem*>();
        QVERIFY(findItem(card, QStringLiteral("creditsApp:aliastest")));
        QVERIFY(!findItem(card, QStringLiteral("creditsApp:oldmodule")));
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.problems()));
    }

    // The release notes take the place of the page. Each way back shows the page again.
    void whatsNewOpensInThePage()
    {
        Window w;
        QVERIFY2(w.open(), qPrintable(w.problems()));
        QVERIFY(QTest::qWaitForWindowActive(w.window));
        QVERIFY(w.addPage());
        w.controller.setCurrentPageId(QStringLiteral("about"));
        QTRY_VERIFY(w.page());
        QCOMPARE(w.title(), QStringLiteral("About"));
        QCOMPARE(w.notes(), nullptr);
        const QPointer<QQuickItem> button = findItem(w.page(), QStringLiteral("aboutLinkButton:whatsNew"));
        QVERIFY(button);
        button->forceActiveFocus();
        QTest::keyClick(w.window, Qt::Key_Space);
        QVERIFY(w.notes());
        QVERIFY(w.notes()->isVisible());
        QVERIFY(!w.page()->isVisible());
        QTRY_COMPARE(w.title(), QStringLiteral("What's new"));
        QCOMPARE(w.controller.currentPageId(), QStringLiteral("about"));

        // Shift+Tab goes to a control before the release notes, and the next stop of Tab is in them.
        const auto focusIsIn = [&w](const QQuickItem* item) {
            const QQuickItem* const focused = w.window->activeFocusItem();
            return focused && (focused == item || item->isAncestorOf(focused));
        };
        QQuickItem* const loader = w.notes()->parentItem();
        QVERIFY(loader->hasActiveFocus());
        QAccessibleInterface* const accessible = QAccessible::queryAccessibleInterface(loader);
        QVERIFY(accessible);
        QCOMPARE(accessible->role(), QAccessible::Grouping);
        QCOMPARE(accessible->text(QAccessible::Name), QStringLiteral("What's new"));
        QTest::keyClick(w.window, Qt::Key_Backtab, Qt::ShiftModifier);
        QVERIFY(w.window->activeFocusItem());
        QVERIFY(!focusIsIn(loader));
        QVERIFY(!focusIsIn(w.page()));
        loader->forceActiveFocus();
        QTest::keyClick(w.window, Qt::Key_Tab);
        QVERIFY(focusIsIn(w.notes()));

        // The Back key goes to the page and to the button that opened the release notes.
        QTest::keyClick(w.window, Qt::Key_Left, Qt::AltModifier);
        QTRY_VERIFY(!w.notes());
        QCOMPARE(w.controller.currentPageId(), QStringLiteral("about"));
        QVERIFY(w.page()->isVisible());
        QVERIFY(button && button->hasActiveFocus());
        QTRY_COMPARE(w.title(), QStringLiteral("About"));

        // The name of the page in the title does the same.
        QVERIFY(w.openNotes());
        QTRY_VERIFY(findItem(w.window->contentItem(), QStringLiteral("breadcrumbSegment:about")));
        QVERIFY(QMetaObject::invokeMethod(findItem(w.window->contentItem(), QStringLiteral("breadcrumbSegment:about")),
                                          "click"));
        QTRY_VERIFY(!w.notes());

        // An old address of an About page shows the page too. The focus goes to the page, because the control that had
        // it is gone.
        QVERIFY(w.openNotes());
        QVERIFY(loader->hasActiveFocus());
        w.host->navigateTo(QStringLiteral("phosphor:about"));
        QTRY_VERIFY(!w.notes());
        QTRY_VERIFY(focusIsIn(w.page()));

        // Another page closes the release notes.
        QVERIFY(w.openNotes());
        QTest::keyClick(w.window, Qt::Key_PageDown, Qt::ControlModifier);
        QTRY_COMPARE(w.controller.currentPageId(), QStringLiteral("other"));
        QTRY_VERIFY(!w.notes());
        // The empty place of the release notes does not get the keys when the user comes back.
        w.controller.setCurrentPageId(QStringLiteral("about"));
        QTRY_VERIFY(w.page());
        QCOMPARE(w.page()->parentItem(), loader->parentItem());
        QVERIFY(!loader->hasFocus());
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.problems()));
    }

    // The badges go away when the release notes open, and the new releases keep theirs until the user closes them.
    void theReleaseNotesMarkEachReleaseAsSeen()
    {
        Window w;
        QVERIFY2(w.open(), qPrintable(w.problems()));
        QVERIFY(w.openNotes());
        const auto firstIsUnseen = [&w] {
            return w.notes()->property("releases").toList().constFirst().toMap().value(QStringLiteral("unseen"));
        };
        QVERIFY(!w.whatsNew->hasUnseen());
        QVERIFY(!w.page()->property("hasUnseenReleases").toBool());
        QCOMPARE(firstIsUnseen(), QVariant(true));
        QVERIFY(w.window->property("_unseenBadgeCounts").toMap().isEmpty());
        // The window reads the state again when it becomes active, and a module can change.
        w.whatsNew->refresh();
        QCOMPARE(firstIsUnseen(), QVariant(true));
        Q_EMIT w.host->modules()->modulesChanged();
        QCOMPARE(firstIsUnseen(), QVariant(true));

        QTest::keyClick(w.window, Qt::Key_Left, Qt::AltModifier);
        QTRY_VERIFY(!w.notes());
        QVERIFY(w.openNotes());
        QCOMPARE(firstIsUnseen(), QVariant(false));
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.problems()));
    }

    void theReleaseNotesSearchAndOpenAnIssue()
    {
        QList<QUrl> opened;
        Window w;
        QVERIFY(w.stage());
        w.whatsNew->setUrlOpener([&opened](const QUrl& url) {
            opened.append(url);
            return true;
        });
        QVERIFY2(w.open(), qPrintable(w.problems()));
        QVERIFY(w.openNotes());
        QVERIFY(w.notes()->setProperty("query", QStringLiteral("163")));
        QTRY_VERIFY(isShown(w.notes(), QStringLiteral("issueLink")));
        QVERIFY(QMetaObject::invokeMethod(findItem(w.notes(), QStringLiteral("issueLink")), "click"));
        QCOMPARE(opened, QList<QUrl>{QUrl(QStringLiteral("https://github.com/phosphorworks/Facet/issues/163"))});
        QVERIFY(w.notes()->setProperty("query", QStringLiteral("no such text")));
        QTRY_VERIFY(isShown(w.notes(), QStringLiteral("emptyState")));

        // The release notes open with no search the next time.
        QTest::keyClick(w.window, Qt::Key_Left, Qt::AltModifier);
        QTRY_VERIFY(!w.notes());
        QVERIFY(w.openNotes());
        QCOMPARE(w.notes()->property("query").toString(), QString());
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.problems()));
    }

    // Escape clears the search first. The next Escape goes back to the button that opened the release notes.
    void escapeClearsTheSearchAndThenClosesTheReleaseNotes()
    {
        Window w;
        QVERIFY2(w.open(), qPrintable(w.problems()));
        QVERIFY(QTest::qWaitForWindowActive(w.window));
        w.controller.setCurrentPageId(QStringLiteral("about"));
        QTRY_VERIFY(w.page());
        const QPointer<QQuickItem> button = findItem(w.page(), QStringLiteral("aboutLinkButton:whatsNew"));
        QVERIFY(button);
        button->forceActiveFocus();
        QTest::keyClick(w.window, Qt::Key_Space);
        QVERIFY(w.notes());
        QQuickItem* const field = findItem(w.notes(), QStringLiteral("searchField"));
        QVERIFY(field);
        field->forceActiveFocus();
        for (const char key : {'z', 'o', 'n', 'e'}) {
            QTest::keyClick(w.window, key);
        }
        QCOMPARE(field->property("text").toString(), QStringLiteral("zone"));
        QTest::keyClick(w.window, Qt::Key_Return);
        QVERIFY(w.notes());
        QCOMPARE(field->property("text").toString(), QStringLiteral("zone"));

        QTest::keyClick(w.window, Qt::Key_Escape);
        QCOMPARE(field->property("text").toString(), QString());
        QVERIFY(w.notes());
        QVERIFY(field->hasActiveFocus());
        QTest::keyClick(w.window, Qt::Key_Escape);
        QTRY_VERIFY(!w.notes());
        QCOMPARE(w.controller.currentPageId(), QStringLiteral("about"));
        QVERIFY(button && button->hasActiveFocus());
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.problems()));
    }

    // The focus is on the Loader after the release notes open. The keys that scroll work there at once.
    void theKeysScrollTheReleaseNotesAtOnce()
    {
        Window w;
        QVERIFY2(w.open(), qPrintable(w.problems()));
        QVERIFY(QTest::qWaitForWindowActive(w.window));
        QVERIFY(w.openNotes());
        QVariantList releases;
        for (int i = 40; i > 0; --i) {
            const QVariantMap highlight{{QStringLiteral("kind"), QStringLiteral("new")},
                                        {QStringLiteral("text"), QStringLiteral("A text")}};
            releases.append(QVariantMap{{QStringLiteral("version"), QStringLiteral("1.%1.0").arg(i)},
                                        {QStringLiteral("date"), QStringLiteral("2026-01-01")},
                                        {QStringLiteral("highlights"), QVariantList{highlight}}});
        }
        QVERIFY(w.notes()->setProperty("releases", releases));
        QQuickItem* const list = findItem(w.notes(), QStringLiteral("releaseList"));
        QVERIFY(list);
        QTRY_VERIFY(list->property("contentHeight").toReal() > list->height());
        const qreal top = list->property("contentY").toReal();
        QVERIFY(w.notes()->parentItem()->hasActiveFocus());
        QTest::keyClick(w.window, Qt::Key_PageDown);
        QTRY_VERIFY(list->property("contentY").toReal() > top);
        QTest::keyClick(w.window, Qt::Key_PageUp);
        QTRY_COMPARE(list->property("contentY").toReal(), top);
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.problems()));
    }

    // The button that clears the search goes away with the text. The keys work after that.
    void theKeysWorkAfterTheClearButtonIsGone()
    {
        Window w;
        QVERIFY2(w.open(), qPrintable(w.problems()));
        QVERIFY(QTest::qWaitForWindowActive(w.window));
        QVERIFY(w.openNotes());
        QQuickItem* const loader = w.notes()->parentItem();
        QQuickItem* const field = findItem(w.notes(), QStringLiteral("searchField"));
        QVERIFY(field);
        QVERIFY(field->setProperty("text", QStringLiteral("zone")));
        field->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(w.window, Qt::Key_Tab);
        QQuickItem* const clear = w.window->activeFocusItem();
        QVERIFY(clear && clear != field && field->isAncestorOf(clear));
        QTest::keyClick(w.window, Qt::Key_Space);
        QCOMPARE(field->property("text").toString(), QString());
        QTRY_VERIFY(!clear->isVisible());

        QTest::keyClick(w.window, Qt::Key_Tab);
        QQuickItem* const next = w.window->activeFocusItem();
        QVERIFY(next && next->isVisible() && loader->isAncestorOf(next));
        QTest::keyClick(w.window, Qt::Key_Escape);
        QTRY_VERIFY(!w.notes());
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.problems()));
    }

    // A link of a release opens its issue also when the release notes of the app went away in the meantime.
    void anIssueOpensAfterItsReleaseNotesAreGone()
    {
        const QString issue = QStringLiteral("163");
        const QString app = QStringLiteral("TestApp");
        const QUrl address(QStringLiteral("https://github.com/phosphorworks/Facet/issues/163"));
        QList<QUrl> opened;
        Window w;
        QVERIFY(w.stage());
        w.host->modules()->start();
        w.whatsNew->setUrlOpener([&opened](const QUrl& url) {
            opened.append(url);
            return true;
        });
        QCOMPARE(w.whatsNew->issueUrl(issue, app), address);
        w.whatsNew->prepareForOpen();
        const QVariantList releases = w.whatsNew->releases();
        QVERIFY(!releases.isEmpty());

        // Each app takes its release notes back when the host of the modules goes.
        w.host.reset();
        QCOMPARE(w.whatsNew->releases(), releases);
        QVERIFY(w.whatsNew->openIssue(issue, app));
        QCOMPARE(opened, QList<QUrl>{address});
        QVERIFY(!w.whatsNew->issueUrl(QStringLiteral("../163"), app).isValid());

        // The list is gone with the release notes, and the address too.
        w.whatsNew->close();
        QVERIFY(w.whatsNew->releases().isEmpty());
        QVERIFY(!w.whatsNew->issueUrl(issue, app).isValid());
    }

    void theReleaseNotesFitInTheSmallestWindow()
    {
        Window w;
        QVERIFY2(w.open(), qPrintable(w.problems()));
        QVERIFY(w.openNotes());
        w.window->resize(w.window->minimumSize());
        QTRY_COMPARE(w.window->contentItem()->size(), QSizeF(w.window->minimumSize()));
        QQuickItem* const notes = w.notes();
        const QRectF window(QPointF(), w.window->contentItem()->size());
        QTRY_VERIFY(window.contains(notes->mapRectToScene(notes->boundingRect())));
        const QQuickItem* const bar = findItem(notes, QStringLiteral("filterBar"));
        QVERIFY(bar);
        QTRY_VERIFY(bar->width() <= notes->width());
        QVERIFY(findItem(notes, QStringLiteral("releaseList"))->height() > 100);
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.problems()));
    }

    void aFaultyReleaseFileShowsAMessage()
    {
        Window w;
        QVERIFY(w.stage());
        QVERIFY(writeFile(w.root.filePath(QStringLiteral("data/phosphor-works/testapp/whatsnew.json")), "no json"));
        QVERIFY2(w.open(), qPrintable(w.problems()));
        QVERIFY(w.whatsNew->failed());
        QVERIFY(w.openNotes());
        QVERIFY(isShown(w.notes(), QStringLiteral("failedBanner")));
        QVERIFY(!isShown(w.notes(), QStringLiteral("releaseList")));
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.problems()));
    }

    // The keys of the window do nothing behind the credits.
    void theCreditsKeepTheKeysOfTheWindow()
    {
        Window w;
        QVERIFY2(w.open(), qPrintable(w.problems()));
        QVERIFY(QTest::qWaitForWindowActive(w.window));
        QVERIFY(w.addPage());
        w.controller.setCurrentPageId(QStringLiteral("about"));
        QTRY_VERIFY(w.page());
        const auto overlayIsOpen = [&w] {
            const QObject* const overlay = w.popup(QStringLiteral("shortcutOverlay"));
            return overlay && overlay->property("visible").toBool();
        };
        QVERIFY(QMetaObject::invokeMethod(findItem(w.page(), QStringLiteral("aboutLinkButton:credits")), "click"));
        QTRY_VERIFY(w.credits() && w.credits()->property("opened").toBool());
        QTest::keyClick(w.window, '?');
        // A key can go to a page that opens this one again, so count the changes.
        const QSignalSpy pageChanges(&w.controller, &PhosphorControl::ApplicationController::currentPageIdChanged);
        QTest::keyClick(w.window, Qt::Key_PageUp, Qt::ControlModifier);
        QTest::keyClick(w.window, Qt::Key_PageDown, Qt::ControlModifier);
        QCOMPARE(pageChanges.count(), 0);
        QVERIFY(!overlayIsOpen());

        // The same keys work again after the dialog closes.
        QTest::keyClick(w.window, Qt::Key_Escape);
        QTRY_VERIFY(!w.credits()->property("visible").toBool());
        QTest::keyClick(w.window, '?');
        QTRY_VERIFY(overlayIsOpen());
        QTest::keyClick(w.window, Qt::Key_Escape);
        QTRY_VERIFY(!overlayIsOpen());
        QTest::keyClick(w.window, Qt::Key_PageDown, Qt::ControlModifier);
        QTRY_COMPARE(w.controller.currentPageId(), QStringLiteral("other"));
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.problems()));
    }

    void thePageShowsEachRow()
    {
        Window w;
        QVERIFY2(w.open(), qPrintable(w.problems()));
        // Neither module is in the category System.
        QCOMPARE(w.controller.registry()->entry(QStringLiteral("about")).parentId, QString());
        w.host->navigateTo(QStringLiteral("phosphor:about"));
        QCOMPARE(w.controller.currentPageId(), QStringLiteral("about"));
        QTRY_VERIFY(w.page());
        QQuickItem* const page = w.page();

        QCOMPARE(textOf(page, QStringLiteral("aboutAppName")), QStringLiteral("Facet"));
        QCOMPARE(textOf(page, QStringLiteral("aboutAppVersion")), QCoreApplication::applicationVersion());
        QCOMPARE(textOf(page, QStringLiteral("aboutModuleRow:testapp")), QStringLiteral("TestApp"));
        QCOMPARE(textOf(page, QStringLiteral("aboutModuleVersion:testapp")), QStringLiteral("3.7.0"));
        // The name of the app, and not the name in the sidebar.
        QCOMPARE(textOf(page, QStringLiteral("aboutModuleRow:aliastest")), QStringLiteral("Alias App"));
        QCOMPARE(textOf(page, QStringLiteral("aboutLinkRow:whatsNew")), QStringLiteral("What's new"));
        QCOMPARE(textOf(page, QStringLiteral("aboutLinkRow:docs")), QStringLiteral("Documentation"));
        QCOMPARE(textOf(page, QStringLiteral("aboutLinkRow:source")), QStringLiteral("Source code"));
        QCOMPARE(textOf(page, QStringLiteral("aboutLinkRow:issue")), QStringLiteral("Report a problem"));
        QCOMPARE(textOf(page, QStringLiteral("aboutLinkRow:community")), QStringLiteral("Community"));
        QCOMPARE(textOf(page, QStringLiteral("aboutLinkRow:credits")), QStringLiteral("Credits"));
        QCOMPARE(page->property("license").toString(), QStringLiteral("GPL-3.0-or-later"));
        QCOMPARE(page->property("qtVersion").toString(), QString::fromLatin1(qVersion()));
        QVERIFY(isShown(page, QStringLiteral("aboutSystemRow:license")));
        QVERIFY(isShown(page, QStringLiteral("aboutSystemRow:qt")));
        QVERIFY(isShown(page, QStringLiteral("aboutSystemRow:desktop")));

        // Each link goes to the address of its row.
        page->setProperty("openLinksExternally", false);
        QSignalSpy links(page, SIGNAL(linkActivated(QString, QString)));
        for (const QString& kind :
             {QStringLiteral("docs"), QStringLiteral("source"), QStringLiteral("issue"), QStringLiteral("community")}) {
            QQuickItem* const button = findItem(page, QStringLiteral("aboutLinkButton:") + kind);
            QVERIFY(button);
            QVERIFY(QMetaObject::invokeMethod(button, "click"));
            QCOMPARE(links.size(), 1);
            const QList<QVariant> link = links.takeFirst();
            QCOMPARE(link.at(0).toString(), kind);
            QCOMPARE(QUrl(link.at(1).toString()).scheme(), QStringLiteral("https"));
        }
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.problems()));
    }

    void theBadgesShowUnreadReleases()
    {
        Window w;
        QVERIFY2(w.open(), qPrintable(w.problems()));
        w.controller.setCurrentPageId(QStringLiteral("about"));
        QTRY_VERIFY(w.page());
        QQuickItem* const page = w.page();
        QVERIFY(isShown(page, QStringLiteral("aboutLinkBadge:whatsNew")));
        QVERIFY(isShown(page, QStringLiteral("aboutModuleBadge:testapp")));
        QVERIFY(!isShown(page, QStringLiteral("aboutModuleBadge:aliastest")));

        w.whatsNew->markAllSeen();
        QVERIFY(!isShown(page, QStringLiteral("aboutLinkBadge:whatsNew")));
        QVERIFY(!isShown(page, QStringLiteral("aboutModuleBadge:testapp")));
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.problems()));
    }

    void theCreditsNameEachApp()
    {
        Window w;
        QVERIFY2(w.open(), qPrintable(w.problems()));
        w.controller.setCurrentPageId(QStringLiteral("about"));
        QTRY_VERIFY(w.page());
        QQuickItem* const button = findItem(w.page(), QStringLiteral("aboutLinkButton:credits"));
        QVERIFY(button);
        QVERIFY(QMetaObject::invokeMethod(button, "click"));
        QTRY_VERIFY(w.credits() && w.credits()->property("opened").toBool());
        QObject* const credits = w.credits();
        auto* const card = credits->property("contentItem").value<QQuickItem*>();

        QCOMPARE(textOf(card, QStringLiteral("title")), QStringLiteral("Credits"));
        QCOMPARE(textOf(card, QStringLiteral("creditsTeam")), QStringLiteral("Created by the Phosphor Works Team"));
        QCOMPARE(textOf(card, QStringLiteral("creditsInspiration")),
                 QStringLiteral("Snapping is inspired by FancyZones and scrolling by the niri compositor."));
        QCOMPARE(textOf(card, QStringLiteral("creditsStack")),
                 QStringLiteral("Built with Qt, KDE Frameworks, Vulkan and Wayland."));
        QCOMPARE(textOf(card, QStringLiteral("creditsApp:testapp")), QStringLiteral("TestApp"));
        QCOMPARE(textOf(card, QStringLiteral("creditsLicense:testapp")), QStringLiteral("GPL-3.0-or-later"));
        QCOMPARE(textOf(card, QStringLiteral("creditsApp:aliastest")), QStringLiteral("Alias App"));
        QVERIFY(isShown(card, QStringLiteral("creditsDocumentation:testapp")));
        QVERIFY(!isShown(card, QStringLiteral("creditsDocumentation:aliastest")));
        QVERIFY(isShown(card, QStringLiteral("creditsSource:aliastest")));

        credits->setProperty("openLinksExternally", false);
        QSignalSpy links(credits, SIGNAL(linkActivated(QString)));
        QVERIFY(QMetaObject::invokeMethod(findItem(card, QStringLiteral("creditsSource:testapp")), "click"));
        QVERIFY(QMetaObject::invokeMethod(findItem(card, QStringLiteral("creditsDocumentation:testapp")), "click"));
        QCOMPARE(links.size(), 2);
        QCOMPARE(links.at(0).at(0).toString(), QStringLiteral("https://example.org/testapp"));
        QCOMPARE(links.at(1).at(0).toString(), QStringLiteral("https://docs.example.org/testapp/"));
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.problems()));
    }

    // The narrowest window has room for the name of each app.
    void theCreditsCutNoNameInANarrowWindow()
    {
        Window w;
        QVERIFY2(w.open(), qPrintable(w.problems()));
        w.window->resize(w.window->minimumWidth(), 700);
        QTRY_COMPARE(w.window->contentItem()->width(), qreal(w.window->minimumWidth()));
        const QVariantList apps = suiteApps();
        QVERIFY(QMetaObject::invokeMethod(w.window, "showCredits", QVariant::fromValue(apps)));
        QTRY_VERIFY(w.credits() && w.credits()->property("opened").toBool());
        auto* const card = w.credits()->property("contentItem").value<QQuickItem*>();
        for (const QVariant& app : apps) {
            const QString name = app.toMap().value(QStringLiteral("name")).toString();
            QQuickItem* const row =
                findItem(card, QStringLiteral("creditsApp:") + app.toMap().value(QStringLiteral("id")).toString());
            QVERIFY2(row, qPrintable(name));
            QVERIFY2(!row->property("textCut").toBool(), qPrintable(name));
        }
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.problems()));
    }

    // The card has the keyboard when the dialog opens, and the arrow keys scroll its list.
    void theArrowKeysScrollTheCredits()
    {
        Window w;
        QVERIFY2(w.open(), qPrintable(w.problems()));
        QVERIFY(QTest::qWaitForWindowActive(w.window));
        QVariantList apps;
        for (int i = 0; i < 5; ++i) {
            apps.append(suiteApps());
        }
        QVERIFY(QMetaObject::invokeMethod(w.window, "showCredits", QVariant::fromValue(apps)));
        QTRY_VERIFY(w.credits() && w.credits()->property("opened").toBool());
        auto* const card = w.credits()->property("contentItem").value<QQuickItem*>();
        QQuickItem* list = findItem(card, QStringLiteral("creditsTeam"));
        while (list && !list->inherits("QQuickFlickable")) {
            list = list->parentItem();
        }
        QVERIFY(list);
        QCOMPARE(list->property("contentY").toReal(), 0.0);
        // The rows have no place yet when the dialog opens without a transition.
        QTRY_VERIFY(list->property("contentHeight").toReal() > list->height());
        QTest::keyClick(w.window, Qt::Key_Down);
        QVERIFY(list->property("contentY").toReal() > 0.0);
        QTest::keyClick(w.window, Qt::Key_Up);
        QCOMPARE(list->property("contentY").toReal(), 0.0);
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.problems()));
    }

    void theCreditsShowTheRingOnlyForTheKeyboard()
    {
        Window w;
        QVERIFY2(w.open(), qPrintable(w.problems()));
        QVERIFY(QTest::qWaitForWindowActive(w.window));
        w.controller.setCurrentPageId(QStringLiteral("about"));
        QTRY_VERIFY(w.page());
        QQuickItem* const button = findItem(w.page(), QStringLiteral("aboutLinkButton:credits"));
        QVERIFY(button);
        QVERIFY(QMetaObject::invokeMethod(button, "click"));
        QTRY_VERIFY(w.credits() && w.credits()->property("opened").toBool());
        QObject* const credits = w.credits();
        auto* const card = credits->property("contentItem").value<QQuickItem*>();
        QCOMPARE(ringsIn(card), QStringList());

        // One round of Tab stops at each button and at the card.
        QStringList stops;
        for (int i = 0; i < 10; ++i) {
            QTest::keyClick(w.window, Qt::Key_Tab);
            const QStringList rings = ringsIn(card);
            QCOMPARE(rings.size(), 1);
            if (stops.contains(rings.constFirst())) {
                break;
            }
            stops.append(rings.constFirst());
        }
        stops.sort();
        QCOMPARE(stops,
                 (QStringList{QStringLiteral("accept"), QStringLiteral("creditsCard"),
                              QStringLiteral("creditsDocumentation:testapp"), QStringLiteral("creditsSource:aliastest"),
                              QStringLiteral("creditsSource:testapp")}));

        QTest::keyClick(w.window, Qt::Key_Escape);
        QTRY_VERIFY(!credits->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(button, "click"));
        QTRY_VERIFY(credits->property("opened").toBool());
        QTest::keyClick(w.window, Qt::Key_Return);
        QTRY_VERIFY(!credits->property("visible").toBool());
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.problems()));
    }

    void pictures()
    {
        const QString directory = qEnvironmentVariable("FACET_ABOUT_PICTURES");
        if (directory.isEmpty()) {
            QSKIP("FACET_ABOUT_PICTURES names no directory for the pictures");
        }
        QVERIFY(QDir().mkpath(directory));
        const QVariantList all = suiteApps();
        for (const QString& scheme : {QStringLiteral("dark"), QStringLiteral("light")}) {
            Window w;
            QVERIFY2(w.open(), qPrintable(w.problems()));
            w.setScheme(scheme);
            w.window->resize(1100, 820);
            w.controller.setCurrentPageId(QStringLiteral("about"));
            QTRY_VERIFY(w.page());
            const auto save = [&w, &directory, &scheme](const QString& state) {
                // The fade of a popup and the change of the colors are over then.
                QTest::qWait(600);
                const QString path = QStringLiteral("%1/%2-%3.png").arg(directory, state, scheme);
                QVERIFY2(w.window->grabWindow().save(path), qPrintable(path));
            };
            save(QStringLiteral("about-unread"));
            QVERIFY(w.openNotes());
            save(QStringLiteral("whatsnew"));
            QVERIFY(w.notes()->setProperty("kind", QStringLiteral("fixed")));
            save(QStringLiteral("whatsnew-fixed"));
            QVERIFY(w.notes()->setProperty("kind", QString()));
            QVERIFY(w.notes()->setProperty("query", QStringLiteral("host")));
            save(QStringLiteral("whatsnew-search"));
            QVERIFY(w.notes()->setProperty("query", QStringLiteral("zed")));
            save(QStringLiteral("whatsnew-none"));
            QTest::keyClick(w.window, Qt::Key_Left, Qt::AltModifier);
            QTRY_VERIFY(!w.notes());
            save(QStringLiteral("about"));
            for (const auto& [state, apps] : {std::pair{QStringLiteral("credits-one"), all.first(1)},
                                              std::pair{QStringLiteral("credits-all"), all}}) {
                QVERIFY(QMetaObject::invokeMethod(w.window, "showCredits", QVariant::fromValue(apps)));
                QTRY_VERIFY(w.credits() && w.credits()->property("opened").toBool());
                save(state);
                QTest::keyClick(w.window, Qt::Key_Tab);
                QTest::keyClick(w.window, Qt::Key_Tab);
                save(state + QStringLiteral("-tab"));
                QTest::keyClick(w.window, Qt::Key_Escape);
                QTRY_VERIFY(!w.credits()->property("visible").toBool());
            }
        }
    }
};

int main(int argc, char* argv[])
{
    PhosphorPaths::applyQmlRuntimeFixes();
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    QGuiApplication app(argc, argv);
    QCoreApplication::setApplicationVersion(QStringLiteral("0.1.0"));
    TestAboutPage tc;
    return QTest::qExec(&tc, argc, argv);
}

#include "test_about_page.moc"
