// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "whatsnewhistory.h"

#include <hostlogging.h>

#include <QDesktopServices>

#include <algorithm>
#include <utility>

namespace Facet {

WhatsNew::WhatsNew(PhosphorControl::ModuleHost* host, QObject* parent)
    : WhatsNew(host, {}, {}, parent)
{
}

WhatsNew::WhatsNew(PhosphorControl::ModuleHost* host, QStringList dataDirs, QString stateRoot, QObject* parent)
    : QObject(parent)
    , m_notes(host, std::move(dataDirs), std::move(stateRoot), nullptr)
    , m_urlOpener([](const QUrl& url) {
        return QDesktopServices::openUrl(url);
    })
{
    connect(&m_notes, &PhosphorControl::ModuleReleaseNotes::releasesChanged, this, [this] {
        if (!m_shown) {
            Q_EMIT releasesChanged();
        }
    });
    connect(&m_notes, &PhosphorControl::ModuleReleaseNotes::unseenChanged, this, &WhatsNew::hasUnseenChanged);
}

QVariantList WhatsNew::releases() const
{
    return m_shown ? m_shown->releases : m_notes.releases();
}

bool WhatsNew::failed() const
{
    return m_shown ? m_shown->failed : m_notes.failed();
}

bool WhatsNew::hasUnseen() const
{
    return m_notes.hasUnseen();
}

int WhatsNew::unseenAppCount() const
{
    return m_notes.unseenAppCount();
}

void WhatsNew::setUrlOpener(UrlOpener opener)
{
    if (opener) {
        m_urlOpener = std::move(opener);
    } else {
        m_urlOpener = [](const QUrl& url) {
            return QDesktopServices::openUrl(url);
        };
    }
}

bool WhatsNew::isModuleUnseen(const QString& moduleId) const
{
    return m_notes.isModuleUnseen(moduleId);
}

QUrl WhatsNew::issueUrl(const QString& number, const QString& appName) const
{
    const QUrl url = m_notes.issueUrl(number, appName);
    if (url.isValid() || !m_shown) {
        return url;
    }
    const QString digits = number.startsWith(QLatin1Char('#')) ? number.sliced(1) : number;
    const QUrl first = m_shown->firstIssues.value(appName);
    if (!first.isValid() || digits.isEmpty() || !std::ranges::all_of(digits, [](QChar character) {
            return character >= QLatin1Char('0') && character <= QLatin1Char('9');
        })) {
        return {};
    }
    return first.resolved(QUrl(digits));
}

void WhatsNew::refresh()
{
    m_notes.refresh();
}

void WhatsNew::prepareForOpen()
{
    m_shown.reset();
    m_notes.prepareForOpen();
    Shown shown{.releases = m_notes.releases(), .failed = m_notes.failed(), .firstIssues = {}};
    for (const QVariant& release : std::as_const(shown.releases)) {
        const QString name = release.toMap().value(QStringLiteral("name")).toString();
        if (!shown.firstIssues.contains(name)) {
            shown.firstIssues.insert(name, m_notes.issueUrl(QStringLiteral("0"), name));
        }
    }
    m_shown = std::move(shown);
}

void WhatsNew::close()
{
    if (!m_shown) {
        return;
    }
    m_notes.refresh();
    const Shown shown = *std::exchange(m_shown, std::nullopt);
    if (shown.releases != m_notes.releases() || shown.failed != m_notes.failed()) {
        Q_EMIT releasesChanged();
    }
}

void WhatsNew::markAllSeen()
{
    m_notes.markAllSeen();
}

bool WhatsNew::openIssue(const QString& number, const QString& appName) const
{
    const QUrl url = issueUrl(number, appName);
    if (!url.isValid()) {
        qCWarning(Facet::lcHost) << "Refusing to open invalid issue link of the release notes:" << number << "for"
                                 << appName;
        return false;
    }
    return m_urlOpener(url);
}

} // namespace Facet
