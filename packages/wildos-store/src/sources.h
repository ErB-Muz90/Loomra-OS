#pragma once

#include <QByteArray>
#include <QObject>
#include <QQmlEngine>
#include <QVariantList>
#include <QVariantMap>

class QNetworkAccessManager;

// Where the Store gets apps from, for its Settings page: Flathub and any
// other Flatpak source someone added, which can be switched off or removed,
// and Loomra OS's own package repositories, which are listed but never
// changed here (a third-party apt repository can break Loomra OS updates).
//
// Adding a source starts from a .flatpakrepo, by its https address or as a
// file. look() reads it and says what it is; add() adds it once the person
// has seen that. A source whose file carries no signing key is refused.
class Sources : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // Each {name, title, address, homepage, comment, kind ("flatpak" or
    // "system"), enabled, locked, removable, apps, only, installed}.
    Q_PROPERTY(QVariantList list READ list NOTIFY changed)
    // The source being switched or removed, so its row can show it.
    Q_PROPERTY(QString busyName READ busyName NOTIFY changed)
    // Why the last switch or removal didn't happen, until the next.
    Q_PROPERTY(QString message READ message NOTIFY changed)
    // Adding: "", reading, ready, problem, adding or added.
    Q_PROPERTY(QString previewState READ previewState NOTIFY previewChanged)
    // {title, homepage, comment, description, address, problem}.
    Q_PROPERTY(QVariantMap preview READ preview NOTIFY previewChanged)

public:
    explicit Sources(QObject *parent = nullptr);

    static Sources *create(QQmlEngine *, QJSEngine *);

    QVariantList list() const;
    QString busyName() const { return m_busy; }
    QString message() const { return m_message; }
    QString previewState() const { return m_previewState; }
    QVariantMap preview() const { return m_preview; }

    Q_INVOKABLE void setEnabled(const QString &name, bool enabled);
    // uninstallApps takes the apps installed from it too; otherwise they
    // stay and stop getting updates.
    Q_INVOKABLE void remove(const QString &name, bool uninstallApps);
    // Apps on this PC that came from the source.
    Q_INVOKABLE int installedFrom(const QString &name) const;
    // Reads the sources again, in case one was changed outside the Store.
    Q_INVOKABLE void refresh();
    // An https address (flatpak+https: too), a path or a file: URL.
    Q_INVOKABLE void look(const QString &address);
    Q_INVOKABLE void add();
    Q_INVOKABLE void clearPreview();
    // A .flatpakrepo, as a file or a link, for a source other than Flathub:
    // the Store opens Settings to add it.
    Q_INVOKABLE static bool isSourceFile(const QString &argument);

    // The checks look() makes, without the fetching. nameHint is the file's
    // name, which usually makes a good remote name ("flathub-beta").
    struct Parsed {
        QString name;
        QString title;
        QString homepage;
        QString comment;
        QString description;
        QString url;
        QString problem;
    };
    static Parsed parse(const QByteArray &data, const QString &nameHint, const QStringList &takenNames, const QStringList &takenUrls);

Q_SIGNALS:
    void changed();
    void previewChanged();

private:
    void read(const QByteArray &data, const QString &nameHint, const QString &address);
    void fail(const QString &problem, const QString &address);

    QNetworkAccessManager *m_network = nullptr;
    QString m_busy;
    QString m_message;
    QString m_previewState;
    QVariantMap m_preview;
    QByteArray m_data;
    QString m_name;
    int m_generation = 0;
};
