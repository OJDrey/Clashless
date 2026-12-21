#include "schedulegrid.h"
#include "themepalette.h"
#include <QApplication>
#include <QHeaderView>
#include <QDate>
#include <QTime>
#include <QMap>
#include <QPair>
#include <QPainter>
#include <QPainterPath>

namespace {
constexpr int IdsRole = Qt::UserRole;
constexpr int LabelsRole = Qt::UserRole + 1;
constexpr int StateRole = Qt::UserRole + 2;
constexpr int ColorRole = Qt::UserRole + 3;
constexpr int CardsRole = Qt::UserRole + 4;
constexpr int DaysCount = 5;

enum CellState { LessonCell, SeveralLessonsCell, FilteredOutCell };
}

namespace {
constexpr int CellMargin = 3;
constexpr int CardGap = 3;
constexpr int CardPadding = 3;

QColor subjectColor(const QString &hex) {
    const QColor color(hex);
    return color.isValid() ? color : QColor("#4CAF50");
}

// Скільки рядків показати, залежить від висоти картки: назва, далі хто веде й де. Повний текст є в підказці.
void paintCard(QPainter *painter, const QRect &card, const QStringList &data, bool muted) {
    const QPalette palette = QApplication::palette();
    const QColor subject = subjectColor(data.value(0));
    const QString tag = data.value(1);
    const QString dot = QString(" ") + QChar(0x00B7) + " ";

    QPainterPath shape;
    shape.addRoundedRect(card, 8, 8);
    painter->fillPath(shape, muted ? ThemePalette::surfaceStep(palette, 0.06) : ThemePalette::cardColor(palette, subject));
    painter->save();
    painter->setClipPath(shape);
    painter->fillRect(QRect(card.left(), card.top(), 4, card.height()), muted ? ThemePalette::hairline(palette) : subject);
    painter->restore();

    const QColor titleColor = palette.color(muted ? QPalette::PlaceholderText : QPalette::Text);
    const QColor detailColor = muted ? titleColor : ThemePalette::secondaryText(palette);
    const QFont plain = painter->font();
    QFont semibold = plain;
    semibold.setWeight(QFont::DemiBold);

    const int lineHeight = QFontMetrics(semibold).height();
    const QRect text = card.adjusted(12, CardPadding, -8, -CardPadding);
    const int lines = qBound(1, text.height() / lineHeight, 3);

    QStringList details;
    if (lines == 2) details << QStringList{data.value(3), data.value(4)}.join(dot);
    else if (lines == 3) details << data.value(3) << data.value(4);
    if (!tag.isEmpty() && !details.isEmpty()) details.last().prepend(tag + dot);
    QString title = data.value(2);
    if (lines == 1) {
        if (!tag.isEmpty()) title.prepend(tag + dot);
    }

    QRect line(text.left(), text.top() + (text.height() - lines * lineHeight) / 2, text.width(), lineHeight);
    if (lines == 1) {
        const QString place = data.value(5);
        painter->setPen(detailColor);
        painter->drawText(line, Qt::AlignRight | Qt::AlignVCenter, place);
        line.setWidth(qMax(0, line.width() - QFontMetrics(plain).horizontalAdvance(place) - 8));
    }
    const auto draw = [&](const QString &value, const QFont &font, const QColor &color) {
        painter->setFont(font);
        painter->setPen(color);
        painter->drawText(line, Qt::AlignLeft | Qt::AlignVCenter, QFontMetrics(font).elidedText(value, Qt::ElideRight, line.width()));
        line.translate(0, lineHeight);
    };
    draw(title, semibold, titleColor);
    for (const QString &detail : details) draw(detail, plain, detailColor);
    painter->setFont(plain);
}
}

// Найменша висота клітинки: весь тиждень має вміщатися без прокрутки, а вищі картки самі покажуть більше рядків.
int LessonDelegate::cellHeight(const QFontMetrics &metrics, int lessons) {
    const int lines = lessons > 1 ? 1 : 2;
    const int card = lines * (metrics.height() + 1) + 2 * CardPadding;
    return lessons * card + (lessons - 1) * CardGap + 2 * CellMargin;
}

void LessonDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const {
    const QPalette palette = QApplication::palette();
    const bool today = index.column() == todayColumn;
    const bool now = index.row() == currentRow;

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setFont(option.font);

    if (today || now) {
        QColor tint = palette.color(QPalette::Highlight);
        tint.setAlphaF(today && now ? 0.45f : 0.10f);
        painter->fillRect(option.rect, tint);
    }

    const QRect area = option.rect.adjusted(CellMargin, CellMargin, -CellMargin - 1, -CellMargin - 1);
    const QVariantList cards = index.data(CardsRole).toList();
    const bool muted = index.data(StateRole).toInt() == FilteredOutCell;
    const int count = static_cast<int>(cards.size());
    for (int i = 0; i < count; ++i) {
        const int available = area.height() - (count - 1) * CardGap;
        const int top = area.top() + i * available / count + i * CardGap;
        const int bottom = area.top() + (i + 1) * available / count + i * CardGap;
        paintCard(painter, QRect(area.left(), top, area.width(), bottom - top), cards[i].toStringList(), muted);
    }

    if (windows.contains(key(index.row(), index.column()))) {
        const QColor color = ThemePalette::errorColor(palette);
        QColor hatch = color;
        hatch.setAlpha(70);
        painter->setPen(Qt::NoPen);
        painter->setBrush(QBrush(hatch, Qt::BDiagPattern));
        painter->drawRoundedRect(area, 8, 8);
        painter->setPen(color);
        painter->drawText(area, Qt::AlignCenter, "вікно");
    }

    // Вибрану клітинку видно завжди: саме з неї «Видалити пару» бере заняття.
    if (option.state & QStyle::State_Selected) {
        painter->setPen(QPen(palette.color(QPalette::Highlight), 2));
        painter->setBrush(Qt::NoBrush);
        painter->drawRoundedRect(QRectF(option.rect).adjusted(2, 2, -3, -3), 9, 9);
    }
    painter->restore();
}

ScheduleGrid::ScheduleGrid(QWidget *parent) : QTableWidget(0, DaysCount, parent) {
    horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    verticalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setSelectionMode(QAbstractItemView::SingleSelection);

    m_delegate = new LessonDelegate(this);
    setItemDelegate(m_delegate);
    setHorizontalHeaderLabels(scheduleDayNames());
}

void ScheduleGrid::setBells(const QList<BellItem> &bells) {
    m_bells = bells;
    setRowCount(m_bells.size());

    m_pairHeaders.clear();
    for (const auto &b : m_bells) {
        m_pairHeaders << QString("%1 пара").arg(b.pairNumber) + kNewLine + QString("%1 - %2").arg(b.startTime, b.endTime);
    }
    refreshHighlight();
}

void ScheduleGrid::refreshHighlight() {
    const int dayOfWeek = QDate::currentDate().dayOfWeek();
    const int todayColumn = dayOfWeek <= DaysCount ? dayOfWeek - 1 : -1;

    int currentRow = -1;
    if (todayColumn >= 0) {
        const QTime now = QTime::currentTime();
        for (int i = 0; i < m_bells.size(); ++i) {
            const QTime start = QTime::fromString(m_bells[i].startTime, "hh:mm");
            const QTime end = QTime::fromString(m_bells[i].endTime, "hh:mm");
            if (now >= start && now <= end) {
                currentRow = i;
                break;
            }
        }
    }

    QStringList days = scheduleDayNames();
    if (todayColumn >= 0) days[todayColumn] += " (сьогодні)";
    setHorizontalHeaderLabels(days);

    QStringList pairs = m_pairHeaders;
    if (currentRow >= 0 && currentRow < pairs.size()) pairs[currentRow].insert(pairs[currentRow].indexOf(kNewLine), ", зараз");
    setVerticalHeaderLabels(pairs);

    m_delegate->todayColumn = todayColumn;
    m_delegate->currentRow = currentRow;
    viewport()->update();
}

void ScheduleGrid::showRecords(const QList<ScheduleRecord> &records, ViewMode mode, const ScheduleFilter &filter,
                               bool showWindows, int weekType) {
    clearContents();
    m_delegate->windows.clear();
    m_windowsCount = 0;

    QMap<QPair<int, int>, QList<ScheduleRecord>> cells;
    for (const auto &rec : records) {
        cells[qMakePair(rec.pairNumber - 1, rec.dayOfWeek - 1)].append(rec);
    }

    int mostLessons = 1;
    const bool filterActive = filter.isActive();
    const QString separator = QString(kNewLine) + "-----------------" + kNewLine;

    for (auto it = cells.constBegin(); it != cells.constEnd(); ++it) {
        const int row = it.key().first;
        const int col = it.key().second;
        const auto list = ScheduleAnalyzer::mergeStreams(it.value());
        if (row < 0 || row >= m_bells.size() || col < 0 || col >= DaysCount) continue;

        QStringList lines, labels;
        QVariantList ids, cards;
        bool anyMatch = !filterActive;
        for (const auto &rec : list) {
            lines << recordText(rec, mode);
            labels << recordTitle(rec) + " — " + recordDetails(rec, mode);
            ids << rec.id;
            cards << QVariant(QStringList{rec.colorHex, weekTag(rec.weekType), rec.subjectName} + recordPlace(rec, mode) + QStringList{recordShortPlace(rec, mode)});
            if (filterActive && filter.matches(rec)) anyMatch = true;
        }

        auto *item = new QTableWidgetItem(lines.join(separator));
        item->setData(StateRole, !anyMatch ? FilteredOutCell : list.size() > 1 ? SeveralLessonsCell : LessonCell);
        item->setData(ColorRole, list.first().colorHex);
        item->setData(IdsRole, ids);
        item->setData(LabelsRole, labels);
        item->setData(CardsRole, cards);
        item->setToolTip("<p style='white-space:pre'>" + labels.join(kNewLine).toHtmlEscaped() + "</p>");
        mostLessons = qMax(mostLessons, static_cast<int>(list.size()));
        setItem(row, col, item);
    }

    verticalHeader()->setMinimumSectionSize(LessonDelegate::cellHeight(fontMetrics(), mostLessons));

    if (showWindows) {
        const auto windows = ScheduleAnalyzer::findWindows(records, weekType);
        m_windowsCount = windows.size();
        for (const auto &w : windows) {
            m_delegate->windows.insert(LessonDelegate::key(w.pair - 1, w.day - 1));
        }
    }
    viewport()->update();
}

namespace {
CellColors lessonColors(const QTableWidgetItem *item) {
    const QColor background = subjectColor(item->data(ColorRole).toString());
    return {background, background.lightness() < 128 ? QColor(Qt::white) : QColor(Qt::black)};
}
}

// Файл не повинен залежати від теми програми, тому для нього кольори сталі.
CellColors ScheduleGrid::exportColorsAt(int row, int column) const {
    const auto *cell = item(row, column);
    if (!cell) return {};
    switch (cell->data(StateRole).toInt()) {
    case FilteredOutCell: return {QColor("#CFD8DC"), QColor("#78909C")};
    case SeveralLessonsCell: return {QColor("#E3F2FD"), QColor(Qt::black)};
    default: return lessonColors(cell);
    }
}

int ScheduleGrid::pairNumberAt(int row) const {
    return row >= 0 && row < m_bells.size() ? m_bells[row].pairNumber : 0;
}

QVariantList ScheduleGrid::recordIdsAt(int row, int column) const {
    const auto *cell = item(row, column);
    return cell ? cell->data(IdsRole).toList() : QVariantList();
}

QStringList ScheduleGrid::recordLabelsAt(int row, int column) const {
    const auto *cell = item(row, column);
    return cell ? cell->data(LabelsRole).toStringList() : QStringList();
}
