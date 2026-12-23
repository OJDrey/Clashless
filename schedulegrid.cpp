#include "schedulegrid.h"
#include "lineicon.h"
#include "themepalette.h"
#include <QApplication>
#include <QHeaderView>
#include <QKeyEvent>
#include <QMouseEvent>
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

// data: колір предмета, тиждень і підгрупа, назва, два рядки «хто й де», найкоротше місце, чи закріплено пару, чи не буде її цього дня.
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
    QFont titleFont = semibold;
    titleFont.setStrikeOut(!data.value(7).isEmpty());

    const int lineHeight = QFontMetrics(semibold).height();
    const QRect text = card.adjusted(12, CardPadding, -8, -CardPadding);
    const int lines = qBound(1, text.height() / lineHeight, 3);

    QStringList details;
    if (lines == 2) details << data.value(3) + dot + data.value(4);
    else if (lines == 3) details << data.value(3) << (tag.isEmpty() ? QString() : tag + dot) + data.value(4);
    const QString title = (lines == 1 && !tag.isEmpty() ? tag + dot : QString()) + data.value(2);
    // Праворуч від назви: у картці з одного рядка місце, а з двох - тиждень і підгрупа.
    const QString corner = lines == 1 ? data.value(5) : lines == 2 ? tag : QString();

    QRect line(text.left(), text.top() + (text.height() - lines * lineHeight) / 2, text.width(), lineHeight);
    if (!data.value(6).isEmpty()) {
        const int side = lineHeight - 3;
        LineIcon::colored("pin", detailColor).paint(painter, QRect(line.right() - side + 1, line.top() + 2, side, side));
        line.setWidth(qMax(0, line.width() - side - 5));
    }
    if (!corner.isEmpty()) {
        painter->setPen(detailColor);
        painter->drawText(line, Qt::AlignRight | Qt::AlignVCenter, corner);
        line.setWidth(qMax(0, line.width() - QFontMetrics(plain).horizontalAdvance(corner) - 8));
    }
    const auto draw = [&](const QString &value, const QFont &font, const QColor &color) {
        painter->setFont(font);
        painter->setPen(color);
        painter->drawText(line, Qt::AlignLeft | Qt::AlignVCenter, QFontMetrics(font).elidedText(value, Qt::ElideRight, line.width()));
        line.translate(0, lineHeight);
    };
    draw(title, titleFont, titleColor);
    line.setWidth(text.width());
    for (const QString &detail : details) draw(detail, plain, detailColor);
    painter->setFont(plain);
}
}

namespace {
void paintHatch(QPainter *painter, const QRect &area, const QString &text, const QColor &color) {
    QColor hatch = color;
    hatch.setAlpha(70);
    painter->setPen(Qt::NoPen);
    painter->setBrush(QBrush(hatch, Qt::BDiagPattern));
    painter->drawRoundedRect(area, 8, 8);
    painter->setPen(color);
    painter->drawText(area, Qt::AlignCenter, text);
}
}

// Найменша висота клітинки: весь тиждень має вміщатися без прокрутки, а вищі картки самі покажуть більше рядків.
int LessonDelegate::cellHeight(const QFontMetrics &metrics, int lessons) {
    const int lines = lessons > 1 ? 1 : 2;
    const int card = lines * (metrics.height() + 1) + 2 * CardPadding;
    return lessons * card + (lessons - 1) * CardGap + 2 * CellMargin;
}

QList<QRect> LessonDelegate::cardRects(const QRect &cell, const QModelIndex &index) const {
    const QRect area = cell.adjusted(CellMargin, CellMargin, -CellMargin - 1, -CellMargin - 1);
    const int count = static_cast<int>(index.data(CardsRole).toList().size()) + (windows.contains(key(index.row(), index.column())) ? 1 : 0);
    const int available = area.height() - (count - 1) * CardGap;
    QList<QRect> rects;
    for (int i = 0; i < count; ++i) {
        const int top = area.top() + i * available / count + i * CardGap;
        const int bottom = area.top() + (i + 1) * available / count + i * CardGap;
        rects << QRect(area.left(), top, area.width(), bottom - top);
    }
    return rects;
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
    const int cell = key(index.row(), index.column());
    const QString busy = blocked.value(cell);
    const QVariantList ids = index.data(IdsRole).toList();
    const auto rects = cardRects(option.rect, index);
    for (int i = 0; i < rects.size(); ++i) {
        painter->setOpacity(!busy.isEmpty() || (draggedId > 0 && ids.value(i).toInt() == draggedId) ? 0.35 : 1);
        if (i < cards.size()) paintCard(painter, rects[i], cards[i].toStringList(), muted || !cards[i].toStringList().value(7).isEmpty());
        else paintHatch(painter, rects[i], windows.value(cell), ThemePalette::errorColor(palette));
    }
    painter->setOpacity(1);
    if (rects.isEmpty() && !busy.isEmpty()) paintHatch(painter, area, busy, ThemePalette::errorColor(palette));
    else if (rects.isEmpty() && wishes.contains(cell)) paintHatch(painter, area, wishes.value(cell), palette.color(QPalette::PlaceholderText));

    if (cell == targetCell) {
        const QColor frame = busy.isEmpty() ? ThemePalette::successColor(palette) : ThemePalette::errorColor(palette);
        painter->setPen(QPen(frame, 3));
        painter->setBrush(Qt::NoBrush);
        painter->drawRoundedRect(QRectF(option.rect).adjusted(2, 2, -3, -3), 9, 9);
    }

    // Вибрану клітинку видно завжди: саме з неї «Видалити пару» бере заняття.
    if (option.state & QStyle::State_Selected && draggedId == 0) {
        painter->setPen(QPen(palette.color(QPalette::Highlight), 2));
        painter->setBrush(Qt::NoBrush);
        painter->drawRoundedRect(QRectF(option.rect).adjusted(2, 2, -3, -3), 9, 9);
    }
    painter->restore();
}

ScheduleGrid::ScheduleGrid(QWidget *parent) : QTableWidget(0, WeekDays, parent) {
    horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    verticalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setSelectionMode(QAbstractItemView::SingleSelection);

    m_delegate = new LessonDelegate(this);
    setItemDelegate(m_delegate);
    refreshHighlight();
}

void ScheduleGrid::setBells(const QList<BellItem> &bells, int days, const SaturdayPeriod &saturdays, const StudyBreaks &breaks) {
    m_bells = bells;
    m_saturdays = saturdays;
    m_breaks = breaks;
    setRowCount(m_bells.size());
    setColumnCount(days);

    m_pairHeaders.clear();
    for (const auto &b : m_bells) {
        m_pairHeaders << QString("%1 пара").arg(b.pairNumber) + kNewLine + QString("%1 - %2").arg(b.startTime, b.endTime);
    }
    refreshHighlight();
}

int ScheduleGrid::todayColumn(const QDate &today, int days, const SaturdayPeriod &saturdays, const StudyBreaks &breaks) {
    const int day = today.dayOfWeek();
    if (day > days || (day == Qt::Saturday && !saturdays.includes(today)) || breaks.includes(today)) return -1;
    return day - 1;
}

void ScheduleGrid::setWeek(const QDate &monday) {
    m_monday = monday;
    refreshHighlight();
}

QStringList ScheduleGrid::dayTitles(const QDate &monday, int days, const StudyBreaks &breaks) {
    QStringList titles;
    for (int day = 0; day < days; ++day) {
        const QDate date = monday.addDays(day);
        const QString closed = breaks.title(date);
        titles << scheduleDayNames().value(day) + date.toString(", dd.MM") + (closed.isEmpty() ? QString() : kNewLine + closed);
    }
    return titles;
}

void ScheduleGrid::refreshHighlight() {
    const QDate date = QDate::currentDate();
    const bool shown = !m_monday.isValid() || (m_monday <= date && date < m_monday.addDays(7));
    // У тижні за датами на не навчальну суботу могли перенести пару, тож її період там не важить.
    const int today = shown ? todayColumn(date, columnCount(), m_monday.isValid() ? SaturdayPeriod() : m_saturdays, m_breaks) : -1;

    int currentRow = -1;
    if (today >= 0) {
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

    QStringList days = m_monday.isValid() ? dayTitles(m_monday, columnCount(), m_breaks) : scheduleDayNames().mid(0, columnCount());
    if (today >= 0) days[today] += " (сьогодні)";
    if (!m_monday.isValid() && columnCount() == MaxWeekDays && m_saturdays.isLimited()) days.last() += kNewLine + m_saturdays.text();
    setHorizontalHeaderLabels(days);

    QStringList pairs = m_pairHeaders;
    if (currentRow >= 0 && currentRow < pairs.size()) pairs[currentRow].insert(pairs[currentRow].indexOf(kNewLine), ", зараз");
    setVerticalHeaderLabels(pairs);

    m_delegate->todayColumn = today;
    m_delegate->currentRow = currentRow;
    viewport()->update();
}

void ScheduleGrid::showRecords(const QList<ScheduleRecord> &records, ViewMode mode, const ScheduleFilter &filter,
                               bool showWindows, int weekType, const TeacherWishes &wishes) {
    stopDrag();
    clearContents();
    m_delegate->windows.clear();
    m_delegate->wishes.clear();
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
        if (row < 0 || row >= m_bells.size() || col < 0 || col >= columnCount()) continue;

        QStringList lines, labels;
        QVariantList ids, cards;
        bool anyMatch = !filterActive;
        for (const auto &rec : list) {
            lines << recordText(rec, mode);
            labels << recordTitle(rec) + " — " + recordDetails(rec, mode) + (rec.pinned ? " — закріплено" : "");
            ids << rec.id;
            cards << QVariant(QStringList{rec.colorHex, cardTag(rec), rec.subjectName} + recordPlace(rec, mode)
                              + QStringList{recordShortPlace(rec, mode), rec.pinned ? "pin" : "", rec.dropped ? "dropped" : ""});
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

    if (showWindows) {
        const auto windows = mode == ViewMode::Group ? ScheduleAnalyzer::findGroupWindows(records, weekType)
                                                     : ScheduleAnalyzer::findWindows(records, weekType);
        m_windowsCount = windows.size();
        QMap<int, QStringList> subgroups;
        for (const auto &w : windows) {
            const int cell = LessonDelegate::key(w.pair - 1, w.day - 1);
            if (w.subgroup > 0) subgroups[cell] << QString::number(w.subgroup);
            else m_delegate->windows.insert(cell, "вікно");
        }
        for (auto it = subgroups.constBegin(); it != subgroups.constEnd(); ++it) {
            m_delegate->windows.insert(it.key(), "вікно: " + it.value().join(", ") + " підгр.");
        }
        for (auto it = cells.constBegin(); it != cells.constEnd(); ++it) {
            if (!m_delegate->windows.contains(LessonDelegate::key(it.key().first, it.key().second))) continue;
            mostLessons = qMax(mostLessons, static_cast<int>(ScheduleAnalyzer::mergeStreams(it.value()).size()) + 1);
        }
    }
    for (int row = 0; row < m_bells.size(); ++row) {
        for (int day = 1; day <= columnCount(); ++day) {
            const WishLevel wish = wishes.at(day, m_bells[row].pairNumber);
            if (wish != WishLevel::None) m_delegate->wishes.insert(LessonDelegate::key(row, day - 1), wish == WishLevel::Busy ? "недоступно" : "небажано");
        }
    }
    verticalHeader()->setMinimumSectionSize(LessonDelegate::cellHeight(fontMetrics(), mostLessons));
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

void ScheduleGrid::setBlocked(const QMap<QPair<int, int>, QString> &times) {
    m_delegate->blocked.clear();
    for (int row = 0; row < m_bells.size(); ++row) {
        for (int column = 0; column < columnCount(); ++column) {
            const QString reason = times.value(qMakePair(column + 1, m_bells[row].pairNumber));
            if (!reason.isEmpty()) m_delegate->blocked.insert(LessonDelegate::key(row, column), reason);
        }
    }
    viewport()->update();
}

void ScheduleGrid::mousePressEvent(QMouseEvent *event) {
    stopDrag();
    QTableWidget::mousePressEvent(event);
    if (!m_movable || event->button() != Qt::LeftButton) return;

    m_drag.start = event->position().toPoint();
    const Card card = cardAt(m_drag.start);
    m_drag.recordId = card.recordId;
    m_drag.card = card.rect;
}

ScheduleGrid::Card ScheduleGrid::cardAt(const QPoint &pos) const {
    const QModelIndex index = indexAt(pos);
    const QVariantList ids = index.data(IdsRole).toList();
    const auto rects = m_delegate->cardRects(visualRect(index), index);
    for (int i = 0; i < ids.size() && i < rects.size(); ++i) {
        if (rects[i].contains(pos)) return {ids[i].toInt(), rects[i]};
    }
    return {};
}

void ScheduleGrid::mouseMoveEvent(QMouseEvent *event) {
    if (m_drag.recordId <= 0) {
        QTableWidget::mouseMoveEvent(event);
        return;
    }
    m_drag.position = event->position().toPoint();
    if (!m_drag.active) {
        if ((m_drag.position - m_drag.start).manhattanLength() < QApplication::startDragDistance()) return;
        startDrag();
    }
    const QModelIndex target = indexAt(m_drag.position);
    m_delegate->targetCell = target.isValid() ? LessonDelegate::key(target.row(), target.column()) : -1;
    viewport()->update();
}

void ScheduleGrid::mouseReleaseEvent(QMouseEvent *event) {
    const Drag drag = m_drag;
    stopDrag();
    QTableWidget::mouseReleaseEvent(event);
    if (!drag.active || event->button() != Qt::LeftButton) return;

    const QModelIndex target = indexAt(event->position().toPoint());
    if (!target.isValid() || target == indexAt(drag.start)) return;
    // Далі можуть бути питання у вікнах, тому спершу завершуємо обробку миші.
    QMetaObject::invokeMethod(this, [this, id = drag.recordId, day = target.column() + 1, pair = pairNumberAt(target.row())] {
        emit lessonDropped(id, day, pair);
    }, Qt::QueuedConnection);
}

void ScheduleGrid::keyPressEvent(QKeyEvent *event) {
    if (m_drag.active) {
        if (event->key() == Qt::Key_Escape) stopDrag();
        return;
    }
    QTableWidget::keyPressEvent(event);
}

void ScheduleGrid::focusOutEvent(QFocusEvent *event) {
    stopDrag();
    QTableWidget::focusOutEvent(event);
}

void ScheduleGrid::startDrag() {
    // Картку малюємо окремо, щоб вона рухалася за мишею поверх таблиці.
    const qreal ratio = devicePixelRatioF();
    m_drag.picture = QPixmap((QSizeF(m_drag.card.size()) * ratio).toSize());
    m_drag.picture.setDevicePixelRatio(ratio);
    m_drag.picture.fill(Qt::transparent);
    const QModelIndex index = indexAt(m_drag.start);
    const qsizetype card = index.data(IdsRole).toList().indexOf(QVariant(m_drag.recordId));
    QPainter painter(&m_drag.picture);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setFont(font());
    paintCard(&painter, QRect(QPoint(), m_drag.card.size()), index.data(CardsRole).toList().value(card).toStringList(), false);

    m_drag.active = true;
    m_delegate->draggedId = m_drag.recordId;
    viewport()->setCursor(Qt::ClosedHandCursor);
    emit lessonPicked(m_drag.recordId);
}

void ScheduleGrid::stopDrag() {
    const bool active = m_drag.active;
    m_drag = Drag();
    if (!active) return;
    m_delegate->draggedId = 0;
    m_delegate->targetCell = -1;
    m_delegate->blocked.clear();
    viewport()->unsetCursor();
    viewport()->update();
}

void ScheduleGrid::paintEvent(QPaintEvent *event) {
    QTableWidget::paintEvent(event);
    if (!m_drag.active) return;
    QPainter painter(viewport());
    painter.drawPixmap(m_drag.card.topLeft() + m_drag.position - m_drag.start, m_drag.picture);
}
