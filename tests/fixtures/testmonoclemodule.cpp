// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include <PhosphorControl/ApplicationController.h>
#include <PhosphorControl/ControlModule.h>
#include <PhosphorControl/ModuleContext.h>
#include <PhosphorControl/PageController.h>
#include <PhosphorControl/PageToggle.h>
#include <PhosphorControl/StagingDomain.h>

#include <QObject>
#include <QString>
#include <QUrl>

namespace {

class MonoclePageController final : public PhosphorControl::PageController
{
    Q_OBJECT
    Q_PROPERTY(QString modeLabel READ modeLabel CONSTANT)

public:
    explicit MonoclePageController(const QString& id, QObject* parent = nullptr)
        : PhosphorControl::PageController(id, parent)
    {
    }

    [[nodiscard]] QString modeLabel() const
    {
        return QStringLiteral("Monocle mode settings");
    }

    [[nodiscard]] bool isDirty() const override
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

class MonocleExtensionDomain final : public PhosphorControl::StagingDomain
{
    Q_OBJECT
    Q_PROPERTY(QString summaryText READ summaryText CONSTANT)

public:
    explicit MonocleExtensionDomain(QObject* parent = nullptr)
        : PhosphorControl::StagingDomain(parent)
    {
    }

    [[nodiscard]] QString summaryText() const
    {
        return QStringLiteral("Monocle placement extension");
    }

    [[nodiscard]] bool isDirty() const override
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

class TestMonocleModule final : public QObject, public PhosphorControl::IControlModule
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID PhosphorControlModule_iid FILE "module_metadata.json")
    Q_INTERFACES(PhosphorControl::IControlModule)

public:
    explicit TestMonocleModule(QObject* parent = nullptr)
        : QObject(parent)
    {
    }

    void registerInto(PhosphorControl::ModuleContext& context) override
    {
        QObject* const owner = context.application() != nullptr ? static_cast<QObject*>(context.application())
                                                                : static_cast<QObject*>(this);

        auto* pageController = new MonoclePageController(context.pageId(QStringLiteral("monocle-general")), owner);
        context.registerPage(QStringLiteral("monocle-general"), pageController,
                             QUrl(QStringLiteral("qrc:/phosphor/test/monocle/MonoclePage.qml")));

        auto* extensionDomain = new MonocleExtensionDomain(owner);
        context.registerExtension(QStringLiteral("general-summary"), extensionDomain,
                                  QUrl(QStringLiteral("qrc:/phosphor/test/monocle/MonocleExtension.qml")));

        auto* toggle = new PhosphorControl::PageToggle(owner);
        toggle->setAccessibleName(QStringLiteral("Enable Monocle"));
        toggle->setChecked(true);
        context.setPageToggle(QStringLiteral("monocle"), toggle);
    }
};

} // namespace

#include "testmonoclemodule.moc"
