// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include <PhosphorControl/ControlModule.h>
#include <PhosphorControl/ModuleContext.h>

#include <QObject>

namespace {

class TestWhatsNewModule : public QObject, public PhosphorControl::IControlModule
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID PhosphorControlModule_iid FILE "module_metadata.json")
    Q_INTERFACES(PhosphorControl::IControlModule)

public:
    explicit TestWhatsNewModule(QObject* parent = nullptr)
        : QObject(parent)
    {
    }

    void registerInto(PhosphorControl::ModuleContext& context) override
    {
        context.omitPage(QStringLiteral("about"));
    }
};

} // namespace

#include "testwhatsnewmodule.moc"
