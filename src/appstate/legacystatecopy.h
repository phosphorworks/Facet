// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

class QSettings;

namespace Facet::LegacyStateCopy {

/// On first start of Facet, copies `Window/{x,y,width,height}` and
/// `UiMode/advancedMode` once from `QSettings("phosphor-works",
/// "plasmazones-settings")` into `QSettings("phosphor-works", "facet")` when
/// `legacyStateMigrated` is not yet set and the target store lacks those keys.
/// Writes `legacyStateMigrated = true` so the copy runs at most once.
///
/// Returns true if any setting was copied, false otherwise.
bool migrateIfNeeded();

/// Same as migrateIfNeeded(), operating on explicit QSettings instances for
/// deterministic unit tests.
bool migrateIfNeeded(QSettings& target, const QSettings& legacy);

} // namespace Facet::LegacyStateCopy
