// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_settings_host.cpp
 * @brief Tests the host tier of Facet (host/). Covers
 *        command-line deep links, address mapping, navigation, staged-edit
 *        discard on exit, and SingleInstanceSocket activation.
 *
 * The test links the host, phosphor-control, and phosphor-ipc, matching the
 * host firewall. It also links Qt6::DBus only to assert that the host claims
 * no D-Bus name.
 */

#include <hostcommandline.h>
#include <hostidentity.h>
#include <hostlaunchcontroller.h>
#include <settingshost.h>

#include <PhosphorControl/ApplicationController.h>
#include <PhosphorControl/ModuleHost.h>
#include <PhosphorControl/PageController.h>
#include <PhosphorControl/PageRegistry.h>
#include <PhosphorRegistry/PluginCatalog.h>

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLibraryInfo>
#include <QLocale>
#include <QPointer>
#include <QQuickStyle>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>
#include <QTimer>

#include <atomic>
#include <memory>

#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

namespace {

/// A page with no staged state.
class StubPage : public PhosphorControl::PageController
{
public:
    explicit StubPage(const QString& id, QObject* parent = nullptr)
        : PhosphorControl::PageController(id, parent)
    {
    }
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

/// A page with staged state, which counts its applies and discards.
class DirtyPage : public PhosphorControl::PageController
{
public:
    explicit DirtyPage(const QString& id, QObject* parent = nullptr)
        : PhosphorControl::PageController(id, parent)
    {
    }
    bool isDirty() const override
    {
        return m_dirty;
    }
    void apply() override
    {
        ++applies;
        setDirty(false);
    }
    void discard() override
    {
        ++discards;
        setDirty(false);
    }
    void setDirty(bool dirty)
    {
        if (dirty != m_dirty) {
            m_dirty = dirty;
            Q_EMIT dirtyChanged();
        }
    }

    int applies = 0;
    int discards = 0;

private:
    bool m_dirty = false;
};

/// A page whose first discard starts and never ends: it stays dirty and
/// emits no discardResult, as a D-Bus call that has no answer yet. Later
/// discards are synchronous.
class StallingPage : public DirtyPage
{
public:
    using DirtyPage::DirtyPage;
    void discard() override
    {
        if (++discards == 1) {
            return;
        }
        setDirty(false);
        Q_EMIT discardResult(true, QString());
    }
};

/// A page whose apply starts and never ends: it stays dirty and emits
/// no applyResult, as a D-Bus call that has no answer yet.
class StallingApplyPage : public DirtyPage
{
public:
    using DirtyPage::DirtyPage;
    void apply() override
    {
        ++applies;
    }
};

/// An application with the pages "first" and "second".
struct TwoPages
{
    PhosphorControl::ApplicationController app;
    TwoPages()
    {
        app.registerPage(new StubPage(QStringLiteral("first")), QString(), QStringLiteral("First"),
                         QUrl(QStringLiteral("qrc:/first.qml")));
        app.registerPage(new StubPage(QStringLiteral("second")), QString(), QStringLiteral("Second"),
                         QUrl(QStringLiteral("qrc:/second.qml")));
    }
};

/// Runs a secondary HostLaunchController::acquireOrForward() on a worker thread
/// while the main thread pumps events so the primary's SingleInstanceSocket
/// accepts and answers the call.
Facet::HostLaunchController::AcquireResult runSecondaryForward(const QString& socketPath, const QStringList& arguments,
                                                               const QString& activationToken)
{
    std::atomic<bool> done{false};
    Facet::HostLaunchController::AcquireResult result = Facet::HostLaunchController::AcquireResult::Failed;
    const std::unique_ptr<QThread> worker(QThread::create([&]() {
        Facet::HostLaunchController secondary(socketPath);
        result = secondary.acquireOrForward(arguments, activationToken, 100);
        done.store(true);
    }));
    worker->start();
    const bool finished = QTest::qWaitFor(
        [&done]() {
            return done.load();
        },
        5000);
    worker->wait();
    return finished ? result : Facet::HostLaunchController::AcquireResult::Failed;
}

/// Acquires an exclusive flock on @p path without listening on a socket,
/// simulating an existing primary that is exiting or unreachable.
int holdLockFile(const QString& path)
{
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (fd < 0) {
        return -1;
    }
    if (::flock(fd, LOCK_EX | LOCK_NB) != 0) {
        ::close(fd);
        return -1;
    }
    return fd;
}

} // namespace

class TestSettingsHost : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void deepLinkAddress_data()
    {
        QTest::addColumn<QString>("page");
        QTest::addColumn<QString>("setting");
        QTest::addColumn<QString>("section");
        QTest::addColumn<QString>("address");
        QTest::newRow("nothing") << QString() << QString() << QString() << QString();
        QTest::newRow("page") << QStringLiteral("tiling") << QString() << QString() << QStringLiteral("tiling");
        QTest::newRow("setting") << QStringLiteral("tiling") << QStringLiteral("gaps") << QString()
                                 << QStringLiteral("tiling#gaps");
        QTest::newRow("section") << QStringLiteral("tiling") << QString() << QStringLiteral("focus")
                                 << QStringLiteral("tiling#focus");
        QTest::newRow("setting before section") << QStringLiteral("tiling") << QStringLiteral("gaps")
                                                << QStringLiteral("focus") << QStringLiteral("tiling#gaps");
        QTest::newRow("anchor without page") << QString() << QStringLiteral("gaps") << QString() << QString();
    }

    /// --page, --setting and --section make one address. An anchor without a
    /// page cannot open, so it gives no address.
    void deepLinkAddress()
    {
        QFETCH(QString, page);
        QFETCH(QString, setting);
        QFETCH(QString, section);
        QFETCH(QString, address);
        if (page.isEmpty() && !(setting.isEmpty() && section.isEmpty())) {
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("it requires --page")));
        }
        QCOMPARE(Facet::deepLinkAddress(page, setting, section), address);
    }

    /// The parser reads the short and long forms, including --module, and keeps
    /// the options that the app adds.
    void commandLine_readsTheDeepLinkAndTheAppOptions()
    {
        Facet::HostCommandLine commandLine(QStringLiteral("Test"));
        const QCommandLineOption appOption(QStringLiteral("check-pages"));
        commandLine.parser().addOption(appOption);
        QVERIFY(commandLine.parser().parse({QStringLiteral("program"), QStringLiteral("-p"), QStringLiteral("tiling"),
                                            QStringLiteral("--section"), QStringLiteral("focus"),
                                            QStringLiteral("--check-pages")}));
        QCOMPARE(commandLine.address(), QStringLiteral("tiling#focus"));
        QCOMPARE(commandLine.module(), QString());
        QVERIFY(commandLine.parser().isSet(appOption));
    }

    void deepLinkAddressWithModule_data()
    {
        QTest::addColumn<QString>("module");
        QTest::addColumn<QString>("page");
        QTest::addColumn<QString>("setting");
        QTest::addColumn<QString>("section");
        QTest::addColumn<QString>("address");
        QTest::newRow("module alone") << QStringLiteral("placement") << QString() << QString() << QString()
                                      << QStringLiteral("@module/placement");
        QTest::newRow("module and unqualified page") << QStringLiteral("placement") << QStringLiteral("general")
                                                     << QString() << QString() << QStringLiteral("placement:general");
        QTest::newRow("module and already qualified page")
            << QStringLiteral("placement") << QStringLiteral("other:about") << QString() << QString()
            << QStringLiteral("other:about");
        QTest::newRow("module page and setting")
            << QStringLiteral("placement") << QStringLiteral("tiling") << QStringLiteral("gaps") << QString()
            << QStringLiteral("placement:tiling#gaps");
        QTest::newRow("module page and section") << QStringLiteral("placement") << QStringLiteral("tiling") << QString()
                                                 << QStringLiteral("focus") << QStringLiteral("placement:tiling#focus");
        QTest::newRow("module and anchor without page")
            << QStringLiteral("placement") << QString() << QStringLiteral("gaps") << QString()
            << QStringLiteral("@module/placement");
    }

    /// --module alone encodes a module deep link; combined with an unqualified
    /// --page it qualifies the page id as <module>:<page> with any anchor.
    void deepLinkAddressWithModule()
    {
        QFETCH(QString, module);
        QFETCH(QString, page);
        QFETCH(QString, setting);
        QFETCH(QString, section);
        QFETCH(QString, address);
        if (page.isEmpty() && !(setting.isEmpty() && section.isEmpty())) {
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("it requires --page")));
        }
        QCOMPARE(Facet::deepLinkAddress(module, page, setting, section), address);
    }

    /// HostCommandLine parses --module / -m alone and combined with --page and
    /// --setting.
    void commandLine_readsModuleOption()
    {
        {
            Facet::HostCommandLine commandLine(QStringLiteral("Facet"));
            QVERIFY(
                commandLine.parse({QStringLiteral("facet"), QStringLiteral("--module"), QStringLiteral("lambent")}));
            QCOMPARE(commandLine.module(), QStringLiteral("lambent"));
            QCOMPARE(commandLine.address(), QStringLiteral("@module/lambent"));
        }
        {
            Facet::HostCommandLine commandLine(QStringLiteral("Facet"));
            QVERIFY(commandLine.parse({QStringLiteral("facet"), QStringLiteral("-m"), QStringLiteral("placement"),
                                       QStringLiteral("--page"), QStringLiteral("general"), QStringLiteral("-s"),
                                       QStringLiteral("theme")}));
            QCOMPARE(commandLine.module(), QStringLiteral("placement"));
            QCOMPARE(commandLine.address(), QStringLiteral("placement:general#theme"));
        }
    }

    /// navigateTo("@module/<id>") opens the module's first visible page in
    /// pagesInTreeOrder() respecting current mode, falling back to !advanced
    /// via allowedInMode(), and falls back to @refused/<id> if registered.
    void navigateTo_moduleResolvesFirstVisiblePageAndModeFallback()
    {
        PhosphorControl::ApplicationController app;
        auto* registry = app.registry();
        // Module group node (no QML)
        app.registerPage(new StubPage(QStringLiteral("alpha")), QString(), QStringLiteral("Alpha"), QUrl());
        // Hidden page first (must be skipped)
        app.registerPage(new StubPage(QStringLiteral("alpha:hidden")), QStringLiteral("alpha"),
                         QStringLiteral("Hidden"), QUrl(QStringLiteral("qrc:/hidden.qml")));
        registry->setPageHidden(QStringLiteral("alpha:hidden"), true);
        // Advanced-only page
        app.registerPage(new StubPage(QStringLiteral("alpha:adv")), QStringLiteral("alpha"), QStringLiteral("Advanced"),
                         QUrl(QStringLiteral("qrc:/adv.qml")), QString(), false, false,
                         PhosphorControl::PageRegistry::PageVisibility::AdvancedOnly);
        // Simple-only page
        app.registerPage(new StubPage(QStringLiteral("alpha:simple")), QStringLiteral("alpha"),
                         QStringLiteral("Simple"), QUrl(QStringLiteral("qrc:/simple.qml")), QString(), false, false,
                         PhosphorControl::PageRegistry::PageVisibility::SimpleOnly);
        // Module with only an advanced-only page (tests !advanced fallback)
        app.registerPage(new StubPage(QStringLiteral("beta:only-adv")), QString(), QStringLiteral("Beta Adv"),
                         QUrl(QStringLiteral("qrc:/beta.qml")), QString(), false, false,
                         PhosphorControl::PageRegistry::PageVisibility::AdvancedOnly);
        // Refused module diagnostic page
        app.registerPage(new StubPage(PhosphorControl::ModuleHost::refusedPageId(QStringLiteral("broken"))), QString(),
                         QStringLiteral("Broken"), QUrl(QStringLiteral("qrc:/refused.qml")));
        // Hidden refused module diagnostic page (must not be returned)
        const QString hiddenRefusedId = PhosphorControl::ModuleHost::refusedPageId(QStringLiteral("hidden-broken"));
        app.registerPage(new StubPage(hiddenRefusedId), QString(), QStringLiteral("Hidden Broken"),
                         QUrl(QStringLiteral("qrc:/refused.qml")));
        registry->setPageHidden(hiddenRefusedId, true);
        // Hidden parent with a child that is not directly hidden
        app.registerPage(new StubPage(QStringLiteral("gamma")), QString(), QStringLiteral("Gamma"), QUrl());
        registry->setPageHidden(QStringLiteral("gamma"), true);
        app.registerPage(new StubPage(QStringLiteral("gamma:under-hidden")), QStringLiteral("gamma"),
                         QStringLiteral("Under Hidden"), QUrl(QStringLiteral("qrc:/gamma-hidden.qml")));
        app.registerPage(new StubPage(QStringLiteral("gamma:visible")), QString(), QStringLiteral("Visible"),
                         QUrl(QStringLiteral("qrc:/gamma-visible.qml")));

        Facet::SettingsHost host(&app);

        // Simple mode: alpha picks alpha:simple; beta falls back to beta:only-adv
        // and flips showAdvanced to true so the target page is reachable.
        registry->setShowAdvanced(false);
        QCOMPARE(host.firstPageForModule(QStringLiteral("alpha")), QStringLiteral("alpha:simple"));
        host.navigateTo(QStringLiteral("@module/alpha"));
        QCOMPARE(app.currentPageId(), QStringLiteral("alpha:simple"));
        QVERIFY(!registry->showAdvanced());

        QCOMPARE(host.firstPageForModule(QStringLiteral("beta")), QStringLiteral("beta:only-adv"));
        host.navigateTo(QStringLiteral("@module/beta"));
        QCOMPARE(app.currentPageId(), QStringLiteral("beta:only-adv"));
        QVERIFY(registry->showAdvanced());

        // Advanced mode: alpha picks alpha:adv; navigating directly to a
        // simple-only page flips showAdvanced back to false.
        registry->setShowAdvanced(true);
        QCOMPARE(host.firstPageForModule(QStringLiteral("alpha")), QStringLiteral("alpha:adv"));
        host.navigateTo(QStringLiteral("@module/alpha"));
        QCOMPARE(app.currentPageId(), QStringLiteral("alpha:adv"));
        QVERIFY(registry->showAdvanced());

        host.navigateTo(QStringLiteral("alpha:simple"));
        QCOMPARE(app.currentPageId(), QStringLiteral("alpha:simple"));
        QVERIFY(!registry->showAdvanced());

        // Hidden parent hides its descendants even when the child itself is
        // not marked hidden; firstPageForModule skips to the visible sibling.
        QCOMPARE(host.firstPageForModule(QStringLiteral("gamma")), QStringLiteral("gamma:visible"));
        registry->setPageHidden(QStringLiteral("gamma:visible"), true);
        QCOMPARE(host.firstPageForModule(QStringLiteral("gamma")), QString());

        // Refused module: falls back to @refused/broken when visible, but
        // skips a hidden @refused/hidden-broken page.
        const QString refusedId = PhosphorControl::ModuleHost::refusedPageId(QStringLiteral("broken"));
        QCOMPARE(host.firstPageForModule(QStringLiteral("broken")), refusedId);
        host.navigateTo(QStringLiteral("@module/broken"));
        QCOMPARE(app.currentPageId(), refusedId);
        QCOMPARE(host.firstPageForModule(QStringLiteral("hidden-broken")), QString());

        // Unknown module warns and keeps the current page unchanged.
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("No navigable page found for module")));
        host.navigateTo(QStringLiteral("@module/missing"));
        QCOMPARE(app.currentPageId(), refusedId);
    }

    /// Qualified "<module>:<legacy-alias>#anchor" resolves the unqualified
    /// alias only when the alias target belongs to the requested module, never
    /// across module boundaries.
    void navigateTo_qualifiedAliasFallbackRespectsModuleBoundary()
    {
        QVERIFY(QDir().mkpath(QStringLiteral(P_MODULE_STAGING_DIR)));
        QTemporaryDir staging(QStringLiteral(P_MODULE_STAGING_DIR "/alias-plugins-XXXXXX"));
        QVERIFY(staging.isValid());
        const QString controlDir = staging.filePath(QStringLiteral("control"));
        QVERIFY(QDir().mkpath(controlDir));
        const QString targetPath = controlDir + QStringLiteral("/aliastest.so");
        const QString sourcePath = QStringLiteral(P_ALIAS_MODULE_PLUGIN);
        QVERIFY(::link(QFile::encodeName(sourcePath).constData(), QFile::encodeName(targetPath).constData()) == 0
                || QFile::copy(sourcePath, targetPath));
        const QFileDevice::Permissions mode = QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner
            | QFileDevice::ReadGroup | QFileDevice::ExeGroup | QFileDevice::ReadOther | QFileDevice::ExeOther;
        QVERIFY(QFile::setPermissions(controlDir, mode));
        QVERIFY(QFile::setPermissions(targetPath, mode));

        PhosphorControl::ApplicationController app;
        Facet::SettingsHost host(&app);
        host.modules()->setSearchPaths({{controlDir, PhosphorRegistry::PluginOrigin::Development}});
        host.modules()->setSentinelPath(staging.filePath(QStringLiteral("control-loading")));
        host.modules()->setLiveReload(false);
        host.modules()->setLocale(QLocale::c());
        host.modules()->start();
        QVERIFY(host.modules()->isPrepared(QStringLiteral("aliastest")));

        QStringList opened;
        host.setNavigator([&opened](const QString& address) {
            opened.append(address);
        });

        // Unqualified alias + anchor still resolves.
        host.navigateTo(QStringLiteral("legacy-alias#anchor"));
        // Same-module qualified alias + anchor resolves within aliastest.
        host.navigateTo(QStringLiteral("aliastest:legacy-alias#anchor"));
        // Cross-module qualified alias does NOT cross into aliastest.
        host.navigateTo(QStringLiteral("other:legacy-alias#anchor"));

        QCOMPARE(opened,
                 (QStringList{QStringLiteral("aliastest:target#anchor"), QStringLiteral("aliastest:target#anchor"),
                              QStringLiteral("other:legacy-alias#anchor")}));
    }

    /// The default navigator opens the page in the ApplicationController and
    /// hands it the anchor.
    void navigateTo_opensThePageAndHandsItTheAnchor()
    {
        TwoPages pages;
        Facet::SettingsHost host(&pages.app);
        QCOMPARE(host.controller(), &pages.app);
        host.navigateTo(QStringLiteral("second#gaps"));
        QCOMPARE(pages.app.currentPageId(), QStringLiteral("second"));
        QCOMPARE(pages.app.takePendingAnchor(QStringLiteral("second")), QStringLiteral("gaps"));

        host.navigateTo(QStringLiteral("first"));
        QCOMPARE(pages.app.currentPageId(), QStringLiteral("first"));
        QCOMPARE(pages.app.takePendingAnchor(QStringLiteral("first")), QString());
    }

    /// The navigator of the app replaces the default, an empty address
    /// reaches no navigator, and an empty navigator restores the default.
    void navigateTo_usesTheNavigatorOfTheApp()
    {
        TwoPages pages;
        Facet::SettingsHost host(&pages.app);
        QStringList opened;
        host.setNavigator([&opened](const QString& address) {
            opened.append(address);
        });
        host.navigateTo(QStringLiteral("second#gaps"));
        host.navigateTo(QString());
        QCOMPARE(opened, QStringList{QStringLiteral("second#gaps")});
        QCOMPARE(pages.app.currentPageId(), QString());

        host.setNavigator({});
        host.navigateTo(QStringLiteral("second"));
        QCOMPARE(pages.app.currentPageId(), QStringLiteral("second"));
    }

    /// The map of the app turns each address into the one that opens, before
    /// the navigator gets it, also for a deep link of a second launch. An
    /// empty map passes each address as it is.
    void addressMap_rewritesEachAddress()
    {
        TwoPages pages;
        Facet::SettingsHost host(&pages.app);
        host.setAddressMap([](const QString& address) {
            return address == QStringLiteral("old") ? QStringLiteral("second#gaps") : address;
        });
        host.navigateTo(QStringLiteral("old"));
        QCOMPARE(pages.app.currentPageId(), QStringLiteral("second"));
        QCOMPARE(pages.app.takePendingAnchor(QStringLiteral("second")), QStringLiteral("gaps"));
        host.navigateTo(QStringLiteral("first"));
        QCOMPARE(pages.app.currentPageId(), QStringLiteral("first"));

        QStringList opened;
        host.setNavigator([&opened](const QString& address) {
            opened.append(address);
        });
        host.navigateTo(QStringLiteral("old"));
        QCOMPARE(opened, QStringList{QStringLiteral("second#gaps")});

        host.setAddressMap({});
        host.navigateTo(QStringLiteral("old"));
        QCOMPARE(opened, (QStringList{QStringLiteral("second#gaps"), QStringLiteral("old")}));
    }

    /// The host goes before the ApplicationController. It discards the
    /// staged edits then, so that the config backends of the modules, which
    /// go with the controller, do not save them.
    void destroyingTheHost_discardsTheStagedEdits()
    {
        PhosphorControl::ApplicationController app;
        auto* page = new DirtyPage(QStringLiteral("first"));
        app.registerPage(page, QString(), QStringLiteral("First"), QUrl(QStringLiteral("qrc:/first.qml")));
        {
            Facet::SettingsHost host(&app);
            page->setDirty(true);
            QVERIFY(app.isDirty());
        }
        QCOMPARE(page->discards, 1);
        QCOMPARE(page->applies, 0);
        QVERIFY(!app.isDirty());
    }

    /// A quit that does not come from the window, such as one that the end
    /// of the session asks for, discards the staged edits too, before the
    /// event loop returns.
    void quit_discardsTheStagedEdits()
    {
        PhosphorControl::ApplicationController app;
        auto* page = new DirtyPage(QStringLiteral("first"));
        app.registerPage(page, QString(), QStringLiteral("First"), QUrl(QStringLiteral("qrc:/first.qml")));
        Facet::SettingsHost host(&app);
        page->setDirty(true);
        QTimer::singleShot(0, qApp, &QCoreApplication::quit);
        QCoreApplication::exec();
        QCOMPARE(page->discards, 1);
        QCOMPARE(page->applies, 0);
        QVERIFY(!app.isDirty());
    }

    /// A Discard of the footer can still wait for a domain when the app
    /// ends. The host stops that batch and discards again, so that the config
    /// backends do not save the edits.
    void destroyingTheHost_discardsWhileADiscardWaits()
    {
        PhosphorControl::ApplicationController app;
        auto* page = new StallingPage(QStringLiteral("first"));
        app.registerPage(page, QString(), QStringLiteral("First"), QUrl(QStringLiteral("qrc:/first.qml")));
        {
            Facet::SettingsHost host(&app);
            page->setDirty(true);
            app.discardAllAsync();
            QVERIFY(app.isDiscarding());
            QVERIFY(app.isDirty());
        }
        QCOMPARE(page->discards, 2);
        QVERIFY(!app.isDiscarding());
        QVERIFY(!app.isDirty());
    }

    /// A Save can still wait for a domain when the app ends. The host stops
    /// that batch and discards, so that the config backends do not save the
    /// rest of the edits.
    void destroyingTheHost_discardsWhileASaveWaits()
    {
        PhosphorControl::ApplicationController app;
        auto* page = new StallingApplyPage(QStringLiteral("first"));
        app.registerPage(page, QString(), QStringLiteral("First"), QUrl(QStringLiteral("qrc:/first.qml")));
        {
            Facet::SettingsHost host(&app);
            page->setDirty(true);
            app.applyAllAsync();
            QVERIFY(app.isApplying());
            QVERIFY(app.isDirty());
        }
        QCOMPARE(page->applies, 1);
        QCOMPARE(page->discards, 1);
        QVERIFY(!app.isApplying());
        QVERIFY(!app.isDirty());
    }

    /// The host holds a ModuleHost over its ApplicationController, and
    /// defaultStartAddress() picks the first visible page with QML.
    void modules_isOverTheController()
    {
        TwoPages pages;
        Facet::SettingsHost host(&pages.app);
        QVERIFY(host.modules() != nullptr);
        QCOMPARE(host.modules()->parent(), &host);
        QCOMPARE(host.property("modules").value<PhosphorControl::ModuleHost*>(), host.modules());
        QCOMPARE(host.defaultStartAddress(), QStringLiteral("first"));
    }

    /// Primary creates missing parent directories, registers no D-Bus service,
    /// and receives forwarded arguments and XDG activation tokens from a
    /// secondary launch over SingleInstanceSocket.
    void hostLaunchController_primaryAndSecondaryForwardArgsAndToken()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString socketPath = dir.filePath(QStringLiteral("nested/dir/settings.sock"));

        QStringList opened;
        QStringList tokens;
        Facet::HostLaunchController primary(socketPath, [&opened](const QString& address) {
            opened.append(address);
        });
        primary.setActivationHandler([&tokens](const QString& token) {
            tokens.append(token);
        });

        QCOMPARE(primary.acquireOrForward({QStringLiteral("facet")}),
                 Facet::HostLaunchController::AcquireResult::Primary);

        if (QDBusConnection::sessionBus().isConnected() && QDBusConnection::sessionBus().interface()) {
            QVERIFY(
                !QDBusConnection::sessionBus().interface()->isServiceRegistered(QString(Facet::HostIdentity::AppId)));
        }

        const auto secondaryResult =
            runSecondaryForward(socketPath,
                                {QStringLiteral("facet"), QStringLiteral("--page"), QStringLiteral("second"),
                                 QStringLiteral("--setting"), QStringLiteral("gaps")},
                                QStringLiteral("xdg-token-42"));
        QCOMPARE(secondaryResult, Facet::HostLaunchController::AcquireResult::Forwarded);
        QTRY_COMPARE(opened, QStringList{QStringLiteral("second#gaps")});
        QCOMPARE(tokens, QStringList{QStringLiteral("xdg-token-42")});

        // Forwarding --module alone and --module with --page / --setting.
        QCOMPARE(runSecondaryForward(socketPath,
                                     {QStringLiteral("facet"), QStringLiteral("--module"), QStringLiteral("placement")},
                                     QStringLiteral("xdg-token-43")),
                 Facet::HostLaunchController::AcquireResult::Forwarded);
        QTRY_COMPARE(opened, (QStringList{QStringLiteral("second#gaps"), QStringLiteral("@module/placement")}));

        QCOMPARE(runSecondaryForward(socketPath,
                                     {QStringLiteral("facet"), QStringLiteral("--module"), QStringLiteral("placement"),
                                      QStringLiteral("--page"), QStringLiteral("general"), QStringLiteral("--setting"),
                                      QStringLiteral("theme")},
                                     QStringLiteral("xdg-token-44")),
                 Facet::HostLaunchController::AcquireResult::Forwarded);
        QTRY_COMPARE(opened,
                     (QStringList{QStringLiteral("second#gaps"), QStringLiteral("@module/placement"),
                                  QStringLiteral("placement:general#theme")}));
        QCOMPARE(tokens,
                 (QStringList{QStringLiteral("xdg-token-42"), QStringLiteral("xdg-token-43"),
                              QStringLiteral("xdg-token-44")}));
    }

    /// The primary handles empty, anchor-only, help/version, and malformed
    /// secondary launches without crashing or misnavigating.
    void hostLaunchController_handlesEmptyAnchorOnlyAndMalformedArgs()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString socketPath = dir.filePath(QStringLiteral("args.sock"));

        QStringList opened;
        QStringList tokens;
        Facet::HostLaunchController primary(socketPath, [&opened](const QString& address) {
            opened.append(address);
        });
        primary.setActivationHandler([&tokens](const QString& token) {
            tokens.append(token);
        });
        QCOMPARE(primary.acquireOrForward({QStringLiteral("facet")}),
                 Facet::HostLaunchController::AcquireResult::Primary);

        // Plain relaunch with no --page raises the window without changing pages.
        QCOMPARE(runSecondaryForward(socketPath, {QStringLiteral("facet")}, QStringLiteral("tok-plain")),
                 Facet::HostLaunchController::AcquireResult::Forwarded);
        QTRY_COMPARE(tokens, QStringList{QStringLiteral("tok-plain")});
        QVERIFY(opened.isEmpty());

        // Anchor without --page warns and raises without changing pages.
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("it requires --page")));
        QCOMPARE(runSecondaryForward(socketPath,
                                     {QStringLiteral("facet"), QStringLiteral("--setting"), QStringLiteral("gaps")},
                                     QStringLiteral("tok-anchor")),
                 Facet::HostLaunchController::AcquireResult::Forwarded);
        QTRY_COMPARE(tokens, (QStringList{QStringLiteral("tok-plain"), QStringLiteral("tok-anchor")}));
        QVERIFY(opened.isEmpty());

        // Forwarded --help, -h, --version, and -v log warnings without acting.
        for (const QString& flag :
             {QStringLiteral("--help"), QStringLiteral("-h"), QStringLiteral("--version"), QStringLiteral("-v")}) {
            QTest::ignoreMessage(QtWarningMsg,
                                 QRegularExpression(QStringLiteral("Ignoring forwarded --help or --version request")));
            QCOMPARE(runSecondaryForward(socketPath, {QStringLiteral("facet"), flag}, QStringLiteral("tok-meta")),
                     Facet::HostLaunchController::AcquireResult::Forwarded);
        }

        // Malformed arguments log a warning and do not navigate or raise.
        QTest::ignoreMessage(QtWarningMsg,
                             QRegularExpression(QStringLiteral("Ignoring invalid forwarded settings arguments")));
        QCOMPARE(runSecondaryForward(socketPath, {QStringLiteral("facet"), QStringLiteral("--unknown-option")},
                                     QStringLiteral("tok-bad")),
                 Facet::HostLaunchController::AcquireResult::Forwarded);

        // Deterministic FIFO sentinel confirms earlier bad requests ran and
        // produced neither navigation nor window activation.
        QCOMPARE(runSecondaryForward(socketPath, {QStringLiteral("facet")}, QStringLiteral("tok-after-bad")),
                 Facet::HostLaunchController::AcquireResult::Forwarded);
        QTRY_COMPARE(
            tokens,
            (QStringList{QStringLiteral("tok-plain"), QStringLiteral("tok-anchor"), QStringLiteral("tok-after-bad")}));
        QVERIFY(opened.isEmpty());
    }

    /// Activations that arrive before setNavigator() stay parked and deliver
    /// once the caller attaches a navigator.
    void hostLaunchController_deliversParkedActivationWhenNavigatorAttaches()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString socketPath = dir.filePath(QStringLiteral("parked.sock"));

        QStringList opened;
        QStringList tokens;
        Facet::HostLaunchController primary(socketPath);
        primary.setActivationHandler([&tokens](const QString& token) {
            tokens.append(token);
        });
        QCOMPARE(primary.acquireOrForward({QStringLiteral("facet")}),
                 Facet::HostLaunchController::AcquireResult::Primary);

        QCOMPARE(runSecondaryForward(socketPath,
                                     {QStringLiteral("facet"), QStringLiteral("--page"), QStringLiteral("second"),
                                      QStringLiteral("--setting"), QStringLiteral("gaps")},
                                     QStringLiteral("tok-parked")),
                 Facet::HostLaunchController::AcquireResult::Forwarded);
        QCoreApplication::processEvents();
        QVERIFY(opened.isEmpty());
        QVERIFY(tokens.isEmpty());

        primary.setNavigator([&opened](const QString& address) {
            opened.append(address);
        });
        QCOMPARE(opened, QStringList{QStringLiteral("second#gaps")});
        QCOMPARE(tokens, QStringList{QStringLiteral("tok-parked")});
    }

    /// acquireOrForward() retries when another process holds the lock without
    /// a socket. It returns Primary after the lock releases, or Failed while
    /// the holder stays unreachable.
    void hostLaunchController_retriesOnExitingPrimaryAndFailsWhenHeld()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        // Exiting holder releases the lock while activate() times out.
        const QString retrySocket = dir.filePath(QStringLiteral("retry.sock"));
        const int retryFd = holdLockFile(retrySocket + QStringLiteral(".lock"));
        QVERIFY(retryFd >= 0);
        const std::unique_ptr<QThread> releaser(QThread::create([retryFd]() {
            QThread::msleep(200);
            ::close(retryFd);
        }));
        releaser->start();
        const auto joinReleaser = qScopeGuard([&releaser]() {
            releaser->wait();
        });
        Facet::HostLaunchController recovered(retrySocket);
        QCOMPARE(recovered.acquireOrForward({QStringLiteral("facet")}, QString(), 2000),
                 Facet::HostLaunchController::AcquireResult::Primary);

        // Unreachable holder keeps the lock past retryWaitMs.
        const QString heldSocket = dir.filePath(QStringLiteral("held.sock"));
        const int heldFd = holdLockFile(heldSocket + QStringLiteral(".lock"));
        QVERIFY(heldFd >= 0);
        const auto closeHeld = qScopeGuard([heldFd]() {
            ::close(heldFd);
        });
        Facet::HostLaunchController blocked(heldSocket);
        QCOMPARE(blocked.acquireOrForward({QStringLiteral("facet")}, QString(), 50),
                 Facet::HostLaunchController::AcquireResult::Failed);
    }

    /// A second claimInstance() call on the same SettingsHost keeps Primary
    /// ownership and still receives forwarded deep links.
    void claimInstance_twiceKeepsPrimaryAndReceivesDeepLink()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString socketPath = dir.filePath(QStringLiteral("host.sock"));

        TwoPages pages;
        Facet::SettingsHost host(&pages.app);
        QStringList opened;
        host.setNavigator([&opened](const QString& address) {
            opened.append(address);
        });
        QCOMPARE(host.claimInstance({QStringLiteral("facet")}, QString(), socketPath),
                 Facet::HostLaunchController::AcquireResult::Primary);
        QCOMPARE(host.claimInstance({QStringLiteral("facet")}, QString(), socketPath),
                 Facet::HostLaunchController::AcquireResult::Primary);

        QCOMPARE(runSecondaryForward(
                     socketPath, {QStringLiteral("facet"), QStringLiteral("-p"), QStringLiteral("first")}, QString()),
                 Facet::HostLaunchController::AcquireResult::Forwarded);
        QTRY_COMPARE(opened, QStringList{QStringLiteral("first")});
    }

    /// defaultStyleForImportPaths() selects org.kde.desktop only when a path
    /// contains an org/kde/desktop/qmldir file, and falls back to Fusion
    /// otherwise.
    void defaultStyleForImportPaths_selectsDesktopStyleOrFusion()
    {
        QCOMPARE(Facet::SettingsHost::defaultStyleForImportPaths({}), QStringLiteral("Fusion"));

        QTemporaryDir emptyDir;
        QVERIFY(emptyDir.isValid());
        QCOMPARE(Facet::SettingsHost::defaultStyleForImportPaths({QString(), emptyDir.path()}),
                 QStringLiteral("Fusion"));

        // A directory named qmldir is not a qmldir file.
        QTemporaryDir dirOnly;
        QVERIFY(dirOnly.isValid());
        QVERIFY(QDir(dirOnly.path()).mkpath(QStringLiteral("org/kde/desktop/qmldir")));
        QCOMPARE(Facet::SettingsHost::defaultStyleForImportPaths({dirOnly.path()}), QStringLiteral("Fusion"));

        // A real org/kde/desktop/qmldir file triggers org.kde.desktop.
        QTemporaryDir desktopDir;
        QVERIFY(desktopDir.isValid());
        QVERIFY(QDir(desktopDir.path()).mkpath(QStringLiteral("org/kde/desktop")));
        QFile qmldir(QDir(desktopDir.path()).filePath(QStringLiteral("org/kde/desktop/qmldir")));
        QVERIFY(qmldir.open(QIODevice::WriteOnly));
        qmldir.write("module org.kde.desktop\n");
        qmldir.close();
        QCOMPARE(Facet::SettingsHost::defaultStyleForImportPaths({emptyDir.path(), desktopDir.path()}),
                 QStringLiteral("org.kde.desktop"));
    }

    /// setUpStyle() leaves QT_QUICK_CONTROLS_STYLE overrides alone and probes
    /// Qt's QML import paths (including NIXPKGS_QT6_QML_IMPORT_PATH) for
    /// org/kde/desktop/qmldir when unset, falling back to Fusion when absent.
    void setUpStyle_respectsEnvOverrideAndProbesImportPaths()
    {
        struct EnvRestore
        {
            const char* name;
            bool hadValue;
            QByteArray value;
        };
        const QList<EnvRestore> saved{
            {"QT_QUICK_CONTROLS_STYLE", qEnvironmentVariableIsSet("QT_QUICK_CONTROLS_STYLE"),
             qgetenv("QT_QUICK_CONTROLS_STYLE")},
            {"QML_IMPORT_PATH", qEnvironmentVariableIsSet("QML_IMPORT_PATH"), qgetenv("QML_IMPORT_PATH")},
            {"NIXPKGS_QT6_QML_IMPORT_PATH", qEnvironmentVariableIsSet("NIXPKGS_QT6_QML_IMPORT_PATH"),
             qgetenv("NIXPKGS_QT6_QML_IMPORT_PATH")},
            {"QML2_IMPORT_PATH", qEnvironmentVariableIsSet("QML2_IMPORT_PATH"), qgetenv("QML2_IMPORT_PATH")},
        };
        const QString priorStyle = QQuickStyle::name();
        const auto restore = qScopeGuard([&saved, &priorStyle]() {
            for (const EnvRestore& entry : saved) {
                if (entry.hadValue) {
                    qputenv(entry.name, entry.value);
                } else {
                    qunsetenv(entry.name);
                }
            }
            if (!priorStyle.isEmpty()) {
                QQuickStyle::setStyle(priorStyle);
            }
        });

        // styleImportPaths() follows Qt's import search order:
        // QML_IMPORT_PATH, NIXPKGS_QT6_QML_IMPORT_PATH, QML2_IMPORT_PATH,
        // then QLibraryInfo::QmlImportsPath.
        const QString qtImports = QLibraryInfo::path(QLibraryInfo::QmlImportsPath);
        qputenv("QML_IMPORT_PATH", "/p/qml1");
        qputenv("NIXPKGS_QT6_QML_IMPORT_PATH", "/p/nix1:/p/nix2");
        qputenv("QML2_IMPORT_PATH", "/p/qml2");
        QStringList expectedPaths{
            QStringLiteral("/p/qml1"),
            QStringLiteral("/p/nix1"),
            QStringLiteral("/p/nix2"),
            QStringLiteral("/p/qml2"),
        };
        if (!qtImports.isEmpty()) {
            expectedPaths.append(qtImports);
        }
        QCOMPARE(Facet::SettingsHost::styleImportPaths(), expectedPaths);

        // Explicit QT_QUICK_CONTROLS_STYLE override: setUpStyle() returns early
        // without changing the active QQuickStyle.
        QQuickStyle::setStyle(QStringLiteral("Basic"));
        qputenv("QT_QUICK_CONTROLS_STYLE", "Material");
        Facet::SettingsHost::setUpStyle();
        QCOMPARE(QQuickStyle::name(), QStringLiteral("Basic"));

        // Unset override with no extra QML import paths: picks org.kde.desktop
        // iff Qt's own QmlImportsPath holds org/kde/desktop/qmldir, else Fusion.
        qunsetenv("QT_QUICK_CONTROLS_STYLE");
        qunsetenv("QML_IMPORT_PATH");
        qunsetenv("NIXPKGS_QT6_QML_IMPORT_PATH");
        qunsetenv("QML2_IMPORT_PATH");
        Facet::SettingsHost::setUpStyle();
        const bool systemHasDesktopStyle = !qtImports.isEmpty()
            && QFileInfo(QDir(qtImports).filePath(QStringLiteral("org/kde/desktop/qmldir"))).isFile();
        QCOMPARE(QQuickStyle::name(),
                 systemHasDesktopStyle ? QStringLiteral("org.kde.desktop") : QStringLiteral("Fusion"));

        // QML_IMPORT_PATH, NIXPKGS_QT6_QML_IMPORT_PATH, and QML2_IMPORT_PATH
        // are probed with QDir::listSeparator().
        QTemporaryDir emptyDir;
        QTemporaryDir desktopDir;
        QVERIFY(emptyDir.isValid());
        QVERIFY(desktopDir.isValid());
        QVERIFY(QDir(desktopDir.path()).mkpath(QStringLiteral("org/kde/desktop")));
        QFile qmldir(QDir(desktopDir.path()).filePath(QStringLiteral("org/kde/desktop/qmldir")));
        QVERIFY(qmldir.open(QIODevice::WriteOnly));
        qmldir.write("module org.kde.desktop\n");
        qmldir.close();

        const QString joined = emptyDir.path() + QDir::listSeparator() + desktopDir.path();
        QQuickStyle::setStyle(QStringLiteral("Basic"));
        qputenv("QML_IMPORT_PATH", joined.toLocal8Bit());
        qunsetenv("NIXPKGS_QT6_QML_IMPORT_PATH");
        qunsetenv("QML2_IMPORT_PATH");
        Facet::SettingsHost::setUpStyle();
        QCOMPARE(QQuickStyle::name(), QStringLiteral("org.kde.desktop"));

        QQuickStyle::setStyle(QStringLiteral("Basic"));
        qunsetenv("QML_IMPORT_PATH");
        qputenv("NIXPKGS_QT6_QML_IMPORT_PATH", joined.toLocal8Bit());
        qunsetenv("QML2_IMPORT_PATH");
        QVERIFY(Facet::SettingsHost::styleImportPaths().contains(desktopDir.path()));
        QCOMPARE(Facet::SettingsHost::defaultStyleForImportPaths({emptyDir.path(), desktopDir.path()}),
                 QStringLiteral("org.kde.desktop"));
        Facet::SettingsHost::setUpStyle();
        QCOMPARE(QQuickStyle::name(), QStringLiteral("org.kde.desktop"));

        QQuickStyle::setStyle(QStringLiteral("Basic"));
        qunsetenv("QML_IMPORT_PATH");
        qunsetenv("NIXPKGS_QT6_QML_IMPORT_PATH");
        qputenv("QML2_IMPORT_PATH", joined.toLocal8Bit());
        Facet::SettingsHost::setUpStyle();
        QCOMPARE(QQuickStyle::name(), QStringLiteral("org.kde.desktop"));
    }
};

QTEST_GUILESS_MAIN(TestSettingsHost)
#include "test_settings_host.moc"
