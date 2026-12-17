#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

// A link to a FEIG reader that exchanges complete protocol frames.
class Transport {
public:
    virtual ~Transport() = default;
    virtual bool open(QString *error) = 0;
    virtual void close() = 0;
    virtual bool isOpen() const = 0;
    // Sends one request frame and returns the reply frame. `lost` is set when
    // the reader itself is gone (unplugged, driver error), as opposed to a
    // reply that reports a tag problem.
    virtual QByteArray transceive(const QByteArray &request, QString *error, bool *lost) = 0;
    virtual QString name() const = 0;

    // Alternative ways of exchanging frames that a transport can try when the
    // reader doesn't answer the default one.
    virtual int methodCount() const { return 1; }
    virtual void setMethod(int) {}
    virtual QString methodName(int) const { return {}; }
    // Facts about the device and driver for diagnostics.
    virtual QStringList details() const { return {}; }
};
