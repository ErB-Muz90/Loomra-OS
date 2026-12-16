#include "threads.h"

#include <algorithm>
#include <vector>

namespace
{
struct Sets {
    std::vector<int> parent;

    int add()
    {
        parent.push_back(int(parent.size()));
        return parent.back();
    }
    int find(int x)
    {
        while (parent[x] != x) {
            parent[x] = parent[parent[x]];
            x = parent[x];
        }
        return x;
    }
    void join(int a, int b)
    {
        a = find(a);
        b = find(b);
        if (a != b) {
            parent[std::max(a, b)] = std::min(a, b);
        }
    }
};

bool share(const ThreadInput &a, const ThreadInput &b, const QSet<uint> &own)
{
    for (uint p : a.people) {
        if (!own.contains(p) && b.people.contains(p)) {
            return true;
        }
    }
    return false;
}
}

QHash<QString, quint64> buildThreads(const QList<ThreadInput> &rows, const QSet<uint> &own)
{
    const int n = int(rows.size());
    Sets sets;
    sets.parent.reserve(size_t(n) * 2);
    for (int i = 0; i < n; ++i) {
        sets.add();
    }
    // Each Message-ID seen gets a place of its own, so two replies to a
    // message this PC doesn't have still meet there.
    QHash<quint64, int> idNode;
    idNode.reserve(n * 2);
    const auto node = [&](quint64 id) {
        auto it = idNode.constFind(id);
        if (it != idNode.cend()) {
            return *it;
        }
        const int k = sets.add();
        idNode.insert(id, k);
        return k;
    };
    for (int i = 0; i < n; ++i) {
        const ThreadInput &r = rows.at(i);
        if (r.id != 0) {
            sets.join(i, node(r.id));
        }
        for (quint64 ref : r.references) {
            if (ref != 0) {
                sets.join(i, node(ref));
            }
        }
    }

    QHash<QString, QList<int>> byTopic;
    for (int i = 0; i < n; ++i) {
        if (!rows.at(i).topic.isEmpty()) {
            byTopic[rows.at(i).topic].append(i);
        }
    }
    constexpr qint64 window = 14 * 24 * 60 * 60;
    for (QList<int> &group : byTopic) {
        if (group.size() < 2) {
            continue;
        }
        std::sort(group.begin(), group.end(), [&rows](int a, int b) {
            return rows.at(a).date < rows.at(b).date;
        });
        for (int a = 1; a < group.size(); ++a) {
            const ThreadInput &r = rows.at(group.at(a));
            if (!r.reply || !r.references.isEmpty()) {
                continue;
            }
            for (int b = a - 1, looked = 0; b >= 0 && looked < 64; --b, ++looked) {
                const ThreadInput &s = rows.at(group.at(b));
                if (r.date - s.date > window) {
                    break;
                }
                if (share(r, s, own)) {
                    sets.join(group.at(a), group.at(b));
                    break;
                }
            }
        }
    }

    QHash<int, quint64> smallest;
    for (auto it = idNode.cbegin(); it != idNode.cend(); ++it) {
        const int root = sets.find(it.value());
        auto s = smallest.find(root);
        if (s == smallest.end()) {
            smallest.insert(root, it.key());
        } else if (it.key() < *s) {
            *s = it.key();
        }
    }
    QHash<QString, quint64> out;
    out.reserve(n);
    for (int i = 0; i < n; ++i) {
        const int root = sets.find(i);
        quint64 id = smallest.value(root, 0);
        if (id == 0) {
            // No Message-ID anywhere in it: named after its first message.
            id = quint64(qHash(rows.at(root).key, 0)) | 1;
        }
        out.insert(rows.at(i).key, id);
    }
    return out;
}
