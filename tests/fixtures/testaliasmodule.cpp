// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include <PhosphorControl/ControlModule.h>
#include <PhosphorControl/ModuleContext.h>

#include <QObject>

namespace {

class TestAliasModule : public QObject,
                        public PhosphorControl::IControlModule,
                        public PhosphorControl::IControlModulePrepare
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID PhosphorControlModule_iid FILE "module_metadata.json")
    Q_INTERFACES(PhosphorControl::IControlModule PhosphorControl::IControlModulePrepare)

public:
    explicit TestAliasModule(QObject* parent = nullptr)
        : QObject(parent)
    {
    }

    void prepare(PhosphorControl::ModulePrepareContext& context) override
    {
        context.registerPageAlias(QStringLiteral("legacy-alias"), QStringLiteral("aliastest:target"));
    }

    void registerInto(PhosphorControl::ModuleContext& context) override
    {
        context.omitPage(QStringLiteral("target"));
    }
};

} // namespace

#include "testaliasmodule.moc"
