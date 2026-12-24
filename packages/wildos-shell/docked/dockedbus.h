/*
    SPDX-FileCopyrightText: 2026 Loomra OS Developers <dev@wildos.io>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <QObject>
#include <QString>

namespace WildOS
{

class DockedEffect;

// org.wildos.Docked on the session bus, for the taskbar's trail: which
// groups each screen has stepped into, stepping between them, and where the
// trail's names sit so a dragged window can be held over one.
class DockedBus : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.wildos.Docked")

public:
    explicit DockedBus(DockedEffect *effect);
    ~DockedBus() override;

public Q_SLOTS:
    // {"<screen>": ["Desktop", "Group 1", ...]}, as JSON.
    Q_SCRIPTABLE QString Trails() const;
    Q_SCRIPTABLE void StepIn();
    Q_SCRIPTABLE void StepOut();
    Q_SCRIPTABLE void StepTo(const QString &screen, int depth);
    // The trail's buttons, [[x, y, width, height, level], ...] inside a
    // taskbar of the given size on that screen; level is where each goes.
    Q_SCRIPTABLE void SetTrailGeometry(const QString &screen, double panelWidth, double panelHeight, const QString &rects);

Q_SIGNALS:
    Q_SCRIPTABLE void TrailsChanged(const QString &trails);
    Q_SCRIPTABLE void TrailHot(const QString &screen, int index);

private:
    DockedEffect *m_effect;
};

}
