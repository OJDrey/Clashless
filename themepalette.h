#ifndef THEMEPALETTE_H
#define THEMEPALETTE_H

#include <QColor>
#include "language.h"
#include <QList>
#include <QPalette>
#include <QString>

// Номери зберігаються в налаштуваннях: наявні не змінювати, нові додавати в кінець.
enum class Theme {
    System = 0, Light = 1, Dark = 2,
    Paper = 3, Notebook = 4, Sage = 5,
    Graphite = 6, Night = 7, Coffee = 8,
    Chalkboard = 9, Blueprint = 10, Sepia = 11, HighContrast = 12
};

enum class ThemeCategory { Light, Dark, Other };

struct ThemeColors {
    QRgb window, base, button, text, muted, accent, onAccent;
};

struct ThemeInfo {
    Theme id;
    ThemeCategory category;
    QString name;
    ThemeColors colors;  // для системної теми не використовуються
};

namespace ThemePalette {

inline QList<ThemeInfo> all() {
    using C = ThemeCategory;
    return {
        //                                              вікно     таблиці   кнопки    текст     підказки  акцент    на акценті
        {Theme::Light,        C::Light, Lang::tr("Світла"),      {0xF0F0F0, 0xFFFFFF, 0xF0F0F0, 0x000000, 0x808080, 0x1976D2, 0xFFFFFF}},
        {Theme::Paper,        C::Light, Lang::tr("Папір"),       {0xF3EEE4, 0xFDFBF7, 0xEAE3D6, 0x1F1B16, 0x6F665A, 0xA8431F, 0xFFFFFF}},
        {Theme::Notebook,     C::Light, Lang::tr("Зошит"),       {0xEEF2F8, 0xFFFFFF, 0xE1E8F2, 0x14213D, 0x5B6880, 0x1F3F8F, 0xFFFFFF}},
        {Theme::Sage,         C::Light, Lang::tr("Шавлія"),      {0xEDF1EA, 0xFBFCF9, 0xDFE6DA, 0x1B231A, 0x5E6B5B, 0x3F6B3A, 0xFFFFFF}},

        {Theme::Dark,         C::Dark,  Lang::tr("Темна"),       {0x2D2D30, 0x1E1E1E, 0x37373A, 0xEBEBEB, 0x808080, 0x1976D2, 0xFFFFFF}},
        {Theme::Graphite,     C::Dark,  Lang::tr("Графіт"),      {0x19191B, 0x141415, 0x2A2A2D, 0xEDEDED, 0x8E8E94, 0xD6D6DA, 0x171717}},
        {Theme::Night,        C::Dark,  Lang::tr("Ніч"),         {0x11141C, 0x0B0D14, 0x1E2331, 0xEEF0F5, 0x8A92A6, 0x4FB3C8, 0x07141A}},
        {Theme::Coffee,       C::Dark,  Lang::tr("Кава"),        {0x211C18, 0x181411, 0x332B25, 0xEFE9DE, 0x9C9285, 0xE0A458, 0x1F1509}},

        {Theme::Chalkboard,   C::Other, Lang::tr("Шкільна дошка"), {0x23463A, 0x1B382E, 0x2F5A4B, 0xF1F4EC, 0xA9BDB0, 0xF2D479, 0x1D2A1F}},
        {Theme::Blueprint,    C::Other, Lang::tr("Креслення"),   {0x1B3F73, 0x153462, 0x27508C, 0xEAF2FF, 0xA3BAD9, 0xBFE0FF, 0x0E2747}},
        {Theme::Sepia,        C::Other, Lang::tr("Сепія"),       {0xE3D2B0, 0xF0E3C8, 0xD6C29B, 0x3A2A17, 0x6F5A3C, 0x7A3E12, 0xFFF6E3}},
        {Theme::HighContrast, C::Other, Lang::tr("Контрастна"),  {0x000000, 0x000000, 0x1A1A1A, 0xFFFFFF, 0xC8C8C8, 0xFFE500, 0x000000}},
        {Theme::System,       C::Other, Lang::tr("Системна"),    {}},
    };
}

inline QString categoryName(ThemeCategory category) {
    switch (category) {
    case ThemeCategory::Light: return Lang::tr("Світлі");
    case ThemeCategory::Dark: return Lang::tr("Темні");
    default: return Lang::tr("Інші");
    }
}

// Невідомий номер (наприклад, з новішої версії) означає системну тему.
inline ThemeInfo info(int id) {
    for (const auto &theme : all())
        if (static_cast<int>(theme.id) == id) return theme;
    return info(static_cast<int>(Theme::System));
}

inline bool isDark(const QPalette &palette) {
    return palette.color(QPalette::Base).lightness() < 128;
}

inline QColor successColor(const QPalette &palette) {
    return isDark(palette) ? QColor(0x9BE0B7) : QColor(0x1B5E33);
}

inline QColor errorColor(const QPalette &palette) {
    return isDark(palette) ? QColor(0xFFB4AB) : QColor(0xA31D16);
}

inline QColor mix(const QColor &from, const QColor &to, double amount) {
    return QColor::fromRgbF(from.redF() + (to.redF() - from.redF()) * amount,
                            from.greenF() + (to.greenF() - from.greenF()) * amount,
                            from.blueF() + (to.blueF() - from.blueF()) * amount);
}

// Тихий відтінок тла таблиці, що пасує до будь-якої теми.
inline QColor surfaceStep(const QPalette &palette, double amount) {
    return mix(palette.color(QPalette::Base), palette.color(QPalette::Text), amount);
}

// Тонка межа. У контрастній темі тло вікна й таблиці однакове, тому межа там помітніша.
inline QColor hairline(const QPalette &palette) {
    const bool contrast = palette.color(QPalette::Window) == palette.color(QPalette::Base);
    return surfaceStep(palette, contrast ? 0.45 : 0.16);
}

inline QColor secondaryText(const QPalette &palette) {
    return surfaceStep(palette, 0.90);
}

inline QColor subjectColor(const QString &hex) {
    const QColor color(hex);
    return color.isValid() ? color : QColor("#4CAF50");
}

// Тло картки заняття: колір предмета, приглушений тлом теми, щоб текст завжди читався.
inline QColor cardColor(const QPalette &palette, const QColor &subject) {
    return mix(palette.color(QPalette::Base), subject, isDark(palette) ? 0.20 : 0.18);
}

inline QPalette make(const ThemeColors &c) {
    const QColor window(c.window), base(c.base), button(c.button), text(c.text), muted(c.muted), accent(c.accent), onAccent(c.onAccent);

    // Решту відтінків (рамки, світлі й темні краї) Qt виводить із кольору кнопки.
    QPalette p(button, window);
    p.setColor(QPalette::Window, window);
    p.setColor(QPalette::WindowText, text);
    p.setColor(QPalette::Base, base);
    p.setColor(QPalette::AlternateBase, window);
    p.setColor(QPalette::ToolTipBase, base);
    p.setColor(QPalette::ToolTipText, text);
    p.setColor(QPalette::Text, text);
    p.setColor(QPalette::Button, button);
    p.setColor(QPalette::ButtonText, text);
    p.setColor(QPalette::BrightText, Qt::red);
    // Сам акцент у темних темах надто темний для тексту посилання.
    p.setColor(QPalette::Link, mix(accent, text, 0.4));
    p.setColor(QPalette::Highlight, accent);
    p.setColor(QPalette::HighlightedText, onAccent);
    p.setColor(QPalette::PlaceholderText, muted);
    p.setColor(QPalette::Disabled, QPalette::Text, muted);
    p.setColor(QPalette::Disabled, QPalette::ButtonText, muted);
    p.setColor(QPalette::Disabled, QPalette::WindowText, muted);
    return p;
}

}

#endif // THEMEPALETTE_H
