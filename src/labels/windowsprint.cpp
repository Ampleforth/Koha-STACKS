#include "windowsprint.h"

#ifdef Q_OS_WIN
#include <QByteArray>
#include <QGuiApplication>
#include <QPageSize>
#include <QPrinterInfo>
#include <QScopeGuard>
#include <QWindow>
#include <commdlg.h>
#include <winspool.h>
#include <algorithm>
#include <cstring>
#include <iterator>
#include <string>

namespace {
struct PrintSelection {
    PRINTDLGEXW data{};

    ~PrintSelection() {
        if (data.hDC)
            DeleteDC(data.hDC);
        if (data.hDevMode)
            GlobalFree(data.hDevMode);
        if (data.hDevNames)
            GlobalFree(data.hDevNames);
    }
};

HGLOBAL printerSelection(const QString &name) {
    constexpr wchar_t driver[] = L"WINSPOOL";
    const auto printer = name.toStdWString();
    constexpr size_t driverOffset = sizeof(DEVNAMES) / sizeof(wchar_t);
    constexpr size_t deviceOffset = driverOffset + std::size(driver);
    const auto outputOffset = deviceOffset + printer.size() + 1;
    auto memory = GlobalAlloc(GHND, (outputOffset + 1) * sizeof(wchar_t));
    if (!memory)
        return nullptr;
    auto *names = static_cast<DEVNAMES *>(GlobalLock(memory));
    if (!names) {
        GlobalFree(memory);
        return nullptr;
    }
    names->wDriverOffset = static_cast<WORD>(driverOffset);
    names->wDeviceOffset = static_cast<WORD>(deviceOffset);
    names->wOutputOffset = static_cast<WORD>(outputOffset);
    auto *strings = reinterpret_cast<wchar_t *>(names);
    std::copy_n(driver, std::size(driver), strings + driverOffset);
    std::copy(printer.cbegin(), printer.cend(), strings + deviceOffset);
    GlobalUnlock(memory);
    return memory;
}

bool openPrinterDevice(PRINTDLGEXW &selection, const QString &printer) {
    if (printer.isEmpty())
        return false;
    auto name = printer.toStdWString();
    HANDLE queue = nullptr;
    if (!OpenPrinterW(name.data(), &queue, nullptr))
        return false;
    const auto closeQueue = qScopeGuard([&] { ClosePrinter(queue); });
    const LONG size = DocumentPropertiesW(nullptr, queue, name.data(), nullptr, nullptr, 0);
    if (size <= 0)
        return false;

    selection.hDevMode = GlobalAlloc(GHND, size);
    if (!selection.hDevMode)
        return false;
    auto *settings = static_cast<DEVMODEW *>(GlobalLock(selection.hDevMode));
    if (!settings)
        return false;
    const auto unlockSettings = qScopeGuard([&] { GlobalUnlock(selection.hDevMode); });
    if (DocumentPropertiesW(nullptr, queue, name.data(), settings, nullptr, DM_OUT_BUFFER) != IDOK)
        return false;
    if (settings->dmFields & DM_COPIES)
        settings->dmCopies = 1;
    selection.hDC = CreateDCW(L"WINSPOOL", name.c_str(), nullptr, settings);
    return selection.hDC != nullptr;
}

QPointF dotsPerMillimeter(HDC device) {
    return {GetDeviceCaps(device, LOGPIXELSX) / 25.4, GetDeviceCaps(device, LOGPIXELSY) / 25.4};
}

void requestStock(PRINTDLGEXW &dialog, const QSizeF &stock, const QPointF &dotsPerMm) {
    constexpr double toleranceMm = 0.5;
    if (GetDeviceCaps(dialog.hDC, PHYSICALWIDTH) / dotsPerMm.x() + toleranceMm >= stock.width()
        && GetDeviceCaps(dialog.hDC, PHYSICALHEIGHT) / dotsPerMm.y() + toleranceMm >= stock.height())
        return;

    if (!dialog.hDevMode || !dialog.hDevNames)
        return;
    const auto *names = static_cast<const DEVNAMES *>(GlobalLock(dialog.hDevNames));
    if (!names)
        return;
    const auto printer = QString::fromWCharArray(reinterpret_cast<const wchar_t *>(names) + names->wDeviceOffset);
    GlobalUnlock(dialog.hDevNames);

    auto printerName = printer.toStdWString();
    HANDLE queue = nullptr;
    if (!OpenPrinterW(printerName.data(), &queue, nullptr))
        return;
    const auto closeQueue = qScopeGuard([&] { ClosePrinter(queue); });
    const LONG bufferSize = DocumentPropertiesW(nullptr, queue, printerName.data(), nullptr, nullptr, 0);
    if (bufferSize <= 0)
        return;

    const auto *selectedSettings = static_cast<const DEVMODEW *>(GlobalLock(dialog.hDevMode));
    if (!selectedSettings)
        return;
    const auto unlockSettings = qScopeGuard([&] { GlobalUnlock(dialog.hDevMode); });
    const size_t settingsSize = size_t(selectedSettings->dmSize) + selectedSettings->dmDriverExtra;
    if (settingsSize > GlobalSize(dialog.hDevMode))
        return;
    QByteArray requested(qMax<qsizetype>(bufferSize, settingsSize), '\0');
    std::memcpy(requested.data(), selectedSettings, settingsSize);
    auto *settings = reinterpret_cast<DEVMODEW *>(requested.data());
    const QSizeF paper = settings->dmOrientation == DMORIENT_LANDSCAPE ? stock.transposed() : stock;
    settings->dmFields &= ~(DM_FORMNAME | DM_PAPERLENGTH | DM_PAPERWIDTH);
    settings->dmFields |= DM_PAPERSIZE;
    settings->dmPaperSize = DMPAPER_USER;
    for (const auto &form : QPrinterInfo::printerInfo(printer).supportedPageSizes()) {
        const auto dimensions = form.size(QPageSize::Millimeter);
        if (form.windowsId() > 0 && qAbs(dimensions.width() - paper.width()) <= toleranceMm
            && qAbs(dimensions.height() - paper.height()) <= toleranceMm) {
            settings->dmPaperSize = static_cast<short>(form.windowsId());
            break;
        }
    }
    if (settings->dmPaperSize == DMPAPER_USER) {
        settings->dmFields |= DM_PAPERLENGTH | DM_PAPERWIDTH;
        settings->dmPaperWidth = static_cast<short>(qRound(paper.width() * 10));
        settings->dmPaperLength = static_cast<short>(qRound(paper.height() * 10));
    }
    QByteArray validated(bufferSize, Qt::Uninitialized);
    auto *driverSettings = reinterpret_cast<DEVMODEW *>(validated.data());
    if (DocumentPropertiesW(nullptr, queue, printerName.data(), driverSettings, settings,
                            DM_IN_BUFFER | DM_OUT_BUFFER) == IDOK) {
        if (auto device = ResetDCW(dialog.hDC, driverSettings))
            dialog.hDC = device;
    }
}
}

bool WindowsPrint::drawLabelMarks(HDC device, const QList<QRectF> &marks, const QPointF &dotsPerMm, const QPoint &origin) {
    const auto brush = reinterpret_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    for (const auto &mark : marks) {
        const RECT bounds{origin.x() + qRound(mark.left() * dotsPerMm.x()),
                          origin.y() + qRound(mark.top() * dotsPerMm.y()),
                          origin.x() + qRound(mark.right() * dotsPerMm.x()),
                          origin.y() + qRound(mark.bottom() * dotsPerMm.y())};
        if (bounds.right > bounds.left && bounds.bottom > bounds.top && !FillRect(device, &bounds, brush))
            return false;
    }
    return true;
}

WindowsPrint::Result WindowsPrint::printLabels(const QString &printer, const QString &title, const QSizeF &stock,
                                             double appTopInsetMm, const QList<QList<QRectF>> &pages, bool showDialog) {
    PrintSelection target;
    auto &selection = target.data;
    if (!printer.isEmpty()) {
        selection.hDevNames = printerSelection(printer);
        if (!selection.hDevNames)
            return {Status::StartError};
    }
    if (showDialog) {
        selection.lStructSize = sizeof(selection);
        auto *window = QGuiApplication::focusWindow();
        selection.hwndOwner = window ? reinterpret_cast<HWND>(window->winId()) : GetDesktopWindow();
        selection.Flags = PD_RETURNDC | PD_USEDEVMODECOPIESANDCOLLATE | PD_NOPAGENUMS | PD_NOSELECTION | PD_NOCURRENTPAGE;
        selection.nStartPage = START_PAGE_GENERAL;
        selection.nCopies = 1;
        if (FAILED(PrintDlgExW(&selection)))
            return {Status::StartError};
        if (selection.dwResultAction != PD_RESULT_PRINT)
            return {Status::Cancelled};
    } else if (!openPrinterDevice(selection, printer)) {
        return {Status::StartError};
    }
    if (!selection.hDC)
        return {Status::StartError};

    auto dotsPerMm = dotsPerMillimeter(selection.hDC);
    if (dotsPerMm.x() <= 0 || dotsPerMm.y() <= 0)
        return {Status::StartError};
    requestStock(selection, stock, dotsPerMm);
    dotsPerMm = dotsPerMillimeter(selection.hDC);
    if (dotsPerMm.x() <= 0 || dotsPerMm.y() <= 0)
        return {Status::StartError};
    if (!SetMapMode(selection.hDC, MM_TEXT))
        return {Status::StartError};

    // Keep the label's left and top offsets relative to the printable corner.
    // Subtract any hardware margin from the optional app top margin.
    const QPoint origin(0, -qBound(0, GetDeviceCaps(selection.hDC, PHYSICALOFFSETY), qRound(appTopInsetMm * dotsPerMm.y())));
    const auto docName = title.toStdWString();
    DOCINFOW job{};
    job.cbSize = sizeof(job);
    job.lpszDocName = docName.c_str();
    if (selection.Flags & PD_PRINTTOFILE)
        job.lpszOutput = L"FILE:";
    if (StartDocW(selection.hDC, &job) <= 0)
        return {Status::StartError};
    for (qsizetype i = 0; i < pages.size(); ++i) {
        if (StartPage(selection.hDC) <= 0) {
            AbortDoc(selection.hDC);
            return {Status::PageError, i + 1};
        }
        if (!drawLabelMarks(selection.hDC, pages.at(i), dotsPerMm, origin) || EndPage(selection.hDC) <= 0) {
            AbortDoc(selection.hDC);
            return {Status::PrintError};
        }
    }
    return {EndDoc(selection.hDC) > 0 ? Status::Printed : Status::PrintError};
}
#endif
