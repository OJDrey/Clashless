#include "workloaddialog.h"
#include "language.h"
#include "theme.h"
#include "lineicon.h"
#include "entityscheduledialog.h"
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QHeaderView>
#include "messages.h"
#include "weekcycle.h"
#include <QCalendarWidget>
#include <QScrollArea>
#include <QPainter>
#include <algorithm>

namespace {
constexpr int Margin = 16;
constexpr int LabelWidth = 190;
constexpr int RowHeight = 32;
constexpr int TitleHeight = 32;
constexpr int ValueWidth = 56;
}

BarChartWidget::BarChartWidget(QWidget *parent) : QWidget(parent) {
    setAutoFillBackground(true);
    setBackgroundRole(QPalette::Base);
}

void BarChartWidget::setData(const QString &title, const QStringList &labels, const QList<double> &values,
                             const QString &suffix, double fixedMax) {
    m_title = title;
    m_suffix = suffix;
    m_fixedMax = fixedMax;
    m_labels = labels;
    m_values = values;
    setMinimumHeight(TitleHeight + 2 * Margin + static_cast<int>(m_values.size()) * RowHeight);
    update();
}

void BarChartWidget::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(palette().text().color());

    QFont titleFont = font();
    titleFont.setWeight(QFont::DemiBold);
    p.setFont(titleFont);
    p.drawText(QRect(Margin, Margin / 2, width() - 2 * Margin, TitleHeight), Qt::AlignVCenter | Qt::AlignLeft, m_title);
    p.setFont(font());

    if (m_values.isEmpty()) {
        p.drawText(rect(), Qt::AlignCenter, Lang::tr("Немає даних"));
        return;
    }

    double maxValue = m_fixedMax > 0 ? m_fixedMax : *std::max_element(m_values.cbegin(), m_values.cend());
    if (maxValue <= 0) maxValue = 1;

    const int barsLeft = Margin + LabelWidth + Margin;
    const int barAreaWidth = qMax(20, width() - barsLeft - ValueWidth - 2 * Margin);
    const int top = Margin + TitleHeight;

    p.setPen(ThemePalette::hairline(palette()));
    p.drawLine(barsLeft, top, barsLeft, top + static_cast<int>(m_values.size()) * RowHeight);

    for (int i = 0; i < m_values.size(); ++i) {
        const int y = top + i * RowHeight;

        p.setPen(palette().text().color());
        p.drawText(QRect(Margin, y, LabelWidth, RowHeight), Qt::AlignVCenter | Qt::AlignRight,
                   fontMetrics().elidedText(m_labels.value(i), Qt::ElideRight, LabelWidth - 8));

        const int barWidth = static_cast<int>(barAreaWidth * m_values[i] / maxValue);
        const QRect bar(barsLeft + 1, y + 8, qMax(barWidth, 1), RowHeight - 16);
        p.setPen(Qt::NoPen);
        p.setBrush(palette().highlight());
        p.drawRoundedRect(bar, 4, 4);
        p.setPen(palette().text().color());

        p.drawText(QRect(bar.right() + 8, y, ValueWidth, RowHeight), Qt::AlignVCenter | Qt::AlignLeft,
                   QString::number(m_values[i], 'f', 1) + m_suffix);
    }
}

WorkloadDialog::WorkloadDialog(QWidget *parent) : QDialog(parent) {
    setWindowTitle(Lang::tr("Навантаження викладачів"));
    resize(960, 680);

    m_weekCombo = new QComboBox(this);
    m_weekCombo->addItem(Lang::tr("Середнє за цикл тижнів"), 0);
    for (int w = 1; w <= 4; ++w) {
        m_weekCombo->addItem(weekTypeName(w), w);
    }
    m_weekCombo->addItem(Lang::tr("Фактично проведено за період"), ActualPeriod);
    m_metricCombo = new QComboBox(this);
    fillMetrics();

    const QDate today = QDate::currentDate(), start = WeekCycle::semesterStart();
    const QDate end = WeekCycle::lastDay(start, DatabaseManager::instance().studyBreaks());
    m_periodPanel = new QWidget(this);
    auto *periodLayout = new QHBoxLayout(m_periodPanel);
    periodLayout->setContentsMargins(0, 0, 0, 0);
    const auto addDate = [&](const QString &text, const QDate &date) {
        auto *edit = new QDateEdit(date, m_periodPanel);
        edit->setCalendarPopup(true);
        edit->calendarWidget()->setMinimumSize(300, 240);
        edit->setDisplayFormat("dd.MM.yyyy");
        periodLayout->addWidget(new QLabel(text, m_periodPanel));
        periodLayout->addWidget(edit);
        connect(edit, &QDateEdit::dateChanged, this, &WorkloadDialog::reload);
        return edit;
    };
    m_fromEdit = addDate(Lang::tr("з"), start);
    // До сьогодні: далі пари ще не відбулися. Після кінця семестру їх немає.
    m_toEdit = addDate(Lang::tr("до"), qMax(start, qMin(today, end)));
    m_periodPanel->hide();

    m_infoLabel = new QLabel(this);
    m_infoLabel->setWordWrap(true);

    m_tableWidget = new QTableWidget(0, 5, this);
    m_tableWidget->setHorizontalHeaderLabels(headers());
    m_tableWidget->verticalHeader()->hide();
    m_tableWidget->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_tableWidget->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_tableWidget->setSelectionMode(QAbstractItemView::SingleSelection);
    m_tableWidget->setEditTriggers(QAbstractItemView::NoEditTriggers);

    m_chart = new BarChartWidget(this);
    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setWidget(m_chart);

    auto *scheduleBtn = new QPushButton(LineIcon::get("calendar"), Lang::tr("Розклад викладача та вікна..."), this);
    m_reportButtons = new ReportButtons([this] { return report(); }, this);
    auto *closeBtn = new QPushButton(Lang::tr("Закрити"), this);

    auto *topLayout = new QHBoxLayout();
    topLayout->addWidget(new QLabel(Lang::tr("Тиждень:"), this));
    topLayout->addWidget(m_weekCombo);
    topLayout->addWidget(m_periodPanel);
    topLayout->addWidget(new QLabel(Lang::tr("Діаграма:"), this));
    topLayout->addWidget(m_metricCombo);
    topLayout->addStretch(1);

    auto *bottomLayout = new QHBoxLayout();
    bottomLayout->addWidget(scheduleBtn);
    bottomLayout->addWidget(m_reportButtons);
    bottomLayout->addStretch(1);
    bottomLayout->addWidget(closeBtn);

    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->addLayout(topLayout);
    mainLayout->addWidget(m_infoLabel);
    mainLayout->addWidget(m_tableWidget, 2);
    mainLayout->addWidget(scroll, 3);
    mainLayout->addLayout(bottomLayout);

    connect(m_weekCombo, &QComboBox::currentIndexChanged, this, [this] {
        m_periodPanel->setVisible(isActual());
        fillMetrics();
        reload();
    });
    connect(m_metricCombo, &QComboBox::currentIndexChanged, this, &WorkloadDialog::updateChart);
    connect(scheduleBtn, &QPushButton::clicked, this, &WorkloadDialog::onShowScheduleClicked);
    connect(m_tableWidget, &QTableWidget::cellDoubleClicked, this, &WorkloadDialog::onShowScheduleClicked);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);

    reload();
}

QStringList WorkloadDialog::headers() const {
    return QStringList{Lang::tr("Викладач"), Lang::tr("Кафедра")} + (isActual() ? QStringList{Lang::tr("Проведено пар"), Lang::tr("Проведено годин"), Lang::tr("Годин за розкладом")}
                                                            : QStringList{Lang::tr("Пар / тиждень"), Lang::tr("Годин / тиждень"), Lang::tr("Вікон / тиждень")});
}

QString WorkloadDialog::periodText() const {
    return m_fromEdit->date().toString("dd.MM.yyyy") + " - " + m_toEdit->date().toString("dd.MM.yyyy");
}

// Дані кожного пункту - номер числового стовпця.
void WorkloadDialog::fillMetrics() {
    const QSignalBlocker blocker(m_metricCombo);
    const int index = qMax(0, m_metricCombo->currentIndex());
    m_metricCombo->clear();
    const bool actual = isActual();
    m_metricCombo->addItem(actual ? Lang::tr("Проведено годин") : Lang::tr("Годин на тиждень"), 1);
    m_metricCombo->addItem(actual ? Lang::tr("Проведено пар") : Lang::tr("Пар на тиждень"), 0);
    m_metricCombo->addItem(actual ? Lang::tr("Годин за розкладом") : Lang::tr("Вікон на тиждень"), 2);
    m_metricCombo->setCurrentIndex(index);
}

void WorkloadDialog::reload() {
    auto &db = DatabaseManager::instance();
    db.clearReadError();
    const auto teachers = db.getTeachers();
    const auto hours = ScheduleAnalyzer::pairHours(db.getBellSchedule());

    QMap<int, QList<ScheduleRecord>> records;
    int cycle = 1;
    const bool actual = isActual();
    for (const auto &t : teachers) {
        if (actual) break;
        records[t.id] = db.getScheduleForTeacher(t.id, 0);
        cycle = qMax(cycle, ScheduleAnalyzer::cycleLength(records[t.id]));
    }
    const QDate from = m_fromEdit->date(), to = m_toEdit->date();
    const bool wrongPeriod = actual && (from > to || from.addYears(1) < to);
    const auto held = actual && !wrongPeriod ? StudyCalendar::load().actualLoad(from, to, hours) : QMap<int, ActualLoad>();

    // Після збою в таблиці лишаються попередні числа: нові були б заниженими.
    const bool failed = !db.readError().isEmpty();
    ThemeManager::setRole(m_infoLabel, failed || wrongPeriod ? "error" : "secondary");
    m_reportButtons->setEnabled(!failed);
    if (failed) {
        m_infoLabel->setText(Messages::readFailure(db.readError()));
        return;
    }

    const int week = m_weekCombo->currentData().toInt();
    m_rows.clear();
    for (const auto &t : teachers) {
        Row row;
        row.teacherId = t.id;
        row.name = t.name;
        row.department = t.department;
        if (actual) {
            const ActualLoad load = held.value(t.id);
            row.values[0] = load.lessons;
            row.values[1] = load.hours;
            row.values[2] = load.plannedHours;
        } else {
            const auto load = ScheduleAnalyzer::computeLoad(records[t.id], hours, week, cycle);
            row.values[0] = load.lessons;
            row.values[1] = load.hours;
            row.values[2] = load.windows;
        }
        m_rows.append(row);
    }

    auto numberItem = [](double value) {
        auto *item = new QTableWidgetItem(QString::number(value, 'f', 1));
        item->setTextAlignment(Qt::AlignCenter);
        return item;
    };

    m_tableWidget->setHorizontalHeaderLabels(headers());
    m_tableWidget->clearContents();
    m_tableWidget->setRowCount(m_rows.size());
    for (int i = 0; i < m_rows.size(); ++i) {
        const Row &r = m_rows[i];
        auto *nameItem = new QTableWidgetItem(r.name);
        nameItem->setData(Qt::UserRole, r.teacherId);
        m_tableWidget->setItem(i, 0, nameItem);
        m_tableWidget->setItem(i, 1, new QTableWidgetItem(r.department));
        for (int value = 0; value < 3; ++value) m_tableWidget->setItem(i, 2 + value, numberItem(r.values[value]));
    }

    const QString hour = Lang::tr(" Година = реальна тривалість пар за розкладом дзвінків.");
    if (wrongPeriod) {
        m_infoLabel->setText(from > to ? Lang::tr("Кінець періоду раніше за початок.") : Lang::tr("Період довший за рік."));
    } else if (actual) {
        m_infoLabel->setText(Lang::tr("Враховано заміни, скасовані й перенесені пари, свята та навчальні суботи: пару зараховано тому, хто її провів.")
                             + (to > QDate::currentDate() ? Lang::tr(" Пари після сьогодні ще не відбулися, їх пораховано наперед.") : QString()) + hour);
    } else {
        m_infoLabel->setText(Lang::tr("Довжина циклу тижнів у розкладі: %1.").arg(cycle) + hour);
    }
    m_reportButtons->setEnabled(!m_rows.isEmpty() && !wrongPeriod);
    updateChart();
}

Report WorkloadDialog::report() const {
    Report report;
    report.title = windowTitle();
    report.subtitle = m_weekCombo->currentText() + (isActual() ? " " + periodText() : QString()) + Lang::tr(", станом на ") + QDate::currentDate().toString("dd.MM.yyyy");
    report.headers = headers();
    report.centered = report.decimals = {2, 3, 4};
    report.note = m_infoLabel->text();
    report.fileName = report.title + ", " + (isActual() ? periodText() : m_weekCombo->currentText());
    for (const auto &r : m_rows) {
        report.rows << QStringList{r.name, r.department, QString::number(r.values[0], 'f', 1), QString::number(r.values[1], 'f', 1), QString::number(r.values[2], 'f', 1)};
    }
    return report;
}

void WorkloadDialog::updateChart() {
    const int metric = m_metricCombo->currentData().toInt();
    auto valueOf = [metric](const Row &r) { return r.values[metric]; };

    QList<Row> sorted = m_rows;
    std::sort(sorted.begin(), sorted.end(), [&](const Row &a, const Row &b) {
        return valueOf(a) > valueOf(b);
    });

    QStringList names;
    QList<double> values;
    for (const auto &r : sorted) {
        names << r.name;
        values << valueOf(r);
    }
    m_chart->setData(m_metricCombo->currentText(), names, values);
}

void WorkloadDialog::onShowScheduleClicked() {
    const auto *item = m_tableWidget->item(m_tableWidget->currentRow(), 0);
    if (!item) {
        Messages::information(this, Lang::tr("Інформація"), Lang::tr("Оберіть викладача у таблиці."));
        return;
    }

    EntityScheduleDialog::showFor(ViewMode::Teacher, item->data(Qt::UserRole).toInt(), item->text(), this);
}
