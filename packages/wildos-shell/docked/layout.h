/*
    SPDX-FileCopyrightText: 2026 Loomra OS Developers <dev@wildos.io>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QRectF>
#include <QSet>
#include <QString>
#include <QStringList>

#include <functional>
#include <map>
#include <memory>
#include <vector>

namespace WildOS::Docked
{

// The arrangement of docked windows, kept apart from KWin so it can be tested
// on its own. Every level is a group: the desktop itself (one per virtual
// desktop and screen) or a group the person made. A level is a tree of
// splits whose leaves are tab rows ("stacks"); a stack holds entries, each
// either a window or a group, and shows one of them.

struct Node
{
    enum class Kind {
        Stack,
        Split,
    };
    Kind kind = Kind::Stack;
    QString id;

    // Split
    Qt::Orientation orientation = Qt::Horizontal;
    std::vector<std::unique_ptr<Node>> kids;
    std::vector<double> sizes;

    // Stack
    QStringList tabs;
    QString active;

    bool isStack() const
    {
        return kind == Kind::Stack;
    }
};

struct Entry
{
    QString id;
    bool group = false;
    // A group's name, or a window's caption when it was last seen.
    QString title;
    // Which app a window belongs to, for finding its place again after a
    // restart: the desktop file name, else the window class.
    QString appId;
    // A window that has not come back yet (after a restart, or while the
    // layout is being matched to the windows that are open).
    bool placeholder = false;
    std::unique_ptr<Node> root;
    // The tab row last used inside this group; new windows open there.
    QString lastStack;
};

enum class Zone {
    None,
    Left,
    Right,
    Top,
    Bottom,
    Tab,
    Into,
};

struct StackPlace
{
    QString stackId;
    // The whole tab row and window, and the part under the 32 px tab strip.
    QRectF rect;
    QRectF body;
};

struct Gutter
{
    QString splitId;
    // The kids either side, by their place in the split: kids whose windows
    // have not come back yet take no room, so these need not be next to
    // each other.
    int before = 0;
    int after = 1;
    Qt::Orientation orientation = Qt::Horizontal;
    QRectF rect;
    QRectF splitRect;
};

struct LevelLayout
{
    QList<StackPlace> stacks;
    QList<Gutter> gutters;
};

class Model
{
public:
    static constexpr double tabRowHeight = 32;
    static constexpr double minimumShare = 0.1;

    Model();
    // A full copy, for trying a drop out before it is made.
    std::unique_ptr<Model> clone() const;

    Entry *entry(const QString &id) const;
    Entry *addWindow(const QString &appId, const QString &title);
    Entry *addRoot(const QString &id, const QString &title);
    bool isRoot(const QString &id) const;
    QStringList roots() const;

    // The group whose layout holds this entry, and the stack it sits in.
    struct Location
    {
        Entry *group = nullptr;
        Node *stack = nullptr;
    };
    Location locate(const QString &entryId) const;
    // The level that holds this stack.
    Entry *levelOf(const QString &stackId) const;
    Node *node(const QString &nodeId) const;
    // The chain of groups from the root down to the one holding entryId.
    QStringList levelPath(const QString &entryId) const;
    QString rootOf(const QString &entryId) const;

    // Whether an entry has something on screen: a window that is open and
    // not minimised, or a group with such a window somewhere inside.
    bool present(const QString &entryId) const;
    // A minimised window keeps its place but takes no room, so the windows
    // beside it share its space until it comes back.
    void setAway(const QString &entryId, bool away);
    bool isAway(const QString &entryId) const;
    // Whether anything in the level has a window on screen.
    bool levelInUse(const QString &levelId) const;
    // The tab a stack shows: its active one, or another present one when
    // the active one has not come back yet.
    QString shownTab(const Node *stack) const;
    QStringList shownTabs(const Node *stack) const;

    void forEachStack(Node *node, const std::function<void(Node *)> &visit) const;
    Node *firstStack(Node *node) const;

    // Puts a new window (or a moved one) in the level's last used stack.
    void open(const QString &levelId, const QString &entryId);
    // The model's drop: Left/Right/Top/Bottom split the target stack,
    // Tab joins it, Into goes into the group it shows. The entry may be new
    // to the layout (a floating window being docked).
    bool drop(const QString &entryId, Zone zone, const QString &targetStackId);
    // Docks beside everything at a level, along one of its edges; into an
    // empty level it takes the whole of it.
    bool dropAtEdge(const QString &entryId, Zone zone, const QString &levelId);
    // Takes a window or group out of the tree; a group's contents go with it.
    void remove(const QString &entryId);
    // The window has closed: its entry stays where it is, as a placeholder.
    void park(const QString &entryId);
    QString makeGroup(const QString &stackId, const QString &name);
    bool ungroup(const QString &stackId);
    void activate(const QString &entryId);
    void setLastStack(const QString &stackId);
    // Moves the divider between two kids of a split by a share of the
    // split's length, keeping each side at least a tenth.
    void resize(const QString &splitId, int before, int after, double startBefore, double startAfter, double delta);
    // Whether anything under a node has a window open.
    bool presentNode(const Node *node) const;
    // Drops what is left of placeholders and empty groups and closes the
    // splits up. Groups listed in keep stay even when empty: the person is
    // looking at them.
    void clean(const QStringList &keep = {});
    void dropPlaceholders();
    QString nextGroupName() const;

    LevelLayout layout(const QString &levelId, const QRectF &area, double gap) const;
    // Where a pointer over a stack at a level would drop a dragged entry,
    // with the preview rectangle; Zone::None when nothing would change.
    struct Hit
    {
        Zone zone = Zone::None;
        // Empty for a drop on the level's edge.
        QString stackId;
        QString levelId;
        QRectF preview;
        QString groupId;
        bool sameDrop(const Hit &other) const
        {
            return zone == other.zone && stackId == other.stackId && levelId == other.levelId;
        }
    };
    // area is the level's whole room (the screen less the taskbar): a
    // pointer within edgeReach of its edge docks beside everything.
    Hit hit(const QString &levelId, const QRectF &area, double gap, const QPointF &pos, const QString &draggedId) const;
    static constexpr double edgeReach = 14;

    QJsonObject save() const;
    void load(const QJsonObject &json);
    // A placeholder for this window, best first: same app and title, then
    // the first of the same app.
    QString claim(const QString &rootId, const QString &appId, const QString &title) const;
    QStringList placeholders() const;

private:
    QString newId(QChar kind);
    std::unique_ptr<Node> newStack(const QStringList &tabs);
    void collectLayout(const Node *node, const QRectF &rect, double gap, LevelLayout &out) const;
    Node *parentOf(Node *root, const Node *target) const;
    void take(Node *stack, const QString &entryId);
    std::unique_ptr<Node> collapse(std::unique_ptr<Node> node);
    void beside(Entry *level, Node *target, const QString &entryId, Qt::Orientation orientation, bool before);
    std::unique_ptr<Node> *slotOf(Entry *level, const Node *target);
    void eraseEntry(const QString &id);
    QJsonObject saveNode(const Node *node) const;
    std::unique_ptr<Node> loadNode(const QJsonObject &json);
    static std::unique_ptr<Node> cloneNode(const Node *node);
    QJsonObject saveEntry(const Entry *entry) const;
    void loadEntry(const QJsonObject &json);

    std::map<QString, std::unique_ptr<Entry>> m_entries;
    QStringList m_roots;
    QSet<QString> m_away;
    quint64 m_serial = 1;
};

QString zoneName(Zone zone);

}
