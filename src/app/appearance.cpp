#include "appearance.h"
#include <QColor>
#include <cmath>

namespace {

double luminance(const QColor &color) {
    const auto linear = [](double c) { return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); };
    return 0.2126 * linear(color.redF()) + 0.7152 * linear(color.greenF()) + 0.0722 * linear(color.blueF());
}

double contrast(const QColor &a, const QColor &b) {
    const auto x = luminance(a), y = luminance(b);
    return (qMax(x, y) + 0.05) / (qMin(x, y) + 0.05);
}

QColor readable(QColor color, const QList<QColor> &surfaces, bool light, double minimum) {
    const auto original = color;
    const double target = light ? 0.0 : 1.0;
    for (int i = 0; i <= 100; ++i) {
        bool passes = true;
        for (const auto &surface : surfaces)
            passes = passes && contrast(color, surface) >= minimum;
        if (passes)
            return color;
        const double mix = (i + 1) / 100.0;
        if (i < 100)
            color = QColor::fromRgbF(original.redF() * (1 - mix) + target * mix,
                                    original.greenF() * (1 - mix) + target * mix,
                                    original.blueF() * (1 - mix) + target * mix);
    }
    return color;
}

QVariantMap theme(const QString &id, const QString &name, bool light,
                  const QString &background, const QString &surface, const QString &header,
                  const QString &grid, const QString &text, const QString &secondary,
                  const QString &accent, const QString &edit, const QString &copy, const QString &remove,
                  const QString &pink, const QString &green, const QString &orange) {
    const QList<QColor> surfaces{QColor(background), QColor(surface), QColor(header), QColor(grid)};
    const auto textColor = [&](const QString &value) { return readable(QColor(value), surfaces, light, 4.5); };
    const QColor selected = textColor(accent);
    const auto selectionText = contrast(Qt::black, selected) >= contrast(Qt::white, selected) ? Qt::black : Qt::white;
    QStringList fields;
    for (const auto &ink : {copy, pink, green, accent, orange, edit, remove, text})
        fields.append(readable(QColor(ink), {QColor(background), QColor(surface)}, light, 4.55).name());
    // The start screen's rail, like the coloured strip down the side of an
    // Office program's File page: the accent, darkened until white text on
    // it reads well.
    const QColor rail = readable(QColor(accent), {QColor(Qt::white)}, true, 4.6);
    // What the theme was made from, so a custom theme can start from it.
    const QVariantMap palette{{"light", light}, {"background", background}, {"surface", surface}, {"header", header},
                              {"grid", grid}, {"text", text}, {"secondary", secondary}, {"accent", accent},
                              {"edit", edit}, {"copy", copy}, {"remove", remove}, {"pink", pink}, {"green", green},
                              {"orange", orange}};
    return {{"fields", fields}, {"id", id}, {"name", name}, {"light", light}, {"palette", palette},
            {"background", background}, {"surface", surface},
            {"header", header}, {"grid", grid}, {"text", textColor(text)}, {"secondary", textColor(secondary)},
            {"accent", selected}, {"highlightText", QColor(selectionText)}, {"rail", rail.name()},
            {"ruleOperator", readable(QColor(accent), {QColor(background), QColor(surface)}, light, 7.1)},
            {"outline", readable(QColor(grid), surfaces, light, 3.0)},
            {"edit", textColor(edit)}, {"copy", textColor(copy)}, {"remove", textColor(remove)}};
}

}

const QVariantList &appThemes() {
    static const QVariantList themes{
        // Windows 11's own colours (Fluent), as in Word and Excel.
        theme("windows-light", "Windows Light", true, "#f3f3f3", "#ffffff", "#f9f9f9", "#e0e0e0",
              "#1a1a1a", "#5d5d5d", "#005fb8", "#9d5d00", "#00727f", "#c42b1c",
              "#b4009e", "#0f7b0f", "#ca5010"),
        theme("windows-dark", "Windows Dark", false, "#202020", "#2b2b2b", "#323232", "#404040",
              "#ffffff", "#cfcfcf", "#60cdff", "#fce100", "#4cc2ff", "#ff99a4",
              "#f589e0", "#6ccb5f", "#f7894a"),
        theme("dracula", "Dracula", false, "#282a36", "#21222c", "#303241", "#44475a",
              "#f8f8f2", "#c7c8d4", "#bd93f9", "#f1fa8c", "#8be9fd", "#ff5555",
              "#ff79c6", "#50fa7b", "#ffb86c"),
        theme("catppuccin-latte", "Catppuccin Latte", true, "#eff1f5", "#e6e9ef", "#dce0e8", "#acb0be",
              "#4c4f69", "#5c5f77", "#8839ef", "#a46100", "#116b80", "#d20f39",
              "#ea76cb", "#40a02b", "#fe640b"),
        theme("catppuccin-frappe", "Catppuccin Frappé", false, "#303446", "#292c3c", "#414559", "#626880",
              "#c6d0f5", "#b5bfe2", "#ca9ee6", "#e5c890", "#85c1dc", "#e78284",
              "#f4b8e4", "#a6d189", "#ef9f76"),
        theme("catppuccin-macchiato", "Catppuccin Macchiato", false, "#24273a", "#1e2030", "#363a4f", "#5b6078",
              "#cad3f5", "#b8c0e0", "#c6a0f6", "#eed49f", "#7dc4e4", "#ed8796",
              "#f5bde6", "#a6da95", "#f5a97f"),
        theme("catppuccin-mocha", "Catppuccin Mocha", false, "#1e1e2e", "#181825", "#313244", "#585b70",
              "#cdd6f4", "#bac2de", "#cba6f7", "#f9e2af", "#74c7ec", "#f38ba8",
              "#f5c2e7", "#a6e3a1", "#fab387"),
        theme("nord", "Nord", false, "#2e3440", "#272c36", "#3b4252", "#4c566a",
              "#eceff4", "#d8dee9", "#88c0d0", "#ebcb8b", "#8fbcbb", "#e88993",
              "#b48ead", "#a3be8c", "#d08770"),
        theme("solarized-light", "Solarized Light", true, "#fdf6e3", "#eee8d5", "#e4ddc8", "#aeb5a5",
              "#073642", "#586e75", "#5b55a7", "#946600", "#176e66", "#b82b24",
              "#d33682", "#859900", "#cb4b16"),
        theme("porcelain", "Porcelain", true, "#ffffff", "#f2f6fc", "#e1ecfa", "#b5c7df",
              "#172b46", "#475a75", "#185ac6", "#876200", "#006d80", "#c02636",
              "#ac297b", "#237040", "#b34b11"),
        theme("sage", "Sage", true, "#f1f7ee", "#e4efdf", "#d3e6d0", "#a9c6ac",
              "#193a30", "#42644e", "#00634d", "#795d08", "#255b95", "#ad3336",
              "#9b3873", "#48721c", "#a4450a"),
        theme("rosewater", "Rosewater", true, "#fff5f5", "#fbe9ea", "#f5dce2", "#d5b1bd",
              "#422739", "#734f61", "#9c2856", "#805d09", "#216482", "#b52a20",
              "#803ca2", "#246a4f", "#a7460f")
    };
    return themes;
}

const QStringList &paletteRoles() {
    static const QStringList roles{"background", "surface", "header", "grid", "text", "secondary", "accent",
                                   "edit", "copy", "remove", "pink", "green", "orange"};
    return roles;
}

QVariantMap makeTheme(const QString &id, const QString &name, const QVariantMap &palette) {
    const bool light = palette.value("light", true).toBool();
    // Anything missing comes from Windows' own theme of the same brightness.
    const QVariantMap base = appThemes().at(light ? 0 : 1).toMap().value("palette").toMap();
    const auto color = [&](const char *role) {
        const QColor value(palette.value(role).toString());
        return value.isValid() ? value.name() : base.value(role).toString();
    };
    return theme(id, name, light, color("background"), color("surface"), color("header"), color("grid"),
                 color("text"), color("secondary"), color("accent"), color("edit"), color("copy"),
                 color("remove"), color("pink"), color("green"), color("orange"));
}
