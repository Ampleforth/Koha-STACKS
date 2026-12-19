#pragma once

#include <QStringList>
#include <QVariantList>

const QVariantList &appThemes();

// The colours a theme is made from, in order: background, surface, header,
// grid, text, secondary, accent, then the status colours.
const QStringList &paletteRoles();

// A theme from a palette of those colours and "light", as appThemes() makes
// them: text and accents adjusted until they read well on its backgrounds.
QVariantMap makeTheme(const QString &id, const QString &name, const QVariantMap &palette);
