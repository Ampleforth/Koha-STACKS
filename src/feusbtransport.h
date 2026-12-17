#pragma once

#include "transport.h"

#include <QLibrary>

// FEIG's 32-bit DLLs use __stdcall (callers don't pop the arguments); x64 has
// a single calling convention, so this only matters for 32-bit builds.
#if defined(_WIN32)
#define FEUSB_CALL __stdcall
#else
#define FEUSB_CALL
#endif

// FEIG USB readers through FEIG's feusb.dll (libfeusb.so on Linux), loaded at
// run time so the app starts without it. The DLL ships with FEIG's USB driver
// package; the 64-bit copy goes next to Retagger.exe.
class FeusbTransport final : public Transport {
public:
    FeusbTransport();
    ~FeusbTransport() override;

    bool open(QString *error) override;
    void close() override;
    bool isOpen() const override { return m_handle > 0; }
    QByteArray transceive(const QByteArray &request, QString *error, bool *lost) override;
    QString name() const override;

    // Where the library would be loaded from, or empty when it can't be found.
    static QString libraryLocation();

private:
    bool load(QString *error);
    QString errorText(int code) const;

    using ScanAndOpenFn = int(FEUSB_CALL *)(int, void *);
    using CloseDeviceFn = int(FEUSB_CALL *)(int);
    using TransceiveFn = int(FEUSB_CALL *)(int, char *, int, unsigned char *, int, unsigned char *, int);
    using ErrorTextFn = int(FEUSB_CALL *)(int, char *);
    using DeviceParaFn = int(FEUSB_CALL *)(int, char *, char *);
    using VersionFn = int(FEUSB_CALL *)(char *);

    QLibrary m_library;
    int m_handle = 0;
    QString m_device;
    ScanAndOpenFn m_scanAndOpen = nullptr;
    CloseDeviceFn m_closeDevice = nullptr;
    TransceiveFn m_transceive = nullptr;
    ErrorTextFn m_errorText = nullptr;
    DeviceParaFn m_devicePara = nullptr;
    VersionFn m_version = nullptr;
};
