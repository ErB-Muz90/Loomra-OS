/*
    SPDX-FileCopyrightText: 2026 Loomra OS Developers <dev@wildos.io>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "layout.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QSet>

#include <algorithm>
#include <cmath>

namespace WildOS::Docked
{

namespace
{
// The share of a window's width or height, from an edge, that splits it
// rather than joining it as a tab (the model's 27%).
constexpr double edgeShare = 0.27;
}

QString zoneName(Zone zone)
{
    switch (zone) {
    case Zone::Left:
        return QStringLiteral("left");
    case Zone::Right:
        return QStringLiteral("right");
    case Zone::Top:
        return QStringLiteral("top");
    case Zone::Bottom:
        return QStringLiteral("bottom");
    case Zone::Tab:
        return QStringLiteral("tab");
    case Zone::Into:
        return QStringLiteral("into");
    case Zone::None:
        break;
    }
    return QStringLiteral("none");
}

Model::Model() = default;

std::unique_ptr<Node> Model::cloneNode(const Node *node)
{
    if (!node) {
        return nullptr;
    }
    auto copy = std::make_unique<Node>();
    copy->kind = node->kind;
    copy->id = node->id;
    copy->orientation = node->orientation;
    copy->sizes = node->sizes;
    copy->tabs = node->tabs;
    copy->active = node->active;
    for (const auto &kid : node->kids) {
        copy->kids.push_back(cloneNode(kid.get()));
    }
    return copy;
}

std::unique_ptr<Model> Model::clone() const
{
    auto copy = std::make_unique<Model>();
    for (const auto &[id, e] : m_entries) {
        auto entry = std::make_unique<Entry>();
        entry->id = e->id;
        entry->group = e->group;
        entry->title = e->title;
        entry->appId = e->appId;
        entry->placeholder = e->placeholder;
        entry->root = cloneNode(e->root.get());
        entry->lastStack = e->lastStack;
        copy->m_entries[id] = std::move(entry);
    }
    copy->m_roots = m_roots;
    copy->m_away = m_away;
    copy->m_serial = m_serial;
    return copy;
}

QString Model::newId(QChar kind)
{
    QString id;
    do {
        id = kind + QString::number(m_serial++);
    } while (m_entries.count(id) || node(id));
    return id;
}

std::unique_ptr<Node> Model::newStack(const QStringList &tabs)
{
    auto stack = std::make_unique<Node>();
    stack->kind = Node::Kind::Stack;
    stack->id = newId(QLatin1Char('s'));
    stack->tabs = tabs;
    stack->active = tabs.isEmpty() ? QString() : tabs.first();
    return stack;
}

Entry *Model::entry(const QString &id) const
{
    const auto it = m_entries.find(id);
    return it == m_entries.end() ? nullptr : it->second.get();
}

Entry *Model::addWindow(const QString &appId, const QString &title)
{
    auto entry = std::make_unique<Entry>();
    entry->id = newId(QLatin1Char('w'));
    entry->appId = appId;
    entry->title = title;
    Entry *out = entry.get();
    m_entries[out->id] = std::move(entry);
    return out;
}

Entry *Model::addRoot(const QString &id, const QString &title)
{
    if (Entry *existing = entry(id)) {
        return existing;
    }
    auto entry = std::make_unique<Entry>();
    entry->id = id;
    entry->group = true;
    entry->title = title;
    entry->root = newStack({});
    Entry *out = entry.get();
    m_entries[id] = std::move(entry);
    m_roots.append(id);
    return out;
}

bool Model::isRoot(const QString &id) const
{
    return m_roots.contains(id);
}

QStringList Model::roots() const
{
    return m_roots;
}

void Model::forEachStack(Node *node, const std::function<void(Node *)> &visit) const
{
    if (!node) {
        return;
    }
    if (node->isStack()) {
        visit(node);
        return;
    }
    for (const auto &kid : node->kids) {
        forEachStack(kid.get(), visit);
    }
}

Node *Model::firstStack(Node *node) const
{
    while (node && !node->isStack()) {
        node = node->kids.empty() ? nullptr : node->kids.front().get();
    }
    return node;
}

Model::Location Model::locate(const QString &entryId) const
{
    Location out;
    for (const auto &[id, group] : m_entries) {
        if (!group->group || !group->root) {
            continue;
        }
        forEachStack(group->root.get(), [&](Node *stack) {
            if (!out.stack && stack->tabs.contains(entryId)) {
                out = {group.get(), stack};
            }
        });
        if (out.stack) {
            break;
        }
    }
    return out;
}

Node *Model::node(const QString &nodeId) const
{
    Node *found = nullptr;
    const std::function<void(Node *)> walk = [&](Node *n) {
        if (!n || found) {
            return;
        }
        if (n->id == nodeId) {
            found = n;
            return;
        }
        for (const auto &kid : n->kids) {
            walk(kid.get());
        }
    };
    for (const auto &[id, entry] : m_entries) {
        if (entry->group) {
            walk(entry->root.get());
        }
        if (found) {
            break;
        }
    }
    return found;
}

Entry *Model::levelOf(const QString &stackId) const
{
    for (const auto &[id, entry] : m_entries) {
        if (!entry->group) {
            continue;
        }
        bool inside = false;
        const std::function<void(Node *)> walk = [&](Node *n) {
            if (!n || inside) {
                return;
            }
            inside = n->id == stackId;
            for (const auto &kid : n->kids) {
                walk(kid.get());
            }
        };
        walk(entry->root.get());
        if (inside) {
            return entry.get();
        }
    }
    return nullptr;
}

QStringList Model::levelPath(const QString &entryId) const
{
    QStringList path;
    QString current = entryId;
    for (int guard = 0; guard < 256; guard++) {
        if (isRoot(current)) {
            path.prepend(current);
            return path;
        }
        const Location where = locate(current);
        if (!where.group) {
            return {};
        }
        path.prepend(where.group->id);
        current = where.group->id;
        if (isRoot(current)) {
            return path;
        }
    }
    return {};
}

QString Model::rootOf(const QString &entryId) const
{
    if (isRoot(entryId)) {
        return entryId;
    }
    const QStringList path = levelPath(entryId);
    return path.isEmpty() ? QString() : path.first();
}

bool Model::present(const QString &entryId) const
{
    const Entry *e = entry(entryId);
    if (!e) {
        return false;
    }
    if (!e->group) {
        return !e->placeholder && !m_away.contains(entryId);
    }
    bool any = false;
    forEachStack(e->root.get(), [&](Node *stack) {
        for (const QString &tab : std::as_const(stack->tabs)) {
            any = any || present(tab);
        }
    });
    return any;
}

void Model::setAway(const QString &entryId, bool away)
{
    if (away) {
        m_away.insert(entryId);
    } else {
        m_away.remove(entryId);
    }
}

bool Model::isAway(const QString &entryId) const
{
    return m_away.contains(entryId);
}

bool Model::levelInUse(const QString &levelId) const
{
    const Entry *level = entry(levelId);
    return level && level->group && presentNode(level->root.get());
}

QStringList Model::shownTabs(const Node *stack) const
{
    QStringList out;
    for (const QString &tab : stack->tabs) {
        if (present(tab)) {
            out.append(tab);
        }
    }
    return out;
}

QString Model::shownTab(const Node *stack) const
{
    if (present(stack->active)) {
        return stack->active;
    }
    const QStringList shown = shownTabs(stack);
    return shown.isEmpty() ? QString() : shown.last();
}

Node *Model::parentOf(Node *root, const Node *target) const
{
    if (!root || root->isStack()) {
        return nullptr;
    }
    for (const auto &kid : root->kids) {
        if (kid.get() == target) {
            return root;
        }
    }
    for (const auto &kid : root->kids) {
        if (Node *found = parentOf(kid.get(), target)) {
            return found;
        }
    }
    return nullptr;
}

std::unique_ptr<Node> *Model::slotOf(Entry *level, const Node *target)
{
    if (level->root.get() == target) {
        return &level->root;
    }
    Node *parent = parentOf(level->root.get(), target);
    if (!parent) {
        return nullptr;
    }
    for (auto &kid : parent->kids) {
        if (kid.get() == target) {
            return &kid;
        }
    }
    return nullptr;
}

void Model::take(Node *stack, const QString &entryId)
{
    stack->tabs.removeAll(entryId);
    if (stack->active == entryId) {
        stack->active = stack->tabs.isEmpty() ? QString() : stack->tabs.last();
    }
}

void Model::beside(Entry *level, Node *target, const QString &entryId, Qt::Orientation orientation, bool before)
{
    std::unique_ptr<Node> fresh = newStack({entryId});
    const QString freshId = fresh->id;
    Node *parent = parentOf(level->root.get(), target);
    if (parent && parent->orientation == orientation) {
        const auto it = std::find_if(parent->kids.begin(), parent->kids.end(), [target](const auto &kid) {
            return kid.get() == target;
        });
        const size_t index = it - parent->kids.begin();
        const double half = parent->sizes[index] / 2;
        parent->sizes[index] = half;
        const size_t at = before ? index : index + 1;
        parent->kids.insert(parent->kids.begin() + at, std::move(fresh));
        parent->sizes.insert(parent->sizes.begin() + at, half);
    } else {
        std::unique_ptr<Node> *slot = slotOf(level, target);
        if (!slot) {
            return;
        }
        auto split = std::make_unique<Node>();
        split->kind = Node::Kind::Split;
        split->id = newId(QLatin1Char('p'));
        split->orientation = orientation;
        std::unique_ptr<Node> old = std::move(*slot);
        if (before) {
            split->kids.push_back(std::move(fresh));
            split->kids.push_back(std::move(old));
        } else {
            split->kids.push_back(std::move(old));
            split->kids.push_back(std::move(fresh));
        }
        split->sizes = {1, 1};
        *slot = std::move(split);
    }
    level->lastStack = freshId;
}

std::unique_ptr<Node> Model::collapse(std::unique_ptr<Node> node)
{
    if (!node) {
        return nullptr;
    }
    if (node->isStack()) {
        return node->tabs.isEmpty() ? nullptr : std::move(node);
    }
    std::vector<std::unique_ptr<Node>> kids;
    std::vector<double> sizes;
    for (size_t i = 0; i < node->kids.size(); i++) {
        if (auto kept = collapse(std::move(node->kids[i]))) {
            kids.push_back(std::move(kept));
            sizes.push_back(node->sizes[i]);
        }
    }
    if (kids.empty()) {
        return nullptr;
    }
    if (kids.size() == 1) {
        return std::move(kids.front());
    }
    // A split inside a split the same way reads the same as one split, as
    // happens when ungrouping puts a group's layout back in its place.
    std::vector<std::unique_ptr<Node>> flat;
    std::vector<double> flatSizes;
    for (size_t i = 0; i < kids.size(); i++) {
        Node *kid = kids[i].get();
        if (!kid->isStack() && kid->orientation == node->orientation) {
            double total = 0;
            for (double s : kid->sizes) {
                total += s;
            }
            for (size_t k = 0; k < kid->kids.size(); k++) {
                flatSizes.push_back(sizes[i] * kid->sizes[k] / total);
                flat.push_back(std::move(kid->kids[k]));
            }
        } else {
            flat.push_back(std::move(kids[i]));
            flatSizes.push_back(sizes[i]);
        }
    }
    node->kids = std::move(flat);
    node->sizes = std::move(flatSizes);
    return node;
}

void Model::eraseEntry(const QString &id)
{
    Entry *e = entry(id);
    if (!e) {
        return;
    }
    if (e->group) {
        QStringList inside;
        forEachStack(e->root.get(), [&](Node *stack) {
            inside += stack->tabs;
        });
        for (const QString &child : std::as_const(inside)) {
            eraseEntry(child);
        }
    }
    m_entries.erase(id);
    m_roots.removeAll(id);
    m_away.remove(id);
}

void Model::clean(const QStringList &keep)
{
    // Empty groups go first, as their tabs leave rows that may then empty.
    for (bool again = true; again;) {
        again = false;
        for (const auto &[id, e] : m_entries) {
            if (!e->group || isRoot(id) || keep.contains(id)) {
                continue;
            }
            bool empty = true;
            forEachStack(e->root.get(), [&](Node *stack) {
                empty = empty && stack->tabs.isEmpty();
            });
            if (empty) {
                const Location where = locate(id);
                if (where.stack) {
                    take(where.stack, id);
                }
                m_entries.erase(id);
                again = true;
                break;
            }
        }
    }
    for (const auto &[id, e] : m_entries) {
        if (!e->group) {
            continue;
        }
        e->root = collapse(std::move(e->root));
        if (!e->root) {
            e->root = newStack({});
        }
        if (!e->lastStack.isEmpty() && levelOf(e->lastStack) != e.get()) {
            e->lastStack.clear();
        }
    }
}

void Model::dropPlaceholders()
{
    QStringList gone;
    for (const auto &[id, e] : m_entries) {
        if (!e->group && e->placeholder) {
            gone.append(id);
        }
    }
    for (const QString &id : std::as_const(gone)) {
        const Location where = locate(id);
        if (where.stack) {
            take(where.stack, id);
        }
        m_entries.erase(id);
    }
}

QStringList Model::placeholders() const
{
    QStringList out;
    for (const auto &[id, e] : m_entries) {
        if (!e->group && e->placeholder) {
            out.append(id);
        }
    }
    return out;
}

void Model::open(const QString &levelId, const QString &entryId)
{
    Entry *level = entry(levelId);
    if (!level || !level->group) {
        return;
    }
    const Location from = locate(entryId);
    if (from.stack) {
        take(from.stack, entryId);
    }
    Node *stack = level->lastStack.isEmpty() ? nullptr : node(level->lastStack);
    if (!stack || !stack->isStack() || levelOf(stack->id) != level) {
        stack = firstStack(level->root.get());
    }
    if (!stack) {
        level->root = newStack({});
        stack = level->root.get();
    }
    stack->tabs.append(entryId);
    stack->active = entryId;
    level->lastStack = stack->id;
}

bool Model::drop(const QString &entryId, Zone zone, const QString &targetStackId)
{
    const Location from = locate(entryId);
    Node *target = node(targetStackId);
    Entry *level = levelOf(targetStackId);
    if (!entry(entryId) || !target || !target->isStack() || !level) {
        return false;
    }
    const auto takeOut = [&] {
        if (from.stack) {
            take(from.stack, entryId);
        }
    };
    // A group cannot go inside itself.
    const QStringList chain = levelPath(level->id) << level->id;
    if (chain.contains(entryId)) {
        return false;
    }
    switch (zone) {
    case Zone::Tab:
        if (target == from.stack) {
            return false;
        }
        takeOut();
        target->tabs.append(entryId);
        target->active = entryId;
        level->lastStack = target->id;
        break;
    case Zone::Into: {
        Entry *group = entry(shownTab(target));
        if (!group || !group->group || group->id == entryId) {
            return false;
        }
        takeOut();
        Node *first = firstStack(group->root.get());
        first->tabs.append(entryId);
        first->active = entryId;
        group->lastStack = first->id;
        break;
    }
    case Zone::Left:
    case Zone::Right:
    case Zone::Top:
    case Zone::Bottom: {
        if (target == from.stack && shownTabs(target).size() <= 1) {
            return false;
        }
        takeOut();
        const Qt::Orientation orientation = zone == Zone::Left || zone == Zone::Right ? Qt::Horizontal : Qt::Vertical;
        beside(level, target, entryId, orientation, zone == Zone::Left || zone == Zone::Top);
        break;
    }
    case Zone::None:
        return false;
    }
    return true;
}

bool Model::dropAtEdge(const QString &entryId, Zone zone, const QString &levelId)
{
    Entry *level = entry(levelId);
    if (!entry(entryId) || !level || !level->group || entryId == levelId) {
        return false;
    }
    if (zone != Zone::Left && zone != Zone::Right && zone != Zone::Top && zone != Zone::Bottom) {
        return false;
    }
    const QStringList chain = levelPath(levelId) << levelId;
    if (chain.contains(entryId)) {
        return false;
    }
    const Location from = locate(entryId);
    if (from.stack) {
        take(from.stack, entryId);
    }
    // Rows left empty close up first.
    level->root = collapse(std::move(level->root));
    if (!level->root) {
        level->root = newStack({});
    }
    if (!presentNode(level->root.get()) && level->root->isStack()) {
        level->root->tabs.append(entryId);
        level->root->active = entryId;
        level->lastStack = level->root->id;
        return true;
    }
    const Qt::Orientation orientation = zone == Zone::Left || zone == Zone::Right ? Qt::Horizontal : Qt::Vertical;
    const bool before = zone == Zone::Left || zone == Zone::Top;
    Node *root = level->root.get();
    if (!root->isStack() && root->orientation == orientation) {
        // Along the split that already runs this way: one more beside the
        // rest, a fair share of the room.
        double total = 0;
        for (double size : root->sizes) {
            total += size;
        }
        const double share = total / std::max<size_t>(1, root->kids.size());
        std::unique_ptr<Node> fresh = newStack({entryId});
        level->lastStack = fresh->id;
        if (before) {
            root->kids.insert(root->kids.begin(), std::move(fresh));
            root->sizes.insert(root->sizes.begin(), share);
        } else {
            root->kids.push_back(std::move(fresh));
            root->sizes.push_back(share);
        }
        return true;
    }
    beside(level, root, entryId, orientation, before);
    return true;
}

void Model::remove(const QString &entryId)
{
    const Location where = locate(entryId);
    if (where.stack) {
        take(where.stack, entryId);
    }
    eraseEntry(entryId);
}

void Model::park(const QString &entryId)
{
    if (Entry *e = entry(entryId); e && !e->group) {
        e->placeholder = true;
    }
}

QString Model::nextGroupName() const
{
    // "Group 1", "Group 2"... the lowest number not in use.
    QSet<int> used;
    const QString prefix = QCoreApplication::translate("DockedWindows", "Group %1");
    for (const auto &[id, e] : m_entries) {
        if (e->group && !isRoot(id)) {
            for (int n = 1; n < 1000; n++) {
                if (e->title == prefix.arg(n)) {
                    used.insert(n);
                }
            }
        }
    }
    int n = 1;
    while (used.contains(n)) {
        n++;
    }
    return prefix.arg(n);
}

QString Model::makeGroup(const QString &stackId, const QString &name)
{
    Node *stack = node(stackId);
    Entry *level = levelOf(stackId);
    if (!stack || !stack->isStack() || stack->tabs.isEmpty() || !level) {
        return {};
    }
    auto group = std::make_unique<Entry>();
    group->id = newId(QLatin1Char('g'));
    group->group = true;
    group->title = name;
    group->root = newStack(stack->tabs);
    group->root->active = stack->active;
    group->lastStack = group->root->id;
    const QString id = group->id;
    m_entries[id] = std::move(group);
    stack->tabs = {id};
    stack->active = id;
    return id;
}

bool Model::ungroup(const QString &stackId)
{
    Node *stack = node(stackId);
    Entry *level = levelOf(stackId);
    if (!stack || !level) {
        return false;
    }
    Entry *group = entry(stack->active);
    if (!group || !group->group) {
        return false;
    }
    QStringList inside;
    forEachStack(group->root.get(), [&](Node *s) {
        inside += s->tabs;
    });
    if (stack->tabs.size() == 1 && !inside.isEmpty()) {
        // Alone in its row: the group's own layout takes the row's place.
        std::unique_ptr<Node> *slot = slotOf(level, stack);
        if (!slot) {
            return false;
        }
        std::unique_ptr<Node> layout = std::move(group->root);
        if (level->lastStack == stack->id) {
            level->lastStack = group->lastStack;
        }
        *slot = std::move(layout);
    } else {
        const int at = stack->tabs.indexOf(group->id);
        stack->tabs.removeAt(at);
        for (int i = 0; i < inside.size(); i++) {
            stack->tabs.insert(at + i, inside[i]);
        }
        stack->active = inside.isEmpty() ? (stack->tabs.isEmpty() ? QString() : stack->tabs.first()) : inside.first();
        group->root = newStack({});
    }
    m_entries.erase(group->id);
    clean();
    return true;
}

void Model::activate(const QString &entryId)
{
    const Location where = locate(entryId);
    if (where.stack) {
        where.stack->active = entryId;
        where.group->lastStack = where.stack->id;
    }
}

void Model::setLastStack(const QString &stackId)
{
    if (Entry *level = levelOf(stackId)) {
        level->lastStack = stackId;
    }
}

void Model::resize(const QString &splitId, int before, int after, double startBefore, double startAfter, double delta)
{
    Node *split = node(splitId);
    const int count = split && !split->isStack() ? int(split->kids.size()) : 0;
    if (before < 0 || after <= before || after >= count) {
        return;
    }
    double total = 0;
    for (int i = 0; i < count; i++) {
        if (presentNode(split->kids[i].get())) {
            total += split->sizes[i];
        }
    }
    const double least = total * minimumShare;
    double first = startBefore + delta * total;
    double second = startAfter - delta * total;
    if (first < least) {
        second -= least - first;
        first = least;
    }
    if (second < least) {
        first -= least - second;
        second = least;
    }
    split->sizes[before] = first;
    split->sizes[after] = second;
}

bool Model::presentNode(const Node *node) const
{
    if (!node) {
        return false;
    }
    if (node->isStack()) {
        return !shownTabs(node).isEmpty();
    }
    for (const auto &kid : node->kids) {
        if (presentNode(kid.get())) {
            return true;
        }
    }
    return false;
}

void Model::collectLayout(const Node *node, const QRectF &rect, double gap, LevelLayout &out) const
{
    if (node->isStack()) {
        StackPlace place;
        place.stackId = node->id;
        place.rect = rect;
        place.body = rect.adjusted(0, tabRowHeight, 0, 0);
        out.stacks.append(place);
        return;
    }
    // A part of the layout whose windows have not come back yet takes no
    // room; it is still there, and its windows return to it.
    QList<int> kids;
    for (int i = 0; i < int(node->kids.size()); i++) {
        if (presentNode(node->kids[i].get())) {
            kids.append(i);
        }
    }
    if (kids.isEmpty()) {
        return;
    }
    const bool row = node->orientation == Qt::Horizontal;
    const int count = int(kids.size());
    const double length = row ? rect.width() : rect.height();
    const double free = std::max(0.0, length - gap * (count - 1));
    double total = 0;
    for (int i : std::as_const(kids)) {
        total += node->sizes[i];
    }
    double at = row ? rect.left() : rect.top();
    double previousEnd = at;
    for (int k = 0; k < count; k++) {
        const int i = kids[k];
        const double size = total > 0 ? free * node->sizes[i] / total : free / count;
        // Whole pixels, the last kid taking what rounding leaves, so windows
        // and gaps line up exactly.
        const double start = std::round(at);
        const double end = k == count - 1 ? (row ? rect.right() : rect.bottom()) : std::round(at + size);
        const QRectF kidRect = row ? QRectF(start, rect.top(), end - start, rect.height()) : QRectF(rect.left(), start, rect.width(), end - start);
        if (k > 0) {
            Gutter gutter;
            gutter.splitId = node->id;
            gutter.before = kids[k - 1];
            gutter.after = i;
            gutter.orientation = node->orientation;
            gutter.splitRect = rect;
            gutter.rect = row ? QRectF(previousEnd, rect.top(), start - previousEnd, rect.height())
                              : QRectF(rect.left(), previousEnd, rect.width(), start - previousEnd);
            out.gutters.append(gutter);
        }
        collectLayout(node->kids[i].get(), kidRect, gap, out);
        previousEnd = end;
        at += size + gap;
    }
}

LevelLayout Model::layout(const QString &levelId, const QRectF &area, double gap) const
{
    LevelLayout out;
    const Entry *level = entry(levelId);
    if (!level || !level->root) {
        return out;
    }
    const QRectF inner = area.adjusted(gap, gap, -gap, -gap);
    if (!level->root->isStack() && !presentNode(level->root.get())) {
        // Nothing here has come back: the level's first row stands for all
        // of it, so an empty group still says it is empty.
        collectLayout(firstStack(level->root.get()), inner, gap, out);
        return out;
    }
    collectLayout(level->root.get(), inner, gap, out);
    return out;
}

Model::Hit Model::hit(const QString &levelId, const QRectF &area, double gap, const QPointF &pos, const QString &draggedId) const
{
    Hit out;
    if (!area.contains(pos) || !entry(levelId)) {
        return out;
    }
    // Where the dragged window would end up: the drop tried on a copy.
    const auto landing = [&](const std::function<bool(Model &, const QString &)> &apply) {
        std::unique_ptr<Model> trial = clone();
        QString id = draggedId;
        if (!trial->entry(id)) {
            id = trial->addWindow(QString(), QString())->id;
        }
        if (!apply(*trial, id)) {
            return QRectF();
        }
        const LevelLayout after = trial->layout(levelId, area, gap);
        for (const StackPlace &place : after.stacks) {
            const Node *stack = trial->node(place.stackId);
            if (stack && stack->tabs.contains(id)) {
                return place.body;
            }
        }
        return QRectF();
    };

    // Near the edge of the room: beside everything.
    const std::pair<Zone, double> sides[] = {
        {Zone::Left, pos.x() - area.left()},
        {Zone::Right, area.right() - pos.x()},
        {Zone::Top, pos.y() - area.top()},
        {Zone::Bottom, area.bottom() - pos.y()},
    };
    const auto side = *std::min_element(std::begin(sides), std::end(sides), [](const auto &a, const auto &b) {
        return a.second < b.second;
    });
    if (side.second < edgeReach) {
        const QRectF preview = landing([&](Model &m, const QString &id) {
            return m.dropAtEdge(id, side.first, levelId);
        });
        if (!preview.isEmpty()) {
            out.zone = side.first;
            out.levelId = levelId;
            out.preview = preview;
        }
        return out;
    }

    const bool root = isRoot(levelId);
    const LevelLayout layout = this->layout(levelId, area, gap);
    for (const StackPlace &place : layout.stacks) {
        if (!place.rect.contains(pos)) {
            continue;
        }
        const Node *stack = node(place.stackId);
        if (!stack) {
            return out;
        }
        const QStringList shown = shownTabs(stack);
        // The desktop itself, with nothing docked yet, takes windows only at
        // its edges: everywhere else is where windows float.
        if (shown.isEmpty() && root) {
            return out;
        }
        const bool own = stack->tabs.contains(draggedId);
        const QRectF body = place.body;
        Zone zone = Zone::Tab;
        if (pos.y() >= body.top() && !shown.isEmpty()) {
            const double fx = (pos.x() - body.left()) / body.width();
            const double fy = (pos.y() - body.top()) / body.height();
            const std::pair<Zone, double> edges[] = {{Zone::Left, fx}, {Zone::Right, 1 - fx}, {Zone::Top, fy}, {Zone::Bottom, 1 - fy}};
            const auto nearest = *std::min_element(std::begin(edges), std::end(edges), [](const auto &a, const auto &b) {
                return a.second < b.second;
            });
            if (nearest.second < edgeShare) {
                zone = nearest.first;
            } else {
                const Entry *active = entry(shownTab(stack));
                zone = active && active->group && active->id != draggedId ? Zone::Into : Zone::Tab;
            }
        }
        if (own && (zone == Zone::Tab || shown.size() <= 1)) {
            return out;
        }
        QRectF preview = body;
        if (zone != Zone::Into) {
            // As it will be: a window leaving its own row can make the row
            // it joins bigger.
            preview = landing([&](Model &m, const QString &id) {
                return m.drop(id, zone, place.stackId);
            });
            if (preview.isEmpty()) {
                return out;
            }
        }
        out.zone = zone;
        out.stackId = place.stackId;
        out.levelId = levelId;
        out.preview = preview;
        if (zone == Zone::Into) {
            out.groupId = shownTab(stack);
        }
        return out;
    }
    return out;
}

QJsonObject Model::saveNode(const Node *node) const
{
    QJsonObject json;
    if (node->isStack()) {
        json[QStringLiteral("tabs")] = QJsonArray::fromStringList(node->tabs);
        json[QStringLiteral("active")] = node->active;
        json[QStringLiteral("id")] = node->id;
        return json;
    }
    json[QStringLiteral("split")] = node->orientation == Qt::Horizontal ? QStringLiteral("row") : QStringLiteral("column");
    QJsonArray kids;
    QJsonArray sizes;
    for (size_t i = 0; i < node->kids.size(); i++) {
        kids.append(saveNode(node->kids[i].get()));
        sizes.append(node->sizes[i]);
    }
    json[QStringLiteral("kids")] = kids;
    json[QStringLiteral("sizes")] = sizes;
    return json;
}

QJsonObject Model::saveEntry(const Entry *e) const
{
    QJsonObject json;
    json[QStringLiteral("id")] = e->id;
    json[QStringLiteral("title")] = e->title;
    if (e->group) {
        json[QStringLiteral("layout")] = saveNode(e->root.get());
        json[QStringLiteral("last")] = e->lastStack;
    } else {
        json[QStringLiteral("app")] = e->appId;
    }
    return json;
}

QJsonObject Model::save() const
{
    QJsonArray entries;
    for (const auto &[id, e] : m_entries) {
        entries.append(saveEntry(e.get()));
    }
    QJsonObject json;
    json[QStringLiteral("version")] = 1;
    json[QStringLiteral("roots")] = QJsonArray::fromStringList(m_roots);
    json[QStringLiteral("entries")] = entries;
    return json;
}

std::unique_ptr<Node> Model::loadNode(const QJsonObject &json)
{
    auto node = std::make_unique<Node>();
    if (json.contains(QStringLiteral("split"))) {
        node->kind = Node::Kind::Split;
        node->id = newId(QLatin1Char('p'));
        node->orientation = json[QStringLiteral("split")].toString() == QLatin1String("column") ? Qt::Vertical : Qt::Horizontal;
        const QJsonArray kids = json[QStringLiteral("kids")].toArray();
        const QJsonArray sizes = json[QStringLiteral("sizes")].toArray();
        for (int i = 0; i < kids.size(); i++) {
            node->kids.push_back(loadNode(kids[i].toObject()));
            node->sizes.push_back(std::max(0.01, i < sizes.size() ? sizes[i].toDouble(1) : 1));
        }
        return node;
    }
    node->kind = Node::Kind::Stack;
    const QString saved = json[QStringLiteral("id")].toString();
    node->id = saved.isEmpty() || this->node(saved) ? newId(QLatin1Char('s')) : saved;
    for (const auto &tab : json[QStringLiteral("tabs")].toArray()) {
        node->tabs.append(tab.toString());
    }
    node->active = json[QStringLiteral("active")].toString();
    return node;
}

void Model::load(const QJsonObject &json)
{
    m_entries.clear();
    m_roots.clear();
    const QJsonArray entries = json[QStringLiteral("entries")].toArray();
    // Ids are kept, so a later id never meets a saved one.
    for (const auto &value : entries) {
        const QString id = value.toObject()[QStringLiteral("id")].toString();
        bool ok = false;
        const quint64 n = id.mid(1).toULongLong(&ok);
        if (ok) {
            m_serial = std::max(m_serial, n + 1);
        }
    }
    for (const auto &value : entries) {
        const QJsonObject e = value.toObject();
        auto entry = std::make_unique<Entry>();
        entry->id = e[QStringLiteral("id")].toString();
        entry->title = e[QStringLiteral("title")].toString();
        if (entry->id.isEmpty()) {
            continue;
        }
        if (e.contains(QStringLiteral("layout"))) {
            entry->group = true;
            entry->root = loadNode(e[QStringLiteral("layout")].toObject());
            entry->lastStack = e[QStringLiteral("last")].toString();
        } else {
            entry->appId = e[QStringLiteral("app")].toString();
            entry->placeholder = true;
        }
        m_entries[entry->id] = std::move(entry);
    }
    for (const auto &root : json[QStringLiteral("roots")].toArray()) {
        if (entry(root.toString())) {
            m_roots.append(root.toString());
        }
    }
    // A tab naming nothing that was saved is dropped.
    for (const auto &[id, e] : m_entries) {
        if (e->group) {
            forEachStack(e->root.get(), [this](Node *stack) {
                QStringList kept;
                for (const QString &tab : std::as_const(stack->tabs)) {
                    if (entry(tab)) {
                        kept.append(tab);
                    }
                }
                stack->tabs = kept;
                if (!kept.contains(stack->active)) {
                    stack->active = kept.isEmpty() ? QString() : kept.first();
                }
            });
        }
    }
}

QString Model::claim(const QString &rootId, const QString &appId, const QString &title) const
{
    if (appId.isEmpty()) {
        return {};
    }
    // Saved order: a level's stacks from the top left, tabs left to right.
    QStringList candidates;
    const std::function<void(const Entry *)> walk = [&](const Entry *level) {
        forEachStack(level->root.get(), [&](Node *stack) {
            for (const QString &tab : std::as_const(stack->tabs)) {
                const Entry *e = entry(tab);
                if (!e) {
                    continue;
                }
                if (e->group) {
                    walk(e);
                } else if (e->placeholder && e->appId == appId) {
                    candidates.append(tab);
                }
            }
        });
    };
    QStringList order = m_roots;
    if (order.removeAll(rootId)) {
        order.prepend(rootId);
    }
    for (const QString &root : std::as_const(order)) {
        if (const Entry *level = entry(root)) {
            walk(level);
        }
    }
    for (const QString &id : std::as_const(candidates)) {
        if (entry(id)->title == title) {
            return id;
        }
    }
    return candidates.isEmpty() ? QString() : candidates.first();
}

}
