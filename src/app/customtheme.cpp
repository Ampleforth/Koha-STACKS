#include "customtheme.h"

#include "appearance.h"

#include <QColor>
#include <QCoreApplication>
#include <QFile>
#include <QSaveFile>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

namespace customtheme {

namespace {
QString tr(const char *text) { return QCoreApplication::translate("customtheme", text); }
}

QVariantMap read(const QString &path, QString *error) {
    const auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return QVariantMap();
    };
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return fail(tr("Couldn't open %1.").arg(path));
    QXmlStreamReader xml(&file);
    if (!xml.readNextStartElement() || xml.name() != u"stacks-theme")
        return fail(tr("This isn't a STACKS theme file."));
    QVariantMap palette{{"light", true}};
    while (xml.readNextStartElement()) {
        if (xml.name() == u"name") {
            palette.insert("name", xml.readElementText().trimmed().left(60));
        } else if (xml.name() == u"mode") {
            palette.insert("light", xml.readElementText().trimmed() != u"dark");
        } else if (xml.name() == u"color") {
            const QString role = xml.attributes().value("role").toString();
            const QString value = xml.readElementText().trimmed();
            if (!paletteRoles().contains(role))
                continue;
            if (!QColor::isValidColorName(value))
                return fail(tr("The %1 colour, %2, isn't a colour.").arg(role, value));
            palette.insert(role, QColor::fromString(value).name());
        } else {
            xml.skipCurrentElement();
        }
    }
    if (xml.hasError())
        return fail(tr("The theme file is damaged: %1").arg(xml.errorString()));
    if (palette.value("name").toString().isEmpty())
        palette.insert("name", tr("Custom"));
    return palette;
}

bool write(const QString &path, const QVariantMap &palette, QString *error) {
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error)
            *error = tr("Couldn't save %1.").arg(path);
        return false;
    }
    QXmlStreamWriter xml(&file);
    xml.setAutoFormatting(true);
    xml.writeStartDocument();
    xml.writeComment(QStringLiteral(" A STACKS theme. To use it on another computer, choose Import theme in "
                                    "Settings, Appearance, or copy it into that computer's STACKS data folder. "));
    xml.writeStartElement("stacks-theme");
    xml.writeAttribute("version", "1");
    xml.writeTextElement("name", palette.value("name").toString());
    xml.writeTextElement("mode", palette.value("light", true).toBool() ? "light" : "dark");
    for (const QString &role : paletteRoles()) {
        const QColor color(palette.value(role).toString());
        if (!color.isValid())
            continue;
        xml.writeStartElement("color");
        xml.writeAttribute("role", role);
        xml.writeCharacters(color.name());
        xml.writeEndElement();
    }
    xml.writeEndElement();
    xml.writeEndDocument();
    if (!file.commit()) {
        if (error)
            *error = tr("Couldn't save %1.").arg(path);
        return false;
    }
    return true;
}

} // namespace customtheme
