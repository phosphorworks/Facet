// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_settings_catalogs.cpp
 * @brief Verifies that the compiled catalogs for Facet (`facet`) and the
 *        placement control module (`control-module-placement`) resolve
 *        translations in their respective contexts.
 */

#include <QTest>
#include <QTranslator>

#include <algorithm>

namespace {

/// The translation of @p source in @p context by the German catalog @p name
/// of the build, or an empty string.
QString german(const QString& name, const char* source, const char* context = "plasmazones")
{
    QTranslator translator;
    if (!translator.load(QStringLiteral(P_QM_DIR "/%1_de.qm").arg(name))) {
        return QStringLiteral("<no catalog %1>").arg(name);
    }
    return translator.translate(context, source);
}

} // namespace

class TestSettingsCatalogs : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    /// A card of a placement page, in the context of the placement module.
    void placement_translatesItsPages()
    {
        QCOMPARE(german(QStringLiteral("control-module-placement"), "On-Screen Display", "PhosphorPlacementSettings"),
                 QStringLiteral("Bildschirmanzeige"));
    }

    /// The global search field of the Facet window shell.
    void facet_translatesTheShell()
    {
        QCOMPARE(german(QStringLiteral("facet"), "Search settings"), QStringLiteral("Einstellungen durchsuchen"));
    }

    /// The credits of the page About.
    void facet_translatesTheCredits()
    {
        QCOMPARE(german(QStringLiteral("facet"), "Created by the Phosphor Works Team"),
                 QStringLiteral("Erstellt vom Phosphor Works Team"));
    }

    /// The shared controls of phosphor-control are in facet, each in the context
    /// of its file name. The placement pages use them too.
    void facet_translatesTheSharedControls()
    {
        QCOMPARE(german(QStringLiteral("facet"), "Press keys…", "SettingsShortcutField"),
                 QStringLiteral("Tasten drücken …"));
    }

    /// The controls of phosphor-design have a catalog of their own, which Facet installs.
    void design_translatesTheReleaseNotes()
    {
        const QStringList files = QStringLiteral(P_DESIGN_QM_FILES).split(QLatin1Char('|'), Qt::SkipEmptyParts);
        const auto catalog = std::ranges::find_if(files, [](const QString& file) {
            return file.endsWith(QLatin1String("/phosphor-design_de.qm"));
        });
        QVERIFY(catalog != files.cend());
        QTranslator translator;
        QVERIFY(translator.load(*catalog));
        QCOMPARE(translator.translate("ReleaseNotes", "Search releases"), QStringLiteral("Versionen durchsuchen"));
    }

    /// Placement-only strings stay in control-module-placement, not facet.
    void facet_hasNoPlacementOnlyString()
    {
        QCOMPARE(german(QStringLiteral("facet"), "On-Screen Display", "PhosphorPlacementSettings"), QString());
    }
};

QTEST_GUILESS_MAIN(TestSettingsCatalogs)
#include "test_settings_catalogs.moc"
