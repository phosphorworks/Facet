// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "legacystatecopy.h"

#include <QSettings>
#include <QString>
#include <QStringList>

#include <algorithm>

namespace Facet::LegacyStateCopy {

namespace {

QString migratedKey()
{
    return QStringLiteral("legacyStateMigrated");
}

QString advancedModeKey()
{
    return QStringLiteral("UiMode/advancedMode");
}

QStringList windowKeys()
{
    return {
        QStringLiteral("Window/x"),
        QStringLiteral("Window/y"),
        QStringLiteral("Window/width"),
        QStringLiteral("Window/height"),
    };
}

} // namespace

bool migrateIfNeeded()
{
    QSettings target(QStringLiteral("phosphor-works"), QStringLiteral("facet"));
    if (target.value(migratedKey(), false).toBool()) {
        return false;
    }
    const QSettings legacy(QStringLiteral("phosphor-works"), QStringLiteral("plasmazones-settings"));
    return migrateIfNeeded(target, legacy);
}

bool migrateIfNeeded(QSettings& target, const QSettings& legacy)
{
    if (target.value(migratedKey(), false).toBool()) {
        return false;
    }

    bool copied = false;
    const QStringList keys = windowKeys();
    const bool targetHasWindow = std::ranges::any_of(keys, [&target](const QString& key) {
        return target.contains(key);
    });
    if (!targetHasWindow) {
        for (const QString& key : keys) {
            if (legacy.contains(key)) {
                target.setValue(key, legacy.value(key));
                copied = true;
            }
        }
    }

    const QString modeKey = advancedModeKey();
    if (!target.contains(modeKey) && legacy.contains(modeKey)) {
        target.setValue(modeKey, legacy.value(modeKey));
        copied = true;
    }

    target.setValue(migratedKey(), true);
    target.sync();
    return copied;
}

} // namespace Facet::LegacyStateCopy
