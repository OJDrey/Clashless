#include "theme.h"
#include "lineicon.h"
#include <QAbstractItemView>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QComboBox>
#include <QEvent>
#include <QLineEdit>
#include <QPainter>
#include <QProxyStyle>
#include <QPushButton>
#include <QSettings>
#include <QStyledItemDelegate>
#include <QStyleFactory>
#include <QStyleHints>
#include <QWidget>
#ifdef Q_OS_WIN
#include <windows.h>
#include <dwmapi.h>
#endif

namespace {
Theme g_current = Theme::System;

// Fusion з просторішими полями: так відступи однакові в усіх вікнах.
class AppStyle : public QProxyStyle {
public:
    AppStyle() : QProxyStyle(QStyleFactory::create("Fusion")) {}

    using QProxyStyle::polish;
    void polish(QWidget *widget) override {
        QProxyStyle::polish(widget);
        // Значок займає 16 пікселів ліворуч, решта ширини є відступом до напису.
        if (auto *button = qobject_cast<QPushButton *>(widget)) button->setIconSize(QSize(20, 16));
        // Лічильник не передає своїх відступів полю всередині, і текст прилипав би до рамки. Поле з календарем
        // малюється як список, а в клітинці таблиці рамки немає: там відступ уже є.
        auto *edit = qobject_cast<QLineEdit *>(widget);
        auto *box = edit ? qobject_cast<QAbstractSpinBox *>(edit->parentWidget()) : nullptr;
        if (box && !box->property("calendarPopup").toBool() && !qobject_cast<QAbstractItemView *>(box->parentWidget()->parentWidget()))
            edit->setTextMargins(10, 0, 0, 0);
        // Типовий список поля вибору не зважає на висоту рядка зі спільного стилю.
        auto *combo = qobject_cast<QComboBox *>(widget);
        if (combo && !combo->property("styledList").toBool()) {
            combo->setProperty("styledList", true);
            combo->setItemDelegate(new QStyledItemDelegate(combo));
        }
    }

    int pixelMetric(PixelMetric metric, const QStyleOption *option, const QWidget *widget) const override {
        switch (metric) {
        case PM_LayoutLeftMargin:
        case PM_LayoutRightMargin:
        case PM_LayoutTopMargin:
        case PM_LayoutBottomMargin:
            return 16;
        case PM_LayoutHorizontalSpacing:
            return 8;
        case PM_LayoutVerticalSpacing:
            return 12;
        case PM_HeaderDefaultSectionSizeVertical:
            return 32;
        default:
            return QProxyStyle::pixelMetric(metric, option, widget);
        }
    }

    int styleHint(StyleHint hint, const QStyleOption *option, const QWidget *widget, QStyleHintReturn *data) const override {
        if (hint == SH_ComboBox_Popup) return 0;  // список під полем, а не поверх нього
        return QProxyStyle::styleHint(hint, option, widget, data);
    }

    QIcon standardIcon(StandardPixmap icon, const QStyleOption *option, const QWidget *widget) const override {
        const QPalette palette = QApplication::palette();
        switch (icon) {
        case SP_MessageBoxInformation:
            return LineIcon::colored("info", palette.color(QPalette::Highlight));
        case SP_MessageBoxQuestion:
            return LineIcon::colored("question", palette.color(QPalette::Highlight));
        case SP_MessageBoxWarning:
        case SP_MessageBoxCritical:
            return LineIcon::colored("warning", ThemePalette::errorColor(palette));
        default:
            return QProxyStyle::standardIcon(icon, option, widget);
        }
    }
};

// Windows 11 дозволяє задати точні кольори заголовка вікна; старіші версії ці виклики ігнорують.
void paintWindowFrame(QWidget *window)
{
#ifdef Q_OS_WIN
    const auto handle = reinterpret_cast<HWND>(window->winId());
    if (window->windowType() == Qt::Popup) {
        const int smallCorners = 3;
        DwmSetWindowAttribute(handle, 33, &smallCorners, sizeof smallCorners);
        return;
    }
    const auto set = [handle](DWORD attribute, const QColor &color) {
        const COLORREF value = RGB(color.red(), color.green(), color.blue());
        DwmSetWindowAttribute(handle, attribute, &value, sizeof value);
    };
    const QPalette palette = QApplication::palette();
    set(34, ThemePalette::hairline(palette));
    set(35, palette.color(QPalette::Window));
    set(36, palette.color(QPalette::WindowText));
#else
    Q_UNUSED(window)
#endif
}

bool hasFrame(const QWidget *widget)
{
    if (!widget->isWindow()) return false;
    const Qt::WindowType type = widget->windowType();
    return type == Qt::Window || type == Qt::Dialog || type == Qt::Popup;
}

// Кожне вікно отримує кольори теми, щойно з'являється: і власні діалоги, і стандартні повідомлення Qt.
class WindowPainter : public QObject {
public:
    using QObject::QObject;
    bool eventFilter(QObject *object, QEvent *event) override {
        if (event->type() == QEvent::Show && object->isWidgetType()) {
            auto *widget = static_cast<QWidget *>(object);
            if (hasFrame(widget)) paintWindowFrame(widget);
        }
        return QObject::eventFilter(object, event);
    }
};

void setColorScheme(Qt::ColorScheme scheme)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    QGuiApplication::styleHints()->setColorScheme(scheme);
#else
    Q_UNUSED(scheme)
#endif
}

QString styleSheet(const QPalette &palette)
{
    const QColor window = palette.color(QPalette::Window);
    const QColor base = palette.color(QPalette::Base);
    const QColor button = palette.color(QPalette::Button);
    const QColor text = palette.color(QPalette::WindowText);
    const QColor accent = palette.color(QPalette::Highlight);
    const QColor onAccent = palette.color(QPalette::HighlightedText);
    const auto shade = [](const QColor &color) { return color.lightness() < 128 ? QString("light") : QString("dark"); };

    const QList<QPair<QString, QString>> values = {
        {"@window", window.name()},
        {"@base", base.name()},
        {"@buttonHover", ThemePalette::mix(button, text, 0.08).name()},
        {"@buttonPressed", ThemePalette::mix(button, text, 0.16).name()},
        {"@button", button.name()},
        {"@text", text.name()},
        {"@secondary", ThemePalette::secondaryText(palette).name()},
        {"@muted", palette.color(QPalette::PlaceholderText).name()},
        {"@line", ThemePalette::hairline(palette).name()},
        {"@selection", ThemePalette::mix(base, accent, 0.22).name()},
        {"@accentHover", ThemePalette::mix(accent, onAccent, 0.12).name()},
        {"@accent", accent.name()},
        {"@onAccent", onAccent.name()},
        {"@success", ThemePalette::successColor(palette).name()},
        {"@error", ThemePalette::errorColor(palette).name()},
        {"@arrows", shade(base)},
        {"@tick", shade(accent)},
    };

    QString sheet = R"(
QPushButton { background: @button; color: @text; border: 1px solid @line; border-radius: 8px; padding: 6px 14px; min-height: 18px; }
QPushButton:hover { background: @buttonHover; }
QPushButton:pressed { background: @buttonPressed; }
QPushButton:focus { border-color: @accent; }
QPushButton:disabled { color: @muted; background: @window; }
QPushButton[role="primary"], QDialogButtonBox QPushButton:default { background: @accent; color: @onAccent; border-color: @accent; }
QPushButton[role="primary"]:hover, QDialogButtonBox QPushButton:default:hover { background: @accentHover; }
QPushButton[role="primary"]:focus, QDialogButtonBox QPushButton:default:focus { border-color: @text; }
QPushButton[role="primary"]:disabled, QDialogButtonBox QPushButton:default:disabled { background: @window; color: @muted; border-color: @line; }
QDialogButtonBox QPushButton { min-width: 72px; }

QLineEdit, QComboBox, QAbstractSpinBox { background: @base; color: @text; border: 1px solid @line; border-radius: 8px; padding: 5px 10px; min-height: 20px; selection-background-color: @accent; selection-color: @onAccent; }
QLineEdit:focus, QComboBox:focus, QComboBox:on, QAbstractSpinBox:focus { border-color: @accent; }
QLineEdit:disabled, QComboBox:disabled, QAbstractSpinBox:disabled { color: @muted; background: @window; }
QAbstractSpinBox QLineEdit, QComboBox QLineEdit, QTableView QLineEdit { border: none; padding: 0; min-height: 0; background: transparent; }
QComboBox::drop-down, QDateEdit::drop-down { subcontrol-origin: padding; subcontrol-position: center right; width: 24px; border: none; }
QComboBox::down-arrow, QDateEdit::down-arrow, QAbstractSpinBox::down-arrow { image: url(:/icons/down-@arrows.svg); width: 12px; height: 12px; }
QAbstractSpinBox::up-arrow { image: url(:/icons/up-@arrows.svg); width: 12px; height: 12px; }
QAbstractSpinBox::up-button { subcontrol-origin: border; subcontrol-position: top right; width: 24px; border: none; margin-top: 2px; }
QAbstractSpinBox::down-button { subcontrol-origin: border; subcontrol-position: bottom right; width: 24px; border: none; margin-bottom: 2px; }
QComboBox QAbstractItemView { background: @base; color: @text; border: 1px solid @line; padding: 4px; outline: none; selection-background-color: @selection; selection-color: @text; }
QComboBox QAbstractItemView::item { min-height: 28px; padding: 0 8px; border-radius: 6px; }
QComboBox QAbstractItemView::item:selected { background: @selection; color: @text; }
QComboBox QAbstractItemView::item:disabled { color: @muted; }

QCheckBox, QRadioButton { spacing: 8px; }
QCheckBox::indicator, QListWidget::indicator, QTableWidget::indicator { width: 16px; height: 16px; border: 1px solid @muted; border-radius: 4px; background: @base; }
QCheckBox::indicator:hover, QCheckBox::indicator:focus, QListWidget::indicator:hover, QTableWidget::indicator:hover { border-color: @accent; }
QCheckBox::indicator:checked, QListWidget::indicator:checked, QTableWidget::indicator:checked { background: @accent; border-color: @accent; image: url(:/icons/tick-@tick.svg); }
QCheckBox::indicator:disabled { border-color: @line; background: @window; }
QRadioButton::indicator { width: 16px; height: 16px; border: 1px solid @muted; border-radius: 9px; background: @base; }
QRadioButton::indicator:hover, QRadioButton::indicator:focus { border-color: @accent; }
QRadioButton::indicator:checked { width: 8px; height: 8px; border: 5px solid @accent; border-radius: 9px; background: @base; }
QRadioButton::indicator:disabled { border-color: @line; }

QListWidget { background: @base; color: @text; border: 1px solid @line; border-radius: 8px; padding: 4px; outline: none; }
QListWidget:focus { border-color: @accent; }
QListWidget::item { min-height: 26px; padding: 0 8px; border-radius: 6px; color: @text; }
QListWidget::item:selected { background: @selection; color: @text; }

QTableView QAbstractSpinBox { border: none; border-radius: 0; }
QTableWidget::item { padding: 0 8px; }
QTableView { background: @base; border: 1px solid @line; border-radius: 8px; gridline-color: @line; outline: none; selection-background-color: @selection; selection-color: @text; }
QHeaderView { background: transparent; border: none; }
QHeaderView::section { background: transparent; color: @secondary; border: none; border-right: 1px solid @line; border-bottom: 1px solid @line; padding: 6px 8px; }
QTableCornerButton::section { background: transparent; border: none; border-right: 1px solid @line; border-bottom: 1px solid @line; }
QTextBrowser { background: @base; color: @text; border: 1px solid @line; border-radius: 8px; selection-background-color: @accent; selection-color: @onAccent; }
QScrollArea { border: 1px solid @line; border-radius: 8px; background: @base; }

QMenuBar { background: @window; padding: 4px 8px; }
QMenuBar::item { padding: 6px 10px; border-radius: 6px; background: transparent; }
QMenuBar::item:selected, QMenuBar::item:pressed { background: @button; }
QMenu { background: @base; color: @text; border: 1px solid @line; padding: 6px; }
QMenu::item { padding: 7px 28px 7px 8px; border-radius: 6px; }
QMenu::item:selected { background: @selection; }
QMenu::item:disabled { color: @muted; }
QMenu::icon { padding-left: 8px; }
QMenu::separator { height: 1px; background: @line; margin: 6px 8px; }
QMenu::right-arrow { image: url(:/icons/right-@arrows.svg); width: 12px; height: 12px; margin-right: 8px; }
QToolTip { background: @base; color: @text; border: 1px solid @line; padding: 6px 8px; }

QScrollBar:vertical { background: transparent; width: 12px; margin: 2px; }
QScrollBar:horizontal { background: transparent; height: 12px; margin: 2px; }
QScrollBar::handle { background: @line; border-radius: 4px; }
QScrollBar::handle:vertical { min-height: 32px; }
QScrollBar::handle:horizontal { min-width: 32px; }
QScrollBar::handle:hover { background: @muted; }
QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }
QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }

QFrame[role="notice"] { background: @selection; border: 1px solid @line; border-radius: 8px; }
QProgressBar { background: @base; border: 1px solid @line; border-radius: 4px; max-height: 6px; }
QProgressBar::chunk { background: @accent; border-radius: 3px; }

QLabel[role="title"] { font-size: 15pt; font-weight: 500; }
QLabel[role="strong"] { font-weight: 600; }
QLabel[role="secondary"] { color: @secondary; }
QLabel[role="success"] { color: @success; font-weight: 600; }
QLabel[role="error"] { color: @error; font-weight: 600; }
QLabel[role="week"] { color: @muted; padding: 6px 12px; }
QLabel[role="weekNow"] { color: @onAccent; background: @accent; border: 1px solid @accent; border-radius: 8px; padding: 5px 12px; font-weight: 600; }
)";
    for (const auto &value : values) sheet.replace(value.first, value.second);
    return sheet;
}

void applyPalette(const QPalette &palette)
{
    QApplication::setPalette(palette);
    qApp->setStyleSheet(styleSheet(palette));
    for (QWidget *window : QApplication::topLevelWidgets())
        if (window->isVisible() && hasFrame(window)) paintWindowFrame(window);
}

// Системна тема повторює вибір Windows: світлий чи темний режим.
Theme systemTheme()
{
    return QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark ? Theme::Dark : Theme::Light;
}

QPalette paletteOf(Theme theme)
{
    return ThemePalette::make(ThemePalette::info(static_cast<int>(theme)).colors);
}

void prepareApplication()
{
    static bool ready = false;
    if (ready) return;
    ready = true;

    QApplication::setStyle(new AppStyle);
    qApp->installEventFilter(new WindowPainter(qApp));
    QObject::connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, qApp, [] {
        if (g_current == Theme::System) applyPalette(paletteOf(systemTheme()));
    });
}
}

Theme ThemeManager::saved()
{
    QSettings settings("SmartSchedule", "SmartSchedule");
    return ThemePalette::info(settings.value("theme", static_cast<int>(Theme::System)).toInt()).id;
}

void ThemeManager::save(Theme theme)
{
    QSettings settings("SmartSchedule", "SmartSchedule");
    settings.setValue("theme", static_cast<int>(theme));
}

void ThemeManager::apply(Theme theme)
{
    prepareApplication();
    g_current = theme;

    if (theme == Theme::System) {
        setColorScheme(Qt::ColorScheme::Unknown);
        applyPalette(paletteOf(systemTheme()));
        return;
    }

    const QPalette palette = paletteOf(theme);
    setColorScheme(ThemePalette::isDark(palette) ? Qt::ColorScheme::Dark : Qt::ColorScheme::Light);
    applyPalette(palette);
}

// Зразок теми для меню: тло таблиці та акцент. Системна тема показана наполовину світлою, наполовину темною.
QIcon ThemeManager::swatch(const ThemeInfo &theme)
{
    const bool system = theme.id == Theme::System;
    const ThemeColors colors = system ? ThemePalette::info(static_cast<int>(Theme::Light)).colors : theme.colors;

    QPixmap pixmap(32, 32);
    pixmap.fill(Qt::transparent);
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor(128, 128, 128), 2));
    p.setBrush(QColor(colors.base));
    p.drawRoundedRect(QRectF(1, 1, 30, 30), 8, 8);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(system ? ThemePalette::info(static_cast<int>(Theme::Dark)).colors.base : colors.accent));
    if (system) p.drawPie(QRectF(7, 7, 18, 18), -90 * 16, 180 * 16);
    else p.drawEllipse(QRectF(9, 9, 14, 14));
    p.end();
    return QIcon(pixmap);
}

QIcon ThemeManager::colorDot(const QColor &color)
{
    QPixmap pixmap(32, 32);
    pixmap.fill(Qt::transparent);
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor(128, 128, 128), 1));
    p.setBrush(color);
    p.drawRoundedRect(QRectF(2, 2, 28, 28), 8, 8);
    p.end();
    return QIcon(pixmap);
}

void ThemeManager::setRole(QWidget *widget, const char *role)
{
    if (widget->property("role").toString() == QLatin1String(role)) return;
    widget->setProperty("role", role);
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
}
