/*
    SPDX-FileCopyrightText: 2026 Loomra OS Developers <dev@wildos.io>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include <main.h>
#include <plugin.h>

#include "stickyshortcut.h"

class KWIN_EXPORT StickyShortcutFactory : public KWin::PluginFactory
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID PluginFactory_iid FILE "metadata.json")
    Q_INTERFACES(KWin::PluginFactory)

public:
    std::unique_ptr<KWin::Plugin> create() const override
    {
        if (KWin::kwinApp()->operationMode() != KWin::Application::OperationModeWayland) {
            return nullptr;
        }
        // The sign-in screen counts Shift itself (WildOS.UI AccessShortcuts)
        // and has no prompt to show.
        if (qEnvironmentVariable("XDG_SESSION_CLASS") == QLatin1String("greeter")) {
            return nullptr;
        }
        return std::make_unique<WildOS::StickyShortcut>();
    }
};

#include "main.moc"
