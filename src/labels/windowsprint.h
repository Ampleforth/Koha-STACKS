#pragma once

#include <QtGlobal>

#ifdef Q_OS_WIN
#include <QList>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <qt_windows.h>

namespace WindowsPrint {
enum class Status { Printed, Cancelled, StartError, PageError, PrintError };
struct Result {
    Status status;
    qsizetype page = 0;
};

Result printLabels(const QString &printer, const QString &title, const QSizeF &stock,
                   double appTopInsetMm, const QList<QList<QRectF>> &pages, bool showDialog);
bool drawLabelMarks(HDC device, const QList<QRectF> &marks, const QPointF &dotsPerMm, const QPoint &origin);
}
#endif
