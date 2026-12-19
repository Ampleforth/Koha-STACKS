#include "spinelabels.h"

#include <algorithm>
#include "siplookup.h"
#include "credentials.h"
#include "kohaapi.h"
#include "windowsprint.h"

#include <QBuffer>
#include <QDir>
#include <QCryptographicHash>
#include <QFileInfo>
#include <QFontDatabase>
#include <QImage>
#include <QJsonDocument>
#include <QPainter>
#include <QPrintDialog>
#include <QPrinter>
#include <QPrinterInfo>
#include <QtMath>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTextBoundaryFinder>
#include <QTextCharFormat>
#include <QTextLayout>
#include <QTransform>
#include <QUuid>

namespace {
constexpr int pixelsPerMm = 12;
constexpr double labelSideInsetMm = 25.4 / 8.0;
constexpr double labelTopInsetMm = 25.4 / 16.0;
#ifdef Q_OS_WIN
constexpr double labelFeedOffsetMm = 25.4 * (3.0 / 32.0);
constexpr double labelLeftOffsetMm = 25.4 / 8.0;
#else
constexpr double labelFeedOffsetMm = 0;
constexpr double labelLeftOffsetMm = 0;
#endif
constexpr double lineTighteningPixels = 0.75 * 25.4 / 72 * pixelsPerMm;

const QRegularExpression titleWordPattern(R"([\p{L}\p{N}][\p{L}\p{N}\p{M}]*(?:['’‐‑-][\p{L}\p{N}][\p{L}\p{N}\p{M}]*)*)");

QString foldedTitleWord(QString word) {
    return word.replace(QChar(0x2019), '\'').normalized(QString::NormalizationForm_C).toCaseFolded();
}

QStringList parseTitleWords(const QString &text) {
    QStringList words;
    auto matches = titleWordPattern.globalMatch(text);
    while (matches.hasNext())
        words.append(foldedTitleWord(matches.next().captured()));
    words.removeDuplicates();
    return words;
}

std::optional<QStringList> readTitleWords(const QVariant &value) {
    if (value.metaType().id() != QMetaType::QVariantList)
        return std::nullopt;
    QStringList words;
    for (const auto &entry : value.toList()) {
        if (entry.metaType().id() != QMetaType::QString)
            return std::nullopt;
        const auto word = entry.toString().trimmed();
        if (titleWordPattern.match(word).capturedLength() != word.size() || word.isEmpty())
            return std::nullopt;
        words.append(foldedTitleWord(word));
    }
    words.removeDuplicates();
    return words;
}

QString id() {
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

qsizetype findId(const QVariantList &list, const QString &key) {
    for (qsizetype i = 0; i < list.size(); ++i) {
        if (list[i].toMap().value("id").toString() == key)
            return i;
    }
    return -1;
}

bool validField(const QString &field) {
    static const QRegularExpression code("^(?:[A-Z0-9]{2,24}|[A-Z]+(?:\\.[A-Za-z0-9_]+)+)$");
    return code.match(field).hasMatch();
}

bool safeValue(const QString &value) {
    return value.size() <= 1024 && !value.contains('|') && !value.contains('\r')
           && !value.contains('\n') && !value.contains(QChar::Null);
}

QString accountKey(const QVariantMap &settings) {
    QVariantList parts;
    for (const auto *key : {"host", "port", "institution", "username", "tls"})
        parts.append(settings.value(key));
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument::fromVariant(parts).toJson(QJsonDocument::Compact),
                                                       QCryptographicHash::Sha256).toHex());
}

QString trimField(QString value, const QVariantMap &line) {
    const auto mode = line.value("trimMode").toString();
    if (mode == "firstChars" || mode == "lastChars") {
        const bool fromStart = mode == "firstChars";
        QTextBoundaryFinder boundaries(QTextBoundaryFinder::Grapheme, value);
        if (!fromStart)
            boundaries.toEnd();
        const int count = qBound(1, line.value("trimCount").toInt(), 1024);
        for (int i = 0; i < count; ++i) {
            const auto index = fromStart ? boundaries.toNextBoundary() : boundaries.toPreviousBoundary();
            if (index < 0)
                return value;
        }
        return fromStart ? value.left(boundaries.position()) : value.mid(boundaries.position());
    }
    const auto delimiter = line.value("trimDelimiter").toString();
    if (mode.isEmpty() || delimiter.isEmpty())
        return value;
    qsizetype index = -1;
    if (mode.endsWith("Last")) {
        index = value.lastIndexOf(delimiter);
    } else {
        const int count = mode.endsWith("Nth") ? qBound(1, line.value("trimOccurrence").toInt(), 1024) : 1;
        qsizetype start = 0;
        for (int i = 0; i < count; ++i) {
            index = value.indexOf(delimiter, start);
            if (index < 0)
                return value;
            start = index + delimiter.size();
        }
    }
    if (index < 0)
        return value;
    return mode.startsWith("before") ? value.left(index) : value.mid(index + delimiter.size());
}

QSizeF dimensions(const QVariantMap &label) {
    const double width = label.value("width").toDouble();
    const double height = label.value("height").toDouble();
    // Converting displayed inches back to millimeters can introduce rounding at the limits.
    constexpr double tolerance = 1e-8;
    return width >= 8 - tolerance && width <= 150 + tolerance
        && height >= 8 - tolerance && height <= 150 + tolerance ? QSizeF(width, height) : QSizeF();
}

struct RenderedLabel {
    QImage image;
    bool fits = false;
};

QString withHyphenationPoints(const QString &text) {
    QString result;
    result.reserve(text.size());
    QTextBoundaryFinder boundaries(QTextBoundaryFinder::Grapheme, text);
    qsizetype start = 0;
    bool previousLetter = false;
    for (auto end = boundaries.toNextBoundary(); end >= 0; end = boundaries.toNextBoundary()) {
        const auto cluster = QStringView(text).mid(start, end - start);
        const auto first = cluster.front();
        const bool letter = first.isHighSurrogate() && cluster.size() > 1
            ? QChar::isLetter(QChar::surrogateToUcs4(first, cluster.at(1))) : first.isLetter();
        if (previousLetter && letter)
            result.append(QChar::SoftHyphen);
        result.append(cluster);
        previousLetter = letter;
        start = end;
    }
    return result;
}

RenderedLabel renderLabel(const QVariantMap &label, const QVariantList &lines, const QVariantMap &theme,
                          bool usePrinterMargins, bool hyphenate) {
    const auto size = dimensions(label);
    if (!size.isValid() || lines.isEmpty())
        return {};
    QImage image(qRound(size.width() * pixelsPerMm), qRound(size.height() * pixelsPerMm), QImage::Format_RGB32);
    const auto fields = theme.value("fields").toStringList();
    image.fill(fields.isEmpty() ? QColor(Qt::white) : QColor(theme.value("background").toString()));
    const int sideInset = usePrinterMargins ? 0 : qCeil(pixelsPerMm * labelSideInsetMm);
    const int left = qMax(sideInset, qRound(pixelsPerMm * labelLeftOffsetMm));
    const int top = qRound(pixelsPerMm * labelFeedOffsetMm)
        + (usePrinterMargins ? 0 : qCeil(pixelsPerMm * labelTopInsetMm));
    const int width = image.width() - left - sideInset;
    if (width <= 0 || top >= image.height())
        return {image, false};
    QPainter painter(&image);
    painter.setRenderHint(QPainter::TextAntialiasing);
    painter.setPen(Qt::black);
    qreal y = top;
    qreal bottom = top;
    bool fits = true;
    QTextOption options(label.value("centered").toBool() ? Qt::AlignHCenter : Qt::AlignLeft);
    options.setWrapMode(QTextOption::WordWrap);
    const auto advance = [&](qreal height) {
        bottom = y + height;
        y = bottom - qMin(lineTighteningPixels, height * 0.06);
    };
    QString paragraph;
    QFont paragraphFont;
    QList<QTextLayout::FormatRange> formats;
    bool explicitBreak = false;
    const auto drawParagraph = [&] {
        if (!paragraph.isEmpty()) {
            QTextLayout layout(paragraph, paragraphFont, &image);
            layout.setTextOption(options);
            layout.setFormats(formats);
            layout.beginLayout();
            for (auto textLine = layout.createLine(); textLine.isValid(); textLine = layout.createLine()) {
                textLine.setLineWidth(width);
                textLine.setPosition(QPointF(0, y));
                fits = fits && textLine.naturalTextWidth() <= width;
                advance(textLine.height());
            }
            layout.endLayout();
            layout.draw(&painter, QPointF(left, 0));
        } else if (explicitBreak) {
            advance(QFontMetricsF(paragraphFont, &image).height());
        }
        paragraph.clear();
        formats.clear();
        explicitBreak = false;
    };
    painter.setClipRect(QRect(left, top, width, image.height() - top));
    for (qsizetype index = 0; index < lines.size(); ++index) {
        const auto line = lines.at(index).toMap();
        if (!line.value("sameLine").toBool())
            drawParagraph();
        auto value = line.value("text").toString();
        if (value.isEmpty())
            continue;
        QFont font(line.value("font").toString());
        font.setPixelSize(qRound(qBound(4., line.value("points").toDouble(), 96.) * 25.4 / 72 * pixelsPerMm));
        font.setBold(line.value("bold").toBool());
        QTextCharFormat format;
        format.setFont(font);
        if (!fields.isEmpty()) {
            const auto slot = line.value("colorIndex", index).toUInt();
            format.setForeground(QColor(fields.at(slot % fields.size())));
        }
        value.replace("\r\n", "\n").replace('\r', '\n');
        if (hyphenate)
            value = withHyphenationPoints(value);
        const auto parts = value.split('\n');
        for (qsizetype part = 0; part < parts.size(); ++part) {
            const auto &text = parts.at(part);
            if (paragraph.isEmpty())
                paragraphFont = font;
            if (!text.isEmpty()) {
                if (!paragraph.isEmpty() && !paragraph.back().isSpace() && !text.front().isSpace()) {
                    paragraph.append(' ');
                    ++formats.last().length;
                }
                formats.append({int(paragraph.size()), int(text.size()), format});
                paragraph.append(text);
            }
            if (part + 1 < parts.size()) {
                explicitBreak = true;
                drawParagraph();
                explicitBreak = true;
                paragraphFont = font;
            }
        }
    }
    drawParagraph();
    painter.end();
    return {image, fits && bottom <= image.height()};
}

RenderedLabel render(const QVariantMap &label, const QVariantList &lines, const QVariantMap &theme, bool usePrinterMargins) {
    auto original = renderLabel(label, lines, theme, usePrinterMargins, false);
    if (!original.fits && !original.image.isNull()) {
        // Qt draws a soft hyphen only when it wraps at that point.
        auto hyphenated = renderLabel(label, lines, theme, usePrinterMargins, true);
        if (hyphenated.fits)
            return hyphenated;
    }
    return original;
}

QList<QRectF> blackMarks(const QImage &image, const QSizeF &size) {
    QList<QRectF> marks;
    const double scaleX = size.width() / image.width();
    const double scaleY = size.height() / image.height();
    // Send solid black marks to avoid dithering the label background on thermal printers.
    for (int row = 0; row < image.height(); ++row) {
        const auto *pixels = reinterpret_cast<const QRgb *>(image.constScanLine(row));
        int run = -1;
        for (int col = 0; col <= image.width(); ++col) {
            const bool black = col < image.width() && qGray(pixels[col]) < 128;
            if (black && run < 0) {
                run = col;
            } else if (!black && run >= 0) {
                marks.append(QRectF(run * scaleX, row * scaleY, (col - run) * scaleX, scaleY));
                run = -1;
            }
        }
    }
    return marks;
}
}

SpineLabels::SpineLabels(const QString &storagePath, QObject *parent, CredentialStore *credentials)
    : QObject(parent), m_storagePath(storagePath),
      m_credentials(credentials ? *credentials : systemCredentials()), m_api(new KohaApi(this)) {
    connect(m_api, &KohaApi::finished, this, &SpineLabels::completeLookup);
    QFile file(m_storagePath);
    if (!file.exists())
        return;
    if (file.open(QIODevice::ReadOnly)) {
        const auto config = QJsonDocument::fromJson(file.readAll());
        if (config.isObject()) {
            const auto settings = config.toVariant().toMap();
            m_branches = settings.value("branches").toList();
            m_sipSettings = settings.value("sip").toMap();
            if (const auto words = readTitleWords(settings.value("skippedTitleWords")))
                m_skippedTitleWords = *words;
            if (settings.value("lookup").toString() == "sip")
                m_source = "sip";
            const auto printing = settings.value("printing").toMap();
            for (auto it = printing.cbegin(); it != printing.cend(); ++it)
                m_printSettings.insert(it.key(), it.value());
            return;
        }
    }
    report(tr("The spine label settings could not be read."));
}

bool SpineLabels::kohaConfigured() const {
    return !m_koha.value("url").toString().isEmpty() && !m_koha.value("clientId").toString().isEmpty()
        && !m_kohaSecret.isEmpty();
}

void SpineLabels::configure(const QVariantMap &settings) {
    const QVariantMap koha{{"url", settings.value("kohaUrl").toString()},
                           {"clientId", settings.value("kohaClientId").toString().trimmed()}};
    const auto secret = settings.value("kohaClientSecret").toString().trimmed();
    if (koha == m_koha && secret == m_kohaSecret)
        return;
    m_koha = koha;
    m_kohaSecret = secret;
    m_api->invalidateToken();
    emit kohaChanged();
}

QStringList SpineLabels::fonts() const {
    auto families = QFontDatabase::families();
    for (const auto &family : {QString("Arial Rounded MT Bold"), QString("Calibri"), QString("Tahoma")}) {
        if (!families.contains(family, Qt::CaseInsensitive))
            families.append(family);
    }
    families.sort(Qt::CaseInsensitive);
    return families;
}

void SpineLabels::report(const QString &message) {
    m_status = message;
    emit statusChanged();
}

bool SpineLabels::commit(const QVariantList &branches, const QVariantMap &sipSettings, const QVariantMap &printSettings,
                     const QString &source, const std::optional<QStringList> &skippedWords) {
    QDir dir = QFileInfo(m_storagePath).absoluteDir();
    QSaveFile file(m_storagePath);
    file.setDirectWriteFallback(false);
    const auto titleWords = skippedWords.value_or(m_skippedTitleWords);
    const auto data = QJsonDocument::fromVariant(QVariantMap{{"branches", branches}, {"sip", sipSettings},
        {"printing", printSettings}, {"lookup", source}, {"skippedTitleWords", titleWords}}).toJson();
    if (!dir.mkpath(".") || !file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        report(tr("Could not save settings: %1").arg(file.errorString()));
        return false;
    }
    const bool changedBranches = m_branches != branches;
    const bool changedSip = m_sipSettings != sipSettings;
    const bool changedPrint = m_printSettings != printSettings;
    const bool changedSource = m_source != source;
    const bool changedTitleWords = m_skippedTitleWords != titleWords;
    m_branches = branches;
    m_sipSettings = sipSettings;
    m_printSettings = printSettings;
    m_source = source;
    m_skippedTitleWords = titleWords;
    if (changedTitleWords && !m_item.isEmpty())
        m_item.insert("TITLE.first", firstWordForItem(m_item));
    if (changedBranches)
        emit branchesChanged();
    if (changedSip)
        emit sipSettingsChanged();
    if (changedPrint)
        emit printSettingsChanged();
    if (changedSource)
        emit sourceChanged();
    if (changedTitleWords) {
        emit skippedTitleWordsChanged();
        emit lookupChanged();
    }
    return true;
}

QStringList SpineLabels::defaultSkippedTitleWords() {
    return {"a", "an", "and", "as", "at", "but", "by", "for", "from", "in", "of", "on", "or", "the", "to", "with"};
}

bool SpineLabels::saveSkippedTitleWords(const QString &text) {
    const auto words = parseTitleWords(text);
    if (words != m_skippedTitleWords && !commit(m_branches, m_sipSettings, m_printSettings, m_source, words))
        return false;
    report(tr("Skipped title words saved."));
    return true;
}

QString SpineLabels::firstTitleWord(const QString &title, const QStringList &skippedWords) const {
    auto matches = titleWordPattern.globalMatch(title);
    while (matches.hasNext()) {
        const auto word = matches.next().captured();
        if (!skippedWords.contains(foldedTitleWord(word)))
            return word;
    }
    return {};
}

QString SpineLabels::firstWordForItem(const QVariantMap &item) const {
    const auto title = item.value("AJ").toString();
    return firstTitleWord(title.isEmpty() ? item.value("TITLE.first").toString() : title, m_skippedTitleWords);
}

bool SpineLabels::saveSource(const QString &source) {
    if (source != u"koha" && source != u"sip")
        return false;
    if (m_source == source)
        return true;
    if (!commit(m_branches, m_sipSettings, m_printSettings, source))
        return false;
    report(source == u"sip" ? tr("Items are looked up over SIP2.") : tr("Items are looked up in Koha."));
    return true;
}

bool SpineLabels::busy() const {
    return m_lookup || m_api->busy();
}

QStringList SpineLabels::printerNames() const {
    return QPrinterInfo::availablePrinterNames();
}

bool SpineLabels::savePrintSettings(double widthInches, double heightInches, const QString &printer, const QString &unit) {
    return savePrintSettings(widthInches, heightInches, printer, unit, m_printSettings.value("usePrinterMargins").toBool());
}

bool SpineLabels::savePrintSettings(double widthInches, double heightInches, const QString &printer,
                                const QString &unit, bool usePrinterMargins) {
    return savePrintSettings(widthInches, heightInches, printer, unit, usePrinterMargins,
                             m_printSettings.value("showWindowsPrintDialog").toBool());
}

bool SpineLabels::savePrintSettings(double widthInches, double heightInches, const QString &printer,
                                const QString &unit, bool usePrinterMargins, bool showWindowsPrintDialog) {
    if (unit != "in" && unit != "mm")
        return false;
    if (!dimensions({{"width", widthInches * 25.4}, {"height", heightInches * 25.4}}).isValid()) {
        report(tr("Enter label dimensions between 8 and 150 mm (about 0.32 to 5.90 inches)."));
        return false;
    }
    if (!printer.isEmpty() && !printerNames().contains(printer)) {
        report(tr("The selected printer is unavailable. Choose another printer or the system default."));
        return false;
    }
    auto settings = m_printSettings;
    settings.insert("widthInches", widthInches);
    settings.insert("heightInches", heightInches);
    settings.insert("printer", printer);
    settings.insert("unit", unit);
    settings.insert("usePrinterMargins", usePrinterMargins);
    settings.insert("showWindowsPrintDialog", showWindowsPrintDialog);
    if (!commit(m_branches, m_sipSettings, settings, m_source))
        return false;
    report(tr("Print settings saved."));
    return true;
}

bool SpineLabels::saveSipSettings(const QVariantMap &settings) {
    const auto host = settings.value("host").toString().trimmed();
    const auto institution = settings.value("institution").toString().trimmed();
    const auto username = settings.value("username").toString();
    const auto password = settings.value("password").toString();
    const int port = settings.value("port").toInt();
    if (host.isEmpty() || institution.isEmpty() || username.isEmpty() || port < 1 || port > 65535
        || !safeValue(host) || !safeValue(institution) || !safeValue(username) || !safeValue(password)) {
        report(tr("Enter a server, valid port, institution and username. SIP values cannot contain line breaks or pipes."));
        return false;
    }
    const QVariantMap sip = {{"host", host}, {"port", port}, {"institution", institution}, {"username", username},
                             {"tls", settings.value("tls").toBool()}, {"checksum", settings.value("checksum").toBool()}};
    // The password is only in the credential store, under a name made from the
    // server and user, so a saved one is only sent where it was saved for. An
    // empty field keeps it.
    const auto key = accountKey(sip);
    const auto oldKey = m_sipSettings.value("host").toString().isEmpty() ? QString() : accountKey(m_sipSettings);
    std::optional<QString> previous;
    if (password.isEmpty()) {
        previous = m_credentials.read(QStringLiteral("SIP"), key);
        if (!previous) {
            report(key == oldKey ? tr("Couldn't read the saved SIP password from %1. Unlock it, or enter the password again.")
                                       .arg(credentialStoreName())
                                 : tr("Enter the SIP password. A saved one is only sent to the server and user it was saved for."));
            return false;
        }
    } else if (!m_credentials.write(QStringLiteral("SIP"), key, password)) {
        report(tr("Couldn't save the SIP password in %1, so nothing was saved. STACKS never keeps it anywhere else.")
                   .arg(credentialStoreName()));
        return false;
    }
    if (!commit(m_branches, sip, m_printSettings, m_source))
        return false;
    if (!oldKey.isEmpty() && oldKey != key)
        m_credentials.remove(QStringLiteral("SIP"), oldKey);
    m_password = previous.value_or(password);
    m_passwordSet = true;
    report(tr("SIP settings saved."));
    return true;
}

bool SpineLabels::forgetSipPassword() {
    if (!m_sipSettings.value("host").toString().isEmpty()
        && !m_credentials.remove(QStringLiteral("SIP"), accountKey(m_sipSettings))) {
        report(tr("Couldn't remove the SIP password from %1.").arg(credentialStoreName()));
        return false;
    }
    m_password.clear();
    m_passwordSet = false;
    report(tr("The SIP password is forgotten. Enter it again to look items up over SIP2."));
    return true;
}

namespace {

QVariantList templateRules(const QVariantMap &label) {
    if (label.contains("matchRules"))
        return label.value("matchRules").toList();
    const auto code = label.value("matchCode").toString();
    const auto value = label.value("matchValue").toString();
    if (code.isEmpty() && value.isEmpty())
        return {};
    return {QVariantMap{{"code", code}, {"value", value}}};
}

QVariantMap shareableTemplate(const QVariantMap &label) {
    QVariantMap result{{"width", label.value("width").toDouble()}, {"height", label.value("height").toDouble()},
                       {"centered", label.value("centered").toBool()}};
    for (const auto *key : {"name", "matchCode", "matchValue"})
        result.insert(key, label.value(key).toString());
    if (label.contains("matchMode"))
        result.insert("matchMode", label.value("matchMode").toString());
    if (label.contains("matchRules")) {
        const auto rules = label.value("matchRules");
        if (rules.metaType().id() == QMetaType::QVariantList) {
            QVariantList normalized;
            for (const auto &entry : rules.toList()) {
                const auto rule = entry.toMap();
                normalized.append(QVariantMap{{"code", rule.value("code").toString()},
                                              {"value", rule.value("value").toString()}});
            }
            result.insert("matchRules", normalized);
        } else {
            result.insert("matchRules", rules);
        }
    }
    QVariantList lines;
    for (const auto &entry : label.value("lines").toList()) {
        const auto source = entry.toMap();
        QVariantMap line{{"points", source.value("points").toDouble()}};
        for (const auto *key : {"code", "value", "font", "prefix", "trimMode", "trimDelimiter"})
            line.insert(key, source.value(key).toString());
        for (const auto *key : {"bold", "split", "uppercase", "suffix"})
            line.insert(key, source.value(key).toBool());
        if (!lines.isEmpty() && source.value("sameLine").toBool())
            line.insert("sameLine", true);
        line.insert("trimCount", qMax(1, source.value("trimCount", 3).toInt()));
        line.insert("trimOccurrence", source.value("trimOccurrence", 1).toInt());
        lines.append(line);
    }
    result.insert("lines", lines);
    return result;
}

QVariantMap comparableTemplate(QVariantMap label) {
    const auto rules = templateRules(label);
    const auto mode = label.value("matchMode", "or");
    label.remove("name");
    label.remove("matchCode");
    label.remove("matchValue");
    label.remove("matchMode");
    label.insert("matchRules", rules);
    if (rules.size() > 1)
        label.insert("matchMode", mode);
    return label;
}

qsizetype findName(const QVariantList &entries, const QString &name) {
    for (qsizetype index = 0; index < entries.size(); ++index) {
        if (entries.at(index).toMap().value("name").toString().compare(name, Qt::CaseInsensitive) == 0)
            return index;
    }
    return -1;
}

}

bool SpineLabels::exportBranchConfig(const QUrl &url, const QStringList &branchIds) {
    if (QFileInfo(url.toLocalFile()) == QFileInfo(m_storagePath)) {
        report(tr("Choose a file separate from the local application settings."));
        return false;
    }
    QVariantList exported;
    int version = 1;
    for (const auto &entry : m_branches) {
        const auto branch = entry.toMap();
        if (!branchIds.contains(branch.value("id").toString()))
            continue;
        QVariantList templates;
        for (const auto &entry : branch.value("templates").toList()) {
            const auto label = entry.toMap();
            if (templateRules(label).size() > 1)
                version = 2;
            templates.append(shareableTemplate(label));
        }
        exported.append(QVariantMap{{"name", branch.value("name")}, {"templates", templates}});
    }
    if (exported.isEmpty()) {
        report(tr("Select at least one branch to export."));
        return false;
    }
    // The format keeps Chiroprinter's name, so the two can share files.
    const auto data = QJsonDocument::fromVariant(QVariantMap{{"format", "chiroprinter-branches"}, {"version", version},
        {"branches", exported}, {"skippedTitleWords", m_skippedTitleWords}}).toJson();
    QSaveFile file(url.toLocalFile());
    file.setDirectWriteFallback(false);
    if (!url.isLocalFile() || !file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        report(tr("Could not export branches and templates."));
        return false;
    }
    report(tr("Branches and templates exported."));
    return true;
}

QVariantMap SpineLabels::reviewBranchImport(const QUrl &url) {
    cancelBranchImport();
    QFile file(url.toLocalFile());
    if (busy() || !url.isLocalFile() || !file.open(QIODevice::ReadOnly) || file.size() > 8 * 1024 * 1024) {
        report(tr("Could not read the branch configuration file. It must be a local file under 8 MB."));
        return {};
    }
    const auto document = QJsonDocument::fromJson(file.readAll()).toVariant().toMap();
    const auto version = document.value("version").toInt();
    if (document.value("format").toString() != "chiroprinter-branches" || (version != 1 && version != 2)
        || document.value("branches").metaType().id() != QMetaType::QVariantList) {
        report(tr("This is not a spine label configuration file (from Spine Labels or Chiroprinter)."));
        return {};
    }
    auto titleWords = readTitleWords(document.value("skippedTitleWords"));
    if (document.contains("skippedTitleWords") && !titleWords) {
        report(tr("The file contains an invalid skipped title words list."));
        return {};
    }
    if (titleWords && *titleWords == m_skippedTitleWords)
        titleWords.reset();
    QList<ImportTemplate> pending;
    QStringList emptyBranches;
    QVariantList rows;
    QMap<QString, QMap<QString, QVariantMap>> earlier;
    QMap<QString, QSet<QString>> defaultOverwrites;
    QSet<QString> branchNames;
    for (const auto &entry : document.value("branches").toList()) {
        const auto incoming = entry.toMap();
        const auto name = incoming.value("name").toString().trimmed();
        if (name.isEmpty() || incoming.value("templates").metaType().id() != QMetaType::QVariantList) {
            report(tr("The file contains an invalid branch."));
            return {};
        }
        const auto key = name.toCaseFolded();
        branchNames.insert(key);
        const auto incomingTemplates = incoming.value("templates").toList();
        const auto branchIndex = findName(m_branches, name);
        if (incomingTemplates.isEmpty() && branchIndex < 0)
            emptyBranches.append(name);
        const auto stored = branchIndex < 0 ? QVariantList() : m_branches.at(branchIndex).toMap().value("templates").toList();
        for (const auto &entry : incomingTemplates) {
            auto label = shareableTemplate(entry.toMap());
            const auto title = label.value("name").toString().trimmed();
            label.insert("name", title);
            const auto error = validateTemplate(label);
            if (!error.isEmpty()) {
                report(tr("Invalid template in branch %1: %2").arg(name, error));
                return {};
            }
            int existingCount = 0;
            QVariantMap comparison;
            bool unchanged = false;
            for (const auto &templateEntry : stored) {
                const auto existing = templateEntry.toMap();
                if (existing.value("name").toString().compare(title, Qt::CaseInsensitive) == 0) {
                    const auto existingLabel = shareableTemplate(existing);
                    if (comparableTemplate(existingLabel) == comparableTemplate(label)) {
                        unchanged = true;
                        break;
                    }
                    if (++existingCount == 1)
                        comparison = existingLabel;
                }
            }
            if (unchanged)
                continue;
            const auto titleKey = title.toCaseFolded();
            if (existingCount == 0)
                comparison = earlier[key].value(titleKey);
            const bool duplicate = !comparison.isEmpty();
            const bool canOverwrite = duplicate && existingCount <= 1;
            const bool defaultOverwrite = canOverwrite && !defaultOverwrites[key].contains(titleKey);
            if (defaultOverwrite)
                defaultOverwrites[key].insert(titleKey);
            earlier[key].insert(titleKey, label);
            pending.append({name, label, duplicate, canOverwrite});
            rows.append(QVariantMap{{"branchName", name}, {"templateName", title}, {"incoming", label},
                {"comparison", comparison}, {"existing", existingCount > 0}, {"duplicate", duplicate},
                {"canOverwrite", canOverwrite}, {"defaultAction", !duplicate ? "import" : defaultOverwrite ? "overwrite" : "skip"}});
        }
    }
    if (pending.isEmpty() && emptyBranches.isEmpty() && !titleWords) {
        report(tr("No changes to import."));
        return {};
    }
    m_importSnapshot = m_branches;
    m_importTemplates = pending;
    m_importEmptyBranches = emptyBranches;
    m_importTitleWordsSnapshot = m_skippedTitleWords;
    m_importSkippedTitleWords = titleWords;
    QVariantMap review{{"rows", rows}, {"branchCount", branchNames.size()}, {"addsBranches", !emptyBranches.isEmpty()}};
    if (titleWords)
        review.insert("skippedTitleWords", *titleWords);
    return review;
}

bool SpineLabels::applyBranchImport(const QVariantList &choices, bool importTitleWords) {
    if (!m_importSnapshot || choices.size() != m_importTemplates.size()) {
        report(tr("Open the configuration file again to review the import."));
        return false;
    }
    const auto titleWords = importTitleWords ? m_importSkippedTitleWords : std::nullopt;
    if (titleWords && m_importTitleWordsSnapshot != m_skippedTitleWords) {
        report(tr("Skipped title words changed. Reopen the configuration file before importing."));
        return false;
    }
    if (busy() || m_branches != *m_importSnapshot) {
        report(tr("Branches or templates changed. Reopen the configuration file before importing."));
        return false;
    }
    auto branches = m_branches;
    const auto ensureBranch = [&](const QString &name) {
        const auto existing = findName(branches, name);
        if (existing >= 0)
            return existing;
        branches.append(QVariantMap{{"name", name}, {"id", id()}, {"templates", QVariantList{}}});
        return branches.size() - 1;
    };
    for (const auto &name : m_importEmptyBranches)
        ensureBranch(name);

    QMap<QString, QSet<QString>> overwritten;
    // Apply original names first so a rename cannot silently take the name of a later row.
    for (const bool renamePass : {false, true}) {
        for (qsizetype index = 0; index < choices.size(); ++index) {
            const auto choice = choices.at(index).toMap();
            const auto action = choice.value("action").toString();
            if (action == "skip" || (action == "rename") != renamePass)
                continue;
            const auto &pending = m_importTemplates.at(index);
            auto label = pending.label;
            const auto original = label.value("name").toString();
            const auto name = renamePass ? choice.value("name").toString().trimmed() : original;
            if ((!pending.duplicate && action != "import") || (pending.duplicate && !renamePass
                    && (action != "overwrite" || !pending.canOverwrite))) {
                report(tr("Choose a valid import action for %1 in %2.").arg(original, pending.branch));
                return false;
            }
            if (action == "overwrite") {
                auto &names = overwritten[pending.branch.toCaseFolded()];
                if (names.contains(original.toCaseFolded())) {
                    report(tr("Choose only one template to overwrite %1 in %2.").arg(original, pending.branch));
                    return false;
                }
                names.insert(original.toCaseFolded());
            }
            const auto branchIndex = ensureBranch(pending.branch);
            auto branch = branches.at(branchIndex).toMap();
            auto templates = branch.value("templates").toList();
            const auto existing = findName(templates, name);
            if (renamePass && (name.isEmpty() || name.compare(original, Qt::CaseInsensitive) == 0 || existing >= 0)) {
                report(tr("Enter an unused name for %1 in %2.").arg(original, pending.branch));
                return false;
            }
            if (existing >= 0) {
                const auto previous = templates.at(existing).toMap();
                label.insert("id", previous.value("id"));
                label.insert("name", previous.value("name"));
                templates[existing] = label;
            } else {
                label.insert("id", id());
                label.insert("name", name);
                templates.append(label);
            }
            branch.insert("templates", templates);
            branches[branchIndex] = branch;
        }
    }
    const bool branchesChanged = branches != m_branches;
    if (!branchesChanged && !titleWords) {
        cancelBranchImport();
        report(tr("No changes to import."));
        return true;
    }
    if (!commit(branches, m_sipSettings, m_printSettings, m_source, titleWords))
        return false;
    cancelBranchImport();
    report(branchesChanged ? tr("Branches and templates imported.") : tr("Skipped title words imported."));
    return true;
}

void SpineLabels::cancelBranchImport() {
    m_importSnapshot.reset();
    m_importTemplates.clear();
    m_importEmptyBranches.clear();
    m_importSkippedTitleWords.reset();
    m_importTitleWordsSnapshot.clear();
}

bool SpineLabels::saveBranch(const QVariantMap &branch) {
    const auto name = branch.value("name").toString().trimmed();
    if (name.isEmpty()) {
        report(tr("Enter a branch name."));
        return false;
    }
    auto branches = m_branches;
    const auto index = findId(branches, branch.value("id").toString());
    if (index < 0) {
        branches.append(QVariantMap{{"id", id()}, {"name", name}, {"templates", QVariantList{}}});
    } else {
        auto entry = branches[index].toMap();
        entry.insert("name", name);
        branches[index] = entry;
    }
    if (!commit(branches, m_sipSettings, m_printSettings, m_source))
        return false;
    report(tr("Branch saved."));
    return true;
}

bool SpineLabels::removeBranch(const QString &branchId) {
    auto branches = m_branches;
    const auto index = findId(branches, branchId);
    if (index < 0 || busy())
        return false;
    branches.removeAt(index);
    if (!commit(branches, m_sipSettings, m_printSettings, m_source))
        return false;
    report(tr("Branch deleted."));
    return true;
}

QVariantMap SpineLabels::newTemplate() const {
    return {{"id", ""}, {"name", ""}, {"width", m_printSettings.value("widthInches").toDouble() * 25.4},
            {"height", m_printSettings.value("heightInches").toDouble() * 25.4}, {"centered", false},
            {"matchCode", ""}, {"matchValue", ""},
            {"lines", QVariantList{QVariantMap{{"code", "CS"}, {"value", ""}, {"font", QFontDatabase::systemFont(QFontDatabase::GeneralFont).family()},
                                               {"points", 10}, {"bold", false}, {"split", true}}}}};
}

QString SpineLabels::validateTemplate(const QVariantMap &label) const {
    const auto lines = label.value("lines").toList();
    if (label.value("name").toString().trimmed().isEmpty() || !dimensions(label).isValid() || lines.isEmpty()) {
        return tr("Enter a template name, dimensions from 8 to 150 mm, and at least one line.");
    }
    if (label.contains("matchRules") && label.value("matchRules").metaType().id() != QMetaType::QVariantList)
        return tr("Matching rules must be a list.");
    const auto mode = label.value("matchMode", "or").toString();
    if (mode != "or" && mode != "and")
        return tr("Choose whether any or all matching rules must match.");
    for (const auto &entry : templateRules(label)) {
        const auto rule = entry.toMap();
        if (!validField(rule.value("code").toString()) || rule.value("value").toString().trimmed().isEmpty())
            return tr("Enter a field and value for each matching rule.");
    }
    for (const auto &line : lines) {
        const auto code = line.toMap().value("code").toString();
        const auto size = line.toMap().value("points").toDouble();
        if ((!code.isEmpty() && !validField(code)) || size < 4 || size > 96) {
            return tr("Each line needs a size from 4 to 96 points and a valid Koha field key.");
        }
        const auto settings = line.toMap();
        const auto trimMode = settings.value("trimMode").toString();
        if (trimMode == "firstChars" || trimMode == "lastChars") {
            const auto count = settings.value("trimCount").toInt();
            if (count < 1 || count > 1024)
                return tr("Enter a trim length from 1 to 1024 characters.");
        } else if (!trimMode.isEmpty()) {
            static const QStringList modes{"beforeFirst", "afterFirst", "beforeNth", "afterNth", "beforeLast", "afterLast"};
            const auto delimiter = settings.value("trimDelimiter").toString();
            if (!modes.contains(trimMode) || delimiter.isEmpty() || delimiter.size() > 80)
                return tr("Choose a trim rule and enter a delimiter between 1 and 80 characters.");
            const auto occurrence = settings.value("trimOccurrence", 1).toInt();
            if (trimMode.endsWith("Nth") && (occurrence < 1 || occurrence > 1024))
                return tr("Enter a delimiter occurrence between 1 and 1024.");
        }
    }
    return {};
}

bool SpineLabels::saveTemplate(const QString &branchId, const QVariantMap &label) {
    auto branches = m_branches;
    const auto branchIndex = findId(branches, branchId);
    if (branchIndex < 0)
        return false;
    const auto error = validateTemplate(label);
    if (!error.isEmpty()) {
        report(error);
        return false;
    }
    auto branch = branches[branchIndex].toMap();
    auto templates = branch.value("templates").toList();
    auto entry = label;
    const auto index = findId(templates, label.value("id").toString());
    if (index < 0) {
        entry.insert("id", id());
        templates.append(entry);
    } else {
        templates[index] = entry;
    }
    branch.insert("templates", templates);
    branches[branchIndex] = branch;
    if (!commit(branches, m_sipSettings, m_printSettings, m_source))
        return false;
    report(tr("Template saved."));
    return true;
}

bool SpineLabels::cloneTemplate(const QString &branchId, const QVariantMap &label) {
    auto copy = label;
    copy.remove("id");
    copy.insert("name", tr("%1 (copy)").arg(label.value("name").toString()));
    return saveTemplate(branchId, copy);
}

bool SpineLabels::removeTemplate(const QString &branchId, const QString &id) {
    auto branches = m_branches;
    const auto branchIndex = findId(branches, branchId);
    if (branchIndex < 0)
        return false;
    auto branch = branches[branchIndex].toMap();
    auto templates = branch.value("templates").toList();
    const auto index = findId(templates, id);
    if (index < 0)
        return false;
    templates.removeAt(index);
    branch.insert("templates", templates);
    branches[branchIndex] = branch;
    if (!commit(branches, m_sipSettings, m_printSettings, m_source))
        return false;
    report(tr("Template deleted."));
    return true;
}

void SpineLabels::clearItem() {
    m_item.clear();
    emit lookupChanged();
}

void SpineLabels::lookup(const QString &input) {
    if (busy())
        return;
    clearItem();
    const auto barcode = input.trimmed();
    if (barcode.isEmpty() || !safeValue(barcode)) {
        report(tr("Enter a valid item barcode."));
        emit lookupFinished({}, m_status);
        return;
    }
    if (m_source != u"sip") {
        if (!kohaConfigured()) {
            report(tr("Set up Koha first: Settings, Koha, then the staff interface address, client ID and secret."));
            emit lookupFinished({}, m_status);
            return;
        }
        report(tr("Looking up %1…").arg(barcode));
        m_api->lookup(m_koha, m_kohaSecret, barcode);
        emit lookupChanged();
        return;
    }
    if (m_sipSettings.value("host").toString().isEmpty()) {
        report(tr("Set up the SIP2 connection first."));
        emit lookupFinished({}, m_status);
        return;
    }
    if (!m_passwordSet) {
        const auto saved = m_credentials.read(QStringLiteral("SIP"), accountKey(m_sipSettings));
        if (!saved) {
            report(tr("Could not read the saved SIP password. Unlock your credential store or save it again in the SIP2 settings."));
            emit lookupFinished({}, m_status);
            return;
        }
        m_password = *saved;
        m_passwordSet = true;
    }
    report(tr("Looking up %1…").arg(barcode));
    auto settings = m_sipSettings;
    settings.insert("password", m_password);
    m_lookup = new SipLookup(settings, barcode, this);
    connect(m_lookup, &SipLookup::finished, this, [this](const QVariantMap &item, const QString &message) {
        m_lookup = nullptr;
        completeLookup(item, message);
    });
    emit lookupChanged();
    m_lookup->start();
}

void SpineLabels::completeLookup(const QVariantMap &item, const QString &message) {
    auto result = item;
    if (!result.isEmpty())
        result.insert("TITLE.first", firstWordForItem(item));
    m_item = result;
    report(message);
    emit lookupChanged();
    emit lookupFinished(result, result.isEmpty() ? message : QString());
}

QVariantList SpineLabels::matchingTemplates(const QVariantList &templates, const QVariantMap &item) const {
    QVariantList matches;
    for (const auto &entry : templates) {
        const auto label = entry.toMap();
        const auto rules = templateRules(label);
        const auto matchesRule = [&](const QVariant &entry) {
            const auto rule = entry.toMap();
            const auto code = rule.value("code").toString();
            const auto value = rule.value("value").toString();
            const auto source = code == "TITLE.first" ? firstWordForItem(item) : item.value(code).toString();
            return !code.isEmpty() && !value.isEmpty() && source.compare(value, Qt::CaseInsensitive) == 0;
        };
        const bool matchAll = label.value("matchMode").toString() == "and";
        if (rules.isEmpty() || (matchAll ? std::all_of(rules.cbegin(), rules.cend(), matchesRule)
                                         : std::any_of(rules.cbegin(), rules.cend(), matchesRule)))
            matches.append(entry);
    }
    return matches;
}

QVariantList SpineLabels::resolve(const QVariantMap &label, const QVariantMap &item) const {
    QVariantList lines;
    static const QRegularExpression whitespace("\\s+");
    for (const auto &entry : label.value("lines").toList()) {
        auto line = entry.toMap();
        const auto code = line.value("code").toString();
        const auto source = code == "TITLE.first" ? firstWordForItem(item) : item.value(code).toString();
        QString value = code.isEmpty() ? line.value("value").toString() : trimField(source, line);
        if (!code.isEmpty() && line.value("split").toBool())
            value = value.trimmed().replace(whitespace, "\n");
        if (!value.isEmpty()) {
            if (line.value("uppercase").toBool())
                value = value.toUpper();
            const auto affix = line.value("prefix").toString();
            if (line.value("suffix").toBool())
                value.append(affix);
            else
                value.prepend(affix);
        }
        line.insert("text", value);
        line.insert("missing", !code.isEmpty() && source.isEmpty());
        lines.append(line);
    }
    return lines;
}

QVariantMap SpineLabels::preview(const QVariantMap &label, const QVariantList &lines, bool colorFields) const {
    return preview(label, lines, colorFields, m_printSettings.value("usePrinterMargins").toBool());
}

QVariantMap SpineLabels::preview(const QVariantMap &label, const QVariantList &lines, bool colorFields, bool usePrinterMargins) const {
    const auto drawn = render(label, lines, colorFields ? m_previewTheme : QVariantMap{}, usePrinterMargins);
    QByteArray png;
    if (!drawn.image.isNull()) {
        QBuffer buffer(&png);
        buffer.open(QIODevice::WriteOnly);
        drawn.image.save(&buffer, "PNG");
    }
    QStringList missing;
    const auto installed = QFontDatabase::families();
    for (const auto &entry : lines) {
        const auto family = entry.toMap().value("font").toString();
        if (!family.isEmpty() && !installed.contains(family, Qt::CaseInsensitive) && !missing.contains(family))
            missing.append(family);
    }
    return {{"fits", drawn.fits}, {"missingFonts", missing},
            {"image", png.isEmpty() ? QString() : "data:image/png;base64," + QString::fromLatin1(png.toBase64())}};
}

bool SpineLabels::printBatch(const QVariantList &jobs) {
    if (jobs.isEmpty())
        return false;
    const bool usePrinterMargins = m_printSettings.value("usePrinterMargins").toBool();
    QList<QList<QRectF>> pages;
    QSizeF stock(0, 0);
    for (qsizetype i = 0; i < jobs.size(); ++i) {
        const auto job = jobs.at(i).toMap();
        const auto label = job.value("label").toMap();
        const auto lines = job.value("lines").toList();
        const auto drawn = render(label, lines, {}, usePrinterMargins);
        if (!drawn.fits) {
            report(tr("Label %1 does not fit. Check its text and dimensions.").arg(i + 1));
            return false;
        }
        const auto size = dimensions(label);
        auto marks = blackMarks(drawn.image, size);
        if (marks.isEmpty()) {
            report(tr("Enter text for label %1 before printing.").arg(i + 1));
            return false;
        }
        stock = stock.expandedTo(size);
        pages.append(std::move(marks));
    }
    const auto preferred = m_printSettings.value("printer").toString();
    const auto driver = preferred.isEmpty() ? QPrinterInfo::defaultPrinter() : QPrinterInfo::printerInfo(preferred);
    if (!preferred.isEmpty() && driver.isNull()) {
        report(tr("The saved printer is unavailable. Choose another printer in Print settings."));
        return false;
    }
#ifdef Q_OS_WIN
    const bool showDialog = m_printSettings.value("showWindowsPrintDialog").toBool();
    if (!showDialog && driver.isNull()) {
        report(tr("Choose a printer in Print settings."));
        return false;
    }
    const auto printerName = showDialog ? preferred : driver.printerName();
    const auto result = WindowsPrint::printLabels(printerName, tr("Spine labels"), stock,
                                                  usePrinterMargins ? 0 : labelTopInsetMm, pages, showDialog);
    switch (result.status) {
    case WindowsPrint::Status::Cancelled:
        return false;
    case WindowsPrint::Status::StartError:
        report(tr("Could not start the print job."));
        return false;
    case WindowsPrint::Status::PageError:
        report(tr("The print job stopped while preparing label %1. Check the printer queue before retrying.").arg(result.page));
        return false;
    case WindowsPrint::Status::PrintError:
        report(tr("The print job failed. Check the printer queue before retrying."));
        return false;
    case WindowsPrint::Status::Printed:
        break;
    }
#else
    QPrinter printer(driver, QPrinter::HighResolution);
    printer.setDocName(tr("Spine labels"));
    printer.setPageSize(QPageSize(stock, QPageSize::Millimeter, tr("Spine labels"), QPageSize::ExactMatch));
    if (!usePrinterMargins) {
        auto layout = printer.pageLayout();
        layout.setMargins(layout.minimumMargins());
        printer.setPageLayout(layout);
    }
    QPrintDialog dialog(&printer);
    dialog.setOption(QAbstractPrintDialog::PrintPageRange, false);
    dialog.setOption(QAbstractPrintDialog::PrintCurrentPage, false);
    dialog.setOption(QAbstractPrintDialog::PrintSelection, false);
    if (dialog.exec() != QDialog::Accepted)
        return false;
    QPointF origin;
    if (!usePrinterMargins) {
        // Subtract hardware margins from the app insets to avoid applying both.
        const auto printable = printer.pageLayout().paintRect(QPageLayout::Millimeter);
        origin = QPointF(-qBound(0., printable.left(), labelSideInsetMm),
                         -qBound(0., printable.top(), labelTopInsetMm));
    }
    QPainter painter;
    if (!painter.begin(&printer)) {
        report(tr("Could not start the print job."));
        return false;
    }
    const double x = printer.logicalDpiX() / 25.4;
    const double y = printer.logicalDpiY() / 25.4;
    const QTransform toDevice(x, 0, 0, y, origin.x() * x, origin.y() * y);
    for (qsizetype i = 0; i < pages.size(); ++i) {
        if (i > 0 && !printer.newPage()) {
            painter.end();
            report(tr("The print job stopped while preparing label %1. Check the printer queue before retrying.").arg(i + 1));
            return false;
        }
        const auto &marks = pages.at(i);
        painter.setWorldTransform(toDevice);
        painter.setPen(Qt::NoPen);
        painter.setBrush(Qt::black);
        painter.drawRects(marks.constData(), static_cast<int>(marks.size()));
    }
    if (!painter.end() || printer.printerState() == QPrinter::Error) {
        report(tr("The print job failed. Check the printer queue before retrying."));
        return false;
    }
#endif
    report(tr("Sent %1 label(s) to the printer.").arg(pages.size()));
    return true;
}
