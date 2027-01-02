// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <PhosphorControl/ModuleReleaseNotes.h>

#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantList>

#include <functional>
#include <optional>

namespace PhosphorControl {
class ModuleHost;
}

namespace Facet {

/// App-neutral shell wrapper over PhosphorControl::ModuleReleaseNotes.
/// Exposes the aggregated module release notes, unseen state, cross-process
/// refresh, and safe issue link opening (with an injectable opener for tests)
/// to AboutPage.qml and Main.qml.
class WhatsNew : public QObject
{
    Q_OBJECT

    Q_PROPERTY(QVariantList releases READ releases NOTIFY releasesChanged)
    Q_PROPERTY(bool failed READ failed NOTIFY releasesChanged)
    Q_PROPERTY(bool hasUnseen READ hasUnseen NOTIFY hasUnseenChanged)
    Q_PROPERTY(int unseenAppCount READ unseenAppCount NOTIFY hasUnseenChanged)

public:
    using UrlOpener = std::function<bool(const QUrl&)>;

    explicit WhatsNew(PhosphorControl::ModuleHost* host, QObject* parent = nullptr);
    WhatsNew(PhosphorControl::ModuleHost* host, QStringList dataDirs, QString stateRoot, QObject* parent = nullptr);

    [[nodiscard]] QVariantList releases() const;
    [[nodiscard]] bool failed() const;
    [[nodiscard]] bool hasUnseen() const;
    [[nodiscard]] int unseenAppCount() const;

    /// Overrides the URL opener used by openIssue() (defaults to
    /// QDesktopServices::openUrl). Used by tests.
    void setUrlOpener(UrlOpener opener);

    Q_INVOKABLE bool isModuleUnseen(const QString& moduleId) const;
    Q_INVOKABLE QUrl issueUrl(const QString& number, const QString& appName) const;
    Q_INVOKABLE void refresh();
    /// Call it when the release notes open. The apps have no unseen release
    /// from now on. releases() and failed() stay as they are until close(), so
    /// that each new release keeps its badge.
    Q_INVOKABLE void prepareForOpen();
    Q_INVOKABLE void close();
    Q_INVOKABLE void markAllSeen();
    Q_INVOKABLE bool openIssue(const QString& number, const QString& appName) const;

Q_SIGNALS:
    void hasUnseenChanged();
    void releasesChanged();

private:
    PhosphorControl::ModuleReleaseNotes m_notes;
    UrlOpener m_urlOpener;
    struct Shown
    {
        QVariantList releases;
        bool failed = false;
        /// The address of the issue "0" for each app name. An app can take
        /// its release notes back while the user reads them.
        QHash<QString, QUrl> firstIssues;
    };
    /// What the user reads now.
    std::optional<Shown> m_shown;
};

} // namespace Facet
