#pragma once

#include "reading.h"
#include "sysfiles.h"

#include <QVariantList>

// The temperatures worth watching, in one list: the processor, the
// graphics card, the liquid of a cooler Loomra OS drives, and drives that can
// be read without waking them.
class Temperatures : public SystemReading
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // Each {name, degrees}, in that order, leaving out what this PC lacks.
    Q_PROPERTY(QVariantList rows READ rows NOTIFY changed)

public:
    static Temperatures *instance();
    static Temperatures *create(QQmlEngine *, QJSEngine *engine);

    QVariantList rows() const { return m_rows; }

protected:
    void start() override;
    void stop() override;
    void read() override;

private:
    explicit Temperatures(QObject *parent = nullptr);
    void askCooler();

    QList<SysFiles::Drive> m_drives;
    double m_liquid = -1;
    bool m_askingCooler = false;
    QVariantList m_rows;
};
