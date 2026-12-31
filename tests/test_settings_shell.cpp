// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_settings_shell.cpp
 * @brief App-neutral tests of the Facet window shell: window geometry,
 *        simple/advanced UI mode persistence, one-time 3.x legacy state copy,
 *        shell search actions, app-neutral release notes wrapper, and static
 *        QML contract checks between main.cpp, Main.qml, and hosted shell
 *        dialogs.
 */

#include <QDirIterator>
#include <QFile>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMetaMethod>
#include <QRect>
#include <QRegularExpression>
#include <QScreen>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

#include "app/shellsearch.h"
#include "appstate/legacystatecopy.h"
#include "appstate/uimode.h"
#include "appstate/whatsnewhistory.h"
#include "appstate/windowgeometry.h"

#include <PhosphorControl/ApplicationController.h>
#include <PhosphorControl/ModuleHost.h>
#include <PhosphorControl/ModuleMetadata.h>
#include <PhosphorControl/PageRegistry.h>
#include <PhosphorControl/SearchController.h>
#include <PhosphorControl/SearchEntry.h>

using namespace Facet;

namespace {

QString readSource(const char* relativePath)
{
    QFile file(QStringLiteral(P_SOURCE_DIR "/") + QLatin1String(relativePath));
    if (!file.open(QIODevice::ReadOnly)) {
        return QString();
    }
    return QString::fromUtf8(file.readAll());
}

bool hasSignal(const QMetaObject& meta, const QByteArray& name)
{
    for (int i = 0; i < meta.methodCount(); ++i) {
        const QMetaMethod method = meta.method(i);
        if (method.methodType() == QMetaMethod::Signal && method.name() == name) {
            return true;
        }
    }
    return false;
}

QStringList requiredProperties(const QString& qml)
{
    static const QRegularExpression kRequired(QStringLiteral("^    required property \\S+ (\\w+)$"),
                                              QRegularExpression::MultilineOption);
    QStringList out;
    auto it = kRequired.globalMatch(qml);
    while (it.hasNext()) {
        out << it.next().captured(1);
    }
    return out;
}

/// The text of the first instance of @p type in @p qml, from "type {" to its
/// closing brace, without the instances that it holds. Empty when there is
/// none.
QString instanceBlock(const QString& qml, const QString& type)
{
    const QRegularExpression open(QStringLiteral("\\b") + type + QStringLiteral("\\s*\\{"));
    const QRegularExpressionMatch match = open.match(qml);
    if (!match.hasMatch()) {
        return QString();
    }
    QString block;
    int depth = 0;
    for (qsizetype i = match.capturedEnd() - 1; i < qml.size(); ++i) {
        const QChar c = qml.at(i);
        if (c == QLatin1Char('{')) {
            ++depth;
        } else if (c == QLatin1Char('}')) {
            if (--depth == 0) {
                return block;
            }
        }
        if (depth == 1) {
            block.append(c);
        }
    }
    return QString();
}

} // namespace

class TestSettingsShell : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    /// Generated placement module metadata parses cleanly with zero errors or
    /// warnings and declares its pages.
    void moduleMetadata_parsesPlacementMetadata()
    {
        QFile file(QStringLiteral(P_PLACEMENT_MODULE_METADATA_JSON));
        QVERIFY2(file.open(QIODevice::ReadOnly), qPrintable(file.fileName()));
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
        QCOMPARE(metadata.id, QStringLiteral("placement"));
        QVERIFY(!metadata.pages.isEmpty());
    }

    /// An empty ModuleHost yields clean empty release notes state and refuses
    /// invalid issue numbers.
    void whatsNew_emptyHostHasNoUnseenAndRefusesInvalidIssue()
    {
        PhosphorControl::ApplicationController app;
        PhosphorControl::ModuleHost modules(&app);
        WhatsNew whatsNew(&modules);
        QVERIFY(!whatsNew.failed());
        QVERIFY(!whatsNew.hasUnseen());
        QCOMPARE(whatsNew.unseenAppCount(), 0);
        QVERIFY(whatsNew.releases().isEmpty());
        QVERIFY(!whatsNew.isModuleUnseen(QStringLiteral("testapp")));
        QVERIFY(!whatsNew.issueUrl(QStringLiteral("163"), QStringLiteral("TestApp")).isValid());
        QVERIFY(!whatsNew.openIssue(QStringLiteral("../163"), QStringLiteral("TestApp")));
    }

    void windowGeometry_roundTripsAndFloorsATinySize()
    {
        QSettings().clear();
        QRect virtualGeo;
        for (auto* screen : QGuiApplication::screens()) {
            virtualGeo = virtualGeo.united(screen->availableGeometry());
        }
        QVERIFY(!virtualGeo.isEmpty());

        const int width = qMin(500, virtualGeo.width());
        const int height = qMin(400, virtualGeo.height());
        WindowGeometry::save(virtualGeo.x(), virtualGeo.y(), width, height);
        QVariantMap geo = WindowGeometry::load();
        QCOMPARE(geo.value(QStringLiteral("width")).toInt(), width);
        QCOMPARE(geo.value(QStringLiteral("height")).toInt(), height);
        QCOMPARE(geo.value(QStringLiteral("hasPosition")).toBool(), true);

        // A hand-edited 12x8 is floored, and a position off every screen is
        // dropped.
        WindowGeometry::save(virtualGeo.right() + 5000, virtualGeo.bottom() + 5000, 12, 8);
        geo = WindowGeometry::load();
        QCOMPARE(geo.value(QStringLiteral("width")).toInt(), qMin(480, virtualGeo.width()));
        QCOMPARE(geo.value(QStringLiteral("height")).toInt(), qMin(360, virtualGeo.height()));
        QCOMPARE(geo.value(QStringLiteral("hasPosition")).toBool(), false);
        QSettings().clear();
    }

    /// A first run opens in the simple mode, although the page registry
    /// starts in the advanced one. A change of the mode is stored, and the
    /// next run opens in it.
    void uiMode_firstRunIsSimpleAndAChangeIsKept()
    {
        QSettings().clear();
        {
            PhosphorControl::ApplicationController app;
            QVERIFY(app.registry()->showAdvanced());
            UiMode::keep(*app.registry());
            QVERIFY(!app.registry()->showAdvanced());
            QVERIFY(!UiMode::storedAdvanced());
            app.registry()->setShowAdvanced(true);
            QVERIFY(UiMode::storedAdvanced());
        }
        PhosphorControl::ApplicationController next;
        next.registry()->setShowAdvanced(false);
        UiMode::keep(*next.registry());
        QVERIFY(next.registry()->showAdvanced());
        QSettings().clear();
    }

    /// LegacyStateCopy copies Window/{x,y,width,height} and UiMode/advancedMode
    /// once on first start, is idempotent, and never overwrites existing Facet
    /// settings.
    void legacyStateCopy_copiesOnceAndRespectsExistingValues()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        // Case 1: First start with legacy state copies Window and UiMode once.
        {
            QSettings legacy(dir.filePath(QStringLiteral("legacy1.ini")), QSettings::IniFormat);
            legacy.setValue(QStringLiteral("Window/x"), 120);
            legacy.setValue(QStringLiteral("Window/y"), 80);
            legacy.setValue(QStringLiteral("Window/width"), 1024);
            legacy.setValue(QStringLiteral("Window/height"), 768);
            legacy.setValue(QStringLiteral("UiMode/advancedMode"), true);
            legacy.sync();

            QSettings target(dir.filePath(QStringLiteral("facet1.ini")), QSettings::IniFormat);
            QVERIFY(LegacyStateCopy::migrateIfNeeded(target, legacy));
            QCOMPARE(target.value(QStringLiteral("Window/x")).toInt(), 120);
            QCOMPARE(target.value(QStringLiteral("Window/y")).toInt(), 80);
            QCOMPARE(target.value(QStringLiteral("Window/width")).toInt(), 1024);
            QCOMPARE(target.value(QStringLiteral("Window/height")).toInt(), 768);
            QCOMPARE(target.value(QStringLiteral("UiMode/advancedMode")).toBool(), true);
            QCOMPARE(target.value(QStringLiteral("legacyStateMigrated")).toBool(), true);

            // Idempotent: later edits in Facet are never overwritten on restart.
            target.setValue(QStringLiteral("Window/width"), 1400);
            target.setValue(QStringLiteral("UiMode/advancedMode"), false);
            QVERIFY(!LegacyStateCopy::migrateIfNeeded(target, legacy));
            QCOMPARE(target.value(QStringLiteral("Window/width")).toInt(), 1400);
            QCOMPARE(target.value(QStringLiteral("UiMode/advancedMode")).toBool(), false);

            // Idempotent even if the user later removes Window and UiMode keys
            // while legacyStateMigrated stays true.
            target.remove(QStringLiteral("Window"));
            target.remove(QStringLiteral("UiMode/advancedMode"));
            target.sync();
            QVERIFY(!LegacyStateCopy::migrateIfNeeded(target, legacy));
            QVERIFY(!target.contains(QStringLiteral("Window/width")));
            QVERIFY(!target.contains(QStringLiteral("UiMode/advancedMode")));
            QCOMPARE(target.value(QStringLiteral("legacyStateMigrated")).toBool(), true);
        }

        // Case 2: Existing Facet Window geometry and UiMode are not overwritten
        // even before legacyStateMigrated is set.
        {
            QSettings legacy(dir.filePath(QStringLiteral("legacy2.ini")), QSettings::IniFormat);
            legacy.setValue(QStringLiteral("Window/x"), 10);
            legacy.setValue(QStringLiteral("Window/y"), 20);
            legacy.setValue(QStringLiteral("Window/width"), 800);
            legacy.setValue(QStringLiteral("Window/height"), 600);
            legacy.setValue(QStringLiteral("UiMode/advancedMode"), true);
            legacy.sync();

            QSettings target(dir.filePath(QStringLiteral("facet2.ini")), QSettings::IniFormat);
            target.setValue(QStringLiteral("Window/width"), 1280);
            target.setValue(QStringLiteral("Window/height"), 900);
            target.setValue(QStringLiteral("UiMode/advancedMode"), false);
            target.sync();

            QVERIFY(!LegacyStateCopy::migrateIfNeeded(target, legacy));
            QVERIFY(!target.contains(QStringLiteral("Window/x")));
            QCOMPARE(target.value(QStringLiteral("Window/width")).toInt(), 1280);
            QCOMPARE(target.value(QStringLiteral("Window/height")).toInt(), 900);
            QCOMPARE(target.value(QStringLiteral("UiMode/advancedMode")).toBool(), false);
            QCOMPARE(target.value(QStringLiteral("legacyStateMigrated")).toBool(), true);
        }

        // Case 3: Empty legacy store is a clean no-op that sets the migrated flag.
        {
            QSettings legacy(dir.filePath(QStringLiteral("legacy3.ini")), QSettings::IniFormat);
            QSettings target(dir.filePath(QStringLiteral("facet3.ini")), QSettings::IniFormat);
            QVERIFY(!LegacyStateCopy::migrateIfNeeded(target, legacy));
            QVERIFY(!target.contains(QStringLiteral("Window/width")));
            QVERIFY(!target.contains(QStringLiteral("UiMode/advancedMode")));
            QCOMPARE(target.value(QStringLiteral("legacyStateMigrated")).toBool(), true);
        }
    }

    /// Main.qml uses PhosphorSettings.SettingsAppWindow, draws dirty badges on
    /// its own, wires unseen release badges through badgeCounts, never
    /// hardcodes a daemon switch or plasmazones:about, and never auto-opens
    /// What is new on startup.
    void mainQml_badgesDirtyRowsAndUnseenAboutWithoutAutoOpen()
    {
        const QString mainQml = readSource("qml/Main.qml");
        QVERIFY(mainQml.contains(QStringLiteral("import Phosphor.Settings as PhosphorSettings")));
        const QString windowBlock = instanceBlock(mainQml, QStringLiteral("PhosphorSettings\\.SettingsAppWindow"));
        QVERIFY(!windowBlock.isEmpty());
        QVERIFY(windowBlock.contains(QRegularExpression(QStringLiteral("\\n\\s*visible:\\s*true\\b"))));
        QVERIFY(mainQml.contains(QStringLiteral("sidebar.dirtyBadges: true")));
        QVERIFY(mainQml.contains(QStringLiteral("sidebar.badgeCounts: window._unseenBadgeCounts")));
        QCOMPARE(mainQml.count(QStringLiteral("whatsNewDialog.open(")), 1);
        QVERIFY(
            mainQml.contains(QStringLiteral("function showWhatsNew(): void {\n        whatsNewDialog.open();\n    }")));
        QVERIFY(!mainQml.contains(QStringLiteral("Timer {")));
        QVERIFY(!mainQml.contains(QStringLiteral("headerTrailing:")));
        QVERIFY(!mainQml.contains(QStringLiteral("plasmazones:about")));
    }

    /// Facet's own QML tree has zero org.kde.kirigami imports or Kirigami
    /// references and zero PhosphorMotionAnimation usages, qualifies
    /// QtQuick.Controls, and styles its own interactive shell controls through
    /// Phosphor.Style so they stay readable under org.kde.desktop or Fusion.
    void qmlTree_hasZeroKirigamiImports()
    {
        QDirIterator it(QStringLiteral(P_SOURCE_DIR "/qml"), {QStringLiteral("*.qml")}, QDir::Files,
                        QDirIterator::Subdirectories);
        int checked = 0;
        while (it.hasNext()) {
            const QString path = it.next();
            QFile file(path);
            QVERIFY2(file.open(QIODevice::ReadOnly), qPrintable(path));
            const QString text = QString::fromUtf8(file.readAll());
            QVERIFY2(!text.contains(QStringLiteral("org.kde.kirigami")), qPrintable(path));
            QVERIFY2(!text.contains(QStringLiteral("Kirigami.")), qPrintable(path));
            QVERIFY2(!text.contains(QStringLiteral("PhosphorMotionAnimation")), qPrintable(path));
            QVERIFY2(!text.contains(QRegularExpression(QStringLiteral("^import QtQuick\\.Controls(?!\\s+as\\s+\\w)"),
                                                       QRegularExpression::MultilineOption)),
                     qPrintable(path));
            ++checked;
        }
        QVERIFY2(checked >= 5, qPrintable(QStringLiteral("Expected at least 5 QML files, checked %1").arg(checked)));

        const QString mainQml = readSource("qml/Main.qml");
        QVERIFY(mainQml.contains(QStringLiteral("import Phosphor.Style as PhosphorStyle")));
        QVERIFY(mainQml.contains(QStringLiteral("PhosphorStyle.Switch {")));
        QVERIFY(mainQml.contains(QStringLiteral("PhosphorStyle.Menu {")));
        QVERIFY(!mainQml.contains(QStringLiteral("QQC2.Switch")));
        QVERIFY(!mainQml.contains(QStringLiteral("QQC2.Menu")));
        QVERIFY(!mainQml.contains(QStringLiteral("QQC2.ToolTip")));

        const QString searchQml = readSource("qml/components/GlobalSearchField.qml");
        QVERIFY(searchQml.contains(QStringLiteral("import Phosphor.Style as PhosphorStyle")));
        QVERIFY(searchQml.contains(QStringLiteral("PhosphorStyle.Popup {")));
        QVERIFY(searchQml.contains(QStringLiteral("PhosphorStyle.ItemDelegate {")));
        QVERIFY(!searchQml.contains(QStringLiteral("QQC2.ItemDelegate")));
    }

    /// The search of the window lists the shortcut overlay as an action, and
    /// Main.qml runs the action by the same id.
    void shellSearch_listsTheShortcutOverlay()
    {
        PhosphorControl::ApplicationController app;
        PhosphorControl::SearchController search(&app);
        search.setLimit(-1);
        addShellSearchEntries(search);
        search.setQuery(QStringLiteral("shortcut"));
        QString actionId;
        QString icon;
        for (const QVariant& result : search.results()) {
            const QVariantMap entry = result.toMap();
            if (entry.value(QStringLiteral("kind")).toInt()
                == static_cast<int>(PhosphorControl::SearchEntry::Kind::Action)) {
                actionId = entry.value(QStringLiteral("actionId")).toString();
                icon = entry.value(QStringLiteral("icon")).toString();
            }
        }
        QCOMPARE(actionId, QStringLiteral("show-shortcut-overlay"));
        QCOMPARE(icon, QStringLiteral("keyboard"));
        QVERIFY(readSource("qml/Main.qml").contains(QStringLiteral("actionId === \"show-shortcut-overlay\"")));
    }

    /// main.cpp gives Main.qml its objects as initial properties. A name that
    /// does not match a required property fails only at run time, so the two
    /// lists must agree.
    void mainCpp_initialPropertiesMatchMainQml()
    {
        const QString mainCpp = readSource("src/main.cpp");
        const QString mainQml = readSource("qml/Main.qml");
        QVERIFY(!mainCpp.isEmpty());
        QVERIFY(!mainQml.isEmpty());
        const QStringList required{QStringLiteral("host"), QStringLiteral("whatsNew")};
        QCOMPARE(requiredProperties(mainQml), required);
        for (const QString& name : required + QStringList{QStringLiteral("controller")}) {
            QVERIFY2(mainCpp.contains(QStringLiteral("{QStringLiteral(\"") + name + QStringLiteral("\"), ")),
                     qPrintable(name));
        }
        QVERIFY(mainCpp.contains(QStringLiteral("engine.setInitialProperties(")));
        const qsizetype placeholderPos =
            mainCpp.indexOf(QStringLiteral("modules->setPlaceholderPageSource(QUrl(QStringLiteral(\"qrc:/qt/qml/"
                                           "Phosphor/Settings/ModulePage.qml\")));"));
        const qsizetype startPos = mainCpp.indexOf(QStringLiteral("modules->start();"));
        QVERIFY(placeholderPos >= 0);
        QVERIFY(startPos > placeholderPos);
        QVERIFY(mainCpp.contains(QStringLiteral("QStringLiteral(\"phosphor-settings\")")));
    }

    /// The dialogs and header widgets that Main hosts take what it gives
    /// them: each instance in Main.qml binds each required property of its
    /// type.
    void hostedComponents_takeWhatMainGives()
    {
        struct Hosted
        {
            QString type;
            const char* file;
            QStringList required;
        };
        const QList<Hosted> hosted{
            {QStringLiteral("ConfirmDialogs"), "qml/dialogs/ConfirmDialogs.qml", {QStringLiteral("controller")}},
            {QStringLiteral("GlobalSearchField"),
             "qml/components/GlobalSearchField.qml",
             {QStringLiteral("registry"), QStringLiteral("host")}},
            {QStringLiteral("WhatsNewDialog"), "qml/dialogs/WhatsNewDialog.qml", {QStringLiteral("whatsNew")}},
            {QStringLiteral("KeyboardShortcutOverlay"),
             "qml/dialogs/KeyboardShortcutOverlay.qml",
             {QStringLiteral("modules")}},
        };
        const QString mainQml = readSource("qml/Main.qml");
        for (const Hosted& component : hosted) {
            const QString text = readSource(component.file);
            QVERIFY2(!text.isEmpty(), component.file);
            QCOMPARE(requiredProperties(text), component.required);
            const QString block = instanceBlock(mainQml, component.type);
            QVERIFY2(!block.isEmpty(), qPrintable(component.type));
            for (const QString& name : component.required) {
                const QRegularExpression binding(QStringLiteral("\\n\\s*") + name + QStringLiteral(":\\s"));
                QVERIFY2(block.contains(binding), qPrintable(component.type + QLatin1Char(':') + name));
            }
        }
    }

    /// A Connections handler whose signal does not exist is only a run-time
    /// warning. Each handler of the shell names a signal of its target.
    void mainQml_handlersNameRealSignals()
    {
        const QString mainQml = readSource("qml/Main.qml");
        const QList<QPair<const char*, const QMetaObject*>> handlers{
            {"function onShowAdvancedChanged()", &PhosphorControl::PageRegistry::staticMetaObject},
            {"function onPageRegistered()", &PhosphorControl::PageRegistry::staticMetaObject},
            {"function onCurrentPageIdChanged()", &PhosphorControl::ApplicationController::staticMetaObject},
        };
        for (const auto& [handler, meta] : handlers) {
            QVERIFY2(mainQml.contains(QLatin1String(handler)), handler);
            QByteArray name = QByteArray(handler).mid(int(qstrlen("function on")));
            name = name.left(name.indexOf('('));
            name[0] = char(QChar::toLower(uchar(name[0])));
            QVERIFY2(hasSignal(*meta, name), name.constData());
        }
        QVERIFY(mainQml.contains(QStringLiteral("target: window.controller.registry")));
        QVERIFY(mainQml.contains(QStringLiteral("target: window.controller\n")));
    }
};

QTEST_MAIN(TestSettingsShell)
#include "test_settings_shell.moc"
