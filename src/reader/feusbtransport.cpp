#include "feusbtransport.h"

#include "feigprotocol.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <cstring>

namespace {

QString tr(const char *text) { return QCoreApplication::translate("FeusbTransport", text); }

#if defined(Q_OS_WIN)
const QString libraryFile = QStringLiteral("feusb.dll");
#else
const QString libraryFile = QStringLiteral("libfeusb.so");
#endif

// FEUSB_ScanAndOpen option: open the first FEIG USB device found.
constexpr int ScanFirst = 0x01;
// The bulk-pipe interface every current FEIG HF reader uses ("OBID-RCI" is
// the control-transfer interface of the first ID ISC.MR100-U/PRH100-U units).
constexpr char Interface[] = "OBID-RCI2";
// FEUSB error code for a reply that never came; every other error means the
// device is no longer usable.
constexpr int Timeout = -1130;

} // namespace

FeusbTransport::FeusbTransport() = default;

FeusbTransport::~FeusbTransport() {
    close();
}

QString FeusbTransport::libraryLocation() {
    const QString local = QDir(QCoreApplication::applicationDirPath()).filePath(libraryFile);
    if (QFileInfo::exists(local))
        return QDir::toNativeSeparators(local);
#if defined(Q_OS_WIN)
    // LoadLibrary searches PATH too; QStandardPaths::findExecutable wouldn't
    // find a DLL, so look through it here.
    for (const QString &dir : qEnvironmentVariable("PATH").split(u';', Qt::SkipEmptyParts)) {
        const QString candidate = QDir(dir).filePath(libraryFile);
        if (QFileInfo::exists(candidate))
            return QDir::toNativeSeparators(candidate);
    }
    const QString system = QDir(qEnvironmentVariable("SystemRoot") + "/System32").filePath(libraryFile);
    if (QFileInfo::exists(system))
        return QDir::toNativeSeparators(system);
#else
    for (const QString &dir : {QStringLiteral("/usr/local/lib"), QStringLiteral("/usr/lib"), QStringLiteral("/usr/lib64")})
        if (QFileInfo::exists(dir + "/" + libraryFile))
            return dir + "/" + libraryFile;
#endif
    return {};
}

bool FeusbTransport::load(QString *error) {
    if (m_library.isLoaded())
        return true;
    const QString location = libraryLocation();
    m_library.setFileName(location.isEmpty() ? libraryFile : location);
    if (!m_library.load()) {
        if (error)
            *error = tr("%1 wasn't found. Copy the 64-bit %1 from FEIG's USB driver package next to TagMagic.exe.")
                         .arg(libraryFile);
        return false;
    }
    m_scanAndOpen = reinterpret_cast<ScanAndOpenFn>(m_library.resolve("FEUSB_ScanAndOpen"));
    m_closeDevice = reinterpret_cast<CloseDeviceFn>(m_library.resolve("FEUSB_CloseDevice"));
    m_transceive = reinterpret_cast<TransceiveFn>(m_library.resolve("FEUSB_Transceive"));
    m_errorText = reinterpret_cast<ErrorTextFn>(m_library.resolve("FEUSB_GetErrorText"));
    m_devicePara = reinterpret_cast<DeviceParaFn>(m_library.resolve("FEUSB_GetDevicePara"));
    m_version = reinterpret_cast<VersionFn>(m_library.resolve("FEUSB_GetDLLVersion"));
    m_transmit = reinterpret_cast<TransmitFn>(m_library.resolve("FEUSB_Transmit"));
    m_receive = reinterpret_cast<ReceiveFn>(m_library.resolve("FEUSB_Receive"));
    if (!m_scanAndOpen || !m_closeDevice || !m_transceive) {
        m_library.unload();
        if (error)
            *error = tr("%1 doesn't have the FEUSB functions Tag Magic needs.").arg(m_library.fileName());
        return false;
    }
    return true;
}

QString FeusbTransport::errorText(int code) const {
    if (m_errorText) {
        char text[256] = {};
        if (m_errorText(code, text) == 0 && text[0])
            return QString::fromLatin1(text);
    }
    return tr("FEUSB error %1").arg(code);
}

bool FeusbTransport::open(QString *error) {
    if (isOpen())
        return true;
    if (!load(error))
        return false;
    // BiblioChip opens the reader the same way: a zeroed FEUSB_SCANSEARCH
    // (96 bytes; the buffer is larger to be safe) matches any FEIG device.
    alignas(8) char search[256] = {};
    const int handle = m_scanAndOpen(ScanFirst, search);
    if (handle <= 0) {
        if (error)
            *error = handle == -1112 ? tr("No FEIG USB reader was found. Check the cable and FEIG's USB driver.")
                                     : errorText(handle);
        return false;
    }
    m_handle = handle;
    m_device = devicePara("DeviceName");
    if (const QString id = devicePara("Device-ID"); !id.isEmpty())
        m_device += (m_device.isEmpty() ? QString() : QStringLiteral(" ")) + tr("(device ID %1)").arg(id);
    return true;
}

QString FeusbTransport::devicePara(const char *key) const {
    if (!m_devicePara || m_handle <= 0)
        return {};
    char name[64] = {}, value[256] = {};
    qstrncpy(name, key, sizeof name);
    if (m_devicePara(m_handle, name, value) != 0)
        return {};
    return QString::fromLatin1(value).trimmed();
}

QString FeusbTransport::methodName(int method) const {
    return method == 1 ? tr("FEUSB_Transmit + FEUSB_Receive") : tr("FEUSB_Transceive");
}

QStringList FeusbTransport::details() const {
    QStringList lines;
    lines << tr("Library: %1").arg(QDir::toNativeSeparators(m_library.fileName()));
    if (m_version) {
        char text[64] = {};
        if (m_version(text) == 0)
            lines << tr("feusb.dll version: %1").arg(QString::fromLatin1(text));
    }
    for (const char *key : {"DeviceName", "FamilyName", "Device-ID", "Timeout"})
        lines << QStringLiteral("%1: %2").arg(QLatin1String(key), devicePara(key).isEmpty() ? tr("(not available)") : devicePara(key));
    return lines;
}

void FeusbTransport::close() {
    if (m_handle > 0 && m_closeDevice)
        m_closeDevice(m_handle);
    m_handle = 0;
}

QByteArray FeusbTransport::transceive(const QByteArray &request, QString *error, bool *lost) {
    if (lost)
        *lost = false;
    if (!isOpen()) {
        if (error)
            *error = tr("The reader isn't open.");
        if (lost)
            *lost = true;
        return {};
    }
    char interfaceName[sizeof Interface];
    memcpy(interfaceName, Interface, sizeof Interface);
    QByteArray send = request;
    QByteArray reply(4096, '\0');
    auto *out = reinterpret_cast<unsigned char *>(send.data());
    auto *in = reinterpret_cast<unsigned char *>(reply.data());
    int received = 0;
    if (m_method == 1 && m_transmit && m_receive) {
        received = m_transmit(m_handle, interfaceName, out, int(send.size()));
        if (received >= 0)
            received = m_receive(m_handle, interfaceName, in, int(reply.size()));
    } else {
        received = m_transceive(m_handle, interfaceName, 0, out, int(send.size()), in, int(reply.size()));
    }
    if (received < 0) {
        if (error)
            *error = errorText(received);
        if (lost)
            *lost = received != Timeout;
        return {};
    }
    // The return value is the byte count; if a driver reports 0, trust the
    // length in the frame itself.
    const int length = received > 0 ? received : feig::frameLength(reply);
    if (length <= 0 && error)
        *error = tr("FEUSB returned %1 with no reply data.").arg(received);
    return reply.left(qBound(0, length, int(reply.size())));
}

QString FeusbTransport::name() const {
    QString version;
    if (m_version) {
        char text[64] = {};
        if (m_version(text) == 0)
            version = QString::fromLatin1(text);
    }
    const QString device = m_device.isEmpty() ? tr("FEIG USB reader") : m_device;
    return version.isEmpty() ? device : tr("%1 · feusb %2").arg(device, version);
}
