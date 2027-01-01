// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include <PhosphorControl/ControlModule.h>
#include <PhosphorControl/ModuleContext.h>

#include <QObject>

namespace {

// The test turns this module off, so its section never comes.
class TestSectionModule : public QObject, public PhosphorControl::IControlModule
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID PhosphorControlModule_iid FILE "module_metadata.json")
    Q_INTERFACES(PhosphorControl::IControlModule)

public:
    explicit TestSectionModule(QObject* parent = nullptr)
        : QObject(parent)
    {
    }

    void registerInto(PhosphorControl::ModuleContext&) override
    {
    }
};

} // namespace

#include "testsectionmodule.moc"
