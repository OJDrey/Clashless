#include "roomloaddialog.h"
#include "language.h"
#include "theme.h"
#include "lineicon.h"
#include "entityscheduledialog.h"
#include <QHBoxLayout>
#include <QHeaderView>
#include "messages.h"
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>
#include <algorithm>

RoomLoadDialog::RoomLoadDialog(QWidget *parent) : QDialog(parent) {
    setWindowTitle(Lang::tr("Завантаженість аудиторій"));
    resize(960, 680);

    m_weekCombo = new QComboBox(this);
    m_weekCombo->addItem(Lang::tr("Середнє за цикл тижнів"), 0);
    for (int w = 1; w <= 4; ++w) {
        m_weekCombo->addItem(weekTypeName(w), w);
    }

    m_infoLabel = new QLabel(this);
    m_infoLabel->setWordWrap(true);

    m_tableWidget = new QTableWidget(0, 4, this);
    m_tableWidget->setHorizontalHeaderLabels({Lang::tr("Аудиторія"), Lang::tr("Місткість"), Lang::tr("Зайнято пар / тиждень"), Lang::tr("Завантаженість, %")});
    m_tableWidget->verticalHeader()->hide();
    m_tableWidget->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_tableWidget->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_tableWidget->setSelectionMode(QAbstractItemView::SingleSelection);
    m_tableWidget->setEditTriggers(QAbstractItemView::NoEditTriggers);

    m_chart = new BarChartWidget(this);
    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setWidget(m_chart);

    auto *scheduleBtn = new QPushButton(LineIcon::get("calendar"), Lang::tr("Розклад аудиторії..."), this);
    m_reportButtons = new ReportButtons([this] { return report(); }, this);
    auto *closeBtn = new QPushButton(Lang::tr("Закрити"), this);

    auto *topLayout = new QHBoxLayout();
    topLayout->addWidget(new QLabel(Lang::tr("Тиждень:"), this));
    topLayout->addWidget(m_weekCombo);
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

    connect(m_weekCombo, &QComboBox::currentIndexChanged, this, &RoomLoadDialog::reload);
    connect(scheduleBtn, &QPushButton::clicked, this, &RoomLoadDialog::onShowScheduleClicked);
    connect(m_tableWidget, &QTableWidget::cellDoubleClicked, this, &RoomLoadDialog::onShowScheduleClicked);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);

    reload();
}

void RoomLoadDialog::reload() {
    auto &db = DatabaseManager::instance();
    db.clearReadError();
    const auto rooms = db.getClassrooms();
    const int pairsPerDay = db.getBellSchedule().size();
    const int days = db.studyDays();

    QMap<int, QList<ScheduleRecord>> records;
    int cycle = 1;
    for (const auto &r : rooms) {
        records[r.id] = db.getScheduleForClassroom(r.id, 0);
        cycle = qMax(cycle, ScheduleAnalyzer::cycleLength(records[r.id]));
    }

    // Після збою в таблиці лишаються попередні числа: нові були б заниженими.
    const bool failed = !db.readError().isEmpty();
    ThemeManager::setRole(m_infoLabel, failed ? "error" : "secondary");
    m_reportButtons->setEnabled(!failed);
    if (failed) {
        m_infoLabel->setText(Messages::readFailure(db.readError()));
        return;
    }

    const int week = m_weekCombo->currentData().toInt();
    m_rows.clear();
    for (const auto &r : rooms) {
        Row row;
        row.roomId = r.id;
        row.room = r.roomNumber;
        row.capacity = r.capacity;
        row.load = ScheduleAnalyzer::computeRoomLoad(records[r.id], pairsPerDay, week, cycle, days);
        m_rows.append(row);
    }

    std::sort(m_rows.begin(), m_rows.end(), [](const Row &a, const Row &b) {
        return a.load.percent > b.load.percent;
    });

    auto centered = [](const QString &text) {
        auto *item = new QTableWidgetItem(text);
        item->setTextAlignment(Qt::AlignCenter);
        return item;
    };

    m_tableWidget->clearContents();
    m_tableWidget->setRowCount(m_rows.size());

    QStringList labels;
    QList<double> values;
    for (int i = 0; i < m_rows.size(); ++i) {
        const Row &r = m_rows[i];
        auto *nameItem = new QTableWidgetItem(Lang::tr("Ауд. %1").arg(r.room));
        nameItem->setData(Qt::UserRole, r.roomId);
        m_tableWidget->setItem(i, 0, nameItem);
        m_tableWidget->setItem(i, 1, centered(QString::number(r.capacity)));
        m_tableWidget->setItem(i, 2, centered(QString::number(r.load.busyPairs, 'f', 1)));
        m_tableWidget->setItem(i, 3, centered(QString::number(r.load.percent, 'f', 1) + "%"));

        labels << Lang::tr("Ауд. %1 (місць: %2)").arg(r.room).arg(r.capacity);
        values << r.load.percent;
    }

    m_infoLabel->setText(Lang::tr("Усього слотів на тиждень в одній аудиторії: %1 (%2 днів × %3 пар). "
                                 "Завантаженість = зайняті слоти / усі слоти.")
                             .arg(days * pairsPerDay).arg(days).arg(pairsPerDay));
    m_chart->setData(Lang::tr("Завантаженість аудиторій, %"), labels, values, "%", 100.0);
    m_reportButtons->setEnabled(!m_rows.isEmpty());
}

Report RoomLoadDialog::report() const {
    Report report;
    report.title = windowTitle();
    report.subtitle = m_weekCombo->currentText() + Lang::tr(", станом на ") + QDate::currentDate().toString("dd.MM.yyyy");
    report.headers = QStringList{Lang::tr("Аудиторія"), Lang::tr("Місткість"), Lang::tr("Зайнято пар / тиждень"), Lang::tr("Завантаженість, %")};
    report.centered = {1, 2, 3};
    report.decimals = {2, 3};
    report.note = m_infoLabel->text();
    report.fileName = report.title + ", " + m_weekCombo->currentText();
    for (const auto &r : m_rows) {
        report.rows << QStringList{r.room, QString::number(r.capacity), QString::number(r.load.busyPairs, 'f', 1), QString::number(r.load.percent, 'f', 1)};
    }
    return report;
}

void RoomLoadDialog::onShowScheduleClicked() {
    const auto *item = m_tableWidget->item(m_tableWidget->currentRow(), 0);
    if (!item) {
        Messages::information(this, Lang::tr("Інформація"), Lang::tr("Оберіть аудиторію у таблиці."));
        return;
    }

    EntityScheduleDialog::showFor(ViewMode::Classroom, item->data(Qt::UserRole).toInt(), item->text(), this);
}
