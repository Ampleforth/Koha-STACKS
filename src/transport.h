#pragma once

#include <QByteArray>
#include <QString>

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
};
