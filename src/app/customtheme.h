#pragma once

#include <QString>
#include <QVariantMap>

// A custom theme in theme.xml: its name, light or dark, and its colours. The
// file goes in the data folder, and can be copied to other computers.
namespace customtheme {

// The palette in a theme.xml: name, light, and a colour for each role in
// paletteRoles(). Empty, with the reason in error, if it can't be used.
QVariantMap read(const QString &path, QString *error = nullptr);
bool write(const QString &path, const QVariantMap &palette, QString *error = nullptr);

} // namespace customtheme
