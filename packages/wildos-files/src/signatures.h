#pragma once

#include <QObject>
#include <QProcess>
#include <QPointer>
#include <QQmlEngine>
#include <QUrl>
#include <QVariantList>

// Properties > Digital Signatures for Windows programs and installers, as
// Windows shows it: who signed the file, with which digest and when, and
// whether the signature checks out against the trusted certificate
// authorities. Read with osslsigncode, which Loomra OS already has for App
// Bridge, and only when a Windows program's Properties opens. Revocation
// lists are not fetched, so opening Properties never goes online.
class Signatures : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QUrl url READ url WRITE setUrl NOTIFY urlChanged)
    Q_PROPERTY(bool checking READ checking NOTIFY changed)
    // [{ signer, issuer, digest, timestamp, shortTimestamp, ok }], primary
    // signature first.
    Q_PROPERTY(QVariantList list READ list NOTIFY changed)

public:
    explicit Signatures(QObject *parent = nullptr);
    ~Signatures() override;

    QUrl url() const { return m_url; }
    void setUrl(const QUrl &url);
    bool checking() const { return m_process != nullptr; }
    QVariantList list() const { return m_list; }

    // The kinds osslsigncode reads signatures from.
    static bool signable(const QUrl &url);

Q_SIGNALS:
    void urlChanged();
    void changed();

private:
    void parse(const QString &output);

    QUrl m_url;
    QVariantList m_list;
    QPointer<QProcess> m_process;
};
