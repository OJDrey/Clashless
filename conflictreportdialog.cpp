#include "conflictreportdialog.h"
#include "language.h"
#include "theme.h"
#include "lineicon.h"
#include "messages.h"
#include <QHBoxLayout>
#include <QHeaderView>
#include <QPushButton>
#include <QVBoxLayout>
#include <algorithm>

ConflictReportDialog::ConflictReportDialog(QWidget *parent) : QDialog(parent) {
    setWindowTitle(Lang::tr("Звіт про конфлікти розкладу"));
    resize(860, 460);

    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setWordWrap(true);
    ThemeManager::setRole(m_summaryLabel, "strong");

    m_tableWidget = new QTableWidget(0, 4, this);
    m_tableWidget->setHorizontalHeaderLabels({Lang::tr("Тип"), Lang::tr("День"), Lang::tr("Пара"), Lang::tr("Опис")});
    m_tableWidget->verticalHeader()->hide();
    m_tableWidget->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_tableWidget->horizontalHeader()->setStretchLastSection(true);
    m_tableWidget->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_tableWidget->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_tableWidget->setSelectionMode(QAbstractItemView::SingleSelection);

    auto *recheckBtn = new QPushButton(LineIcon::get("refresh"), Lang::tr("Перевірити знову"), this);
    m_reportButtons = new ReportButtons([this] { return report(); }, this);
    auto *closeBtn = new QPushButton(Lang::tr("Закрити"), this);
    auto *hint = new QLabel(Lang::tr("Подвійний клік по рядку відкриває розклад відповідної групи."), this);
    ThemeManager::setRole(hint, "secondary");

    auto *bottomLayout = new QHBoxLayout();
    bottomLayout->addWidget(hint, 1);
    bottomLayout->addWidget(recheckBtn);
    bottomLayout->addWidget(m_reportButtons);
    bottomLayout->addWidget(closeBtn);

    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->addWidget(m_summaryLabel);
    mainLayout->addWidget(m_tableWidget);
    mainLayout->addLayout(bottomLayout);

    connect(recheckBtn, &QPushButton::clicked, this, &ConflictReportDialog::runCheck);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_tableWidget, &QTableWidget::cellDoubleClicked, this, &ConflictReportDialog::onRowActivated);

    runCheck();
}

void ConflictReportDialog::runCheck() {
    auto &db = DatabaseManager::instance();
    db.clearReadError();
    const auto records = db.getAllScheduleRecords();
    const auto bells = db.getBellSchedule();
    const bool failed = !db.readError().isEmpty();
    m_conflicts = failed ? QList<ScheduleAnalyzer::Conflict>() : ScheduleAnalyzer::findConflicts(records, bells);

    m_reportButtons->setEnabled(!m_conflicts.isEmpty());

    m_tableWidget->setRowCount(m_conflicts.size());
    for (int i = 0; i < m_conflicts.size(); ++i) {
        const auto &c = m_conflicts[i];
        const QStringList cells = {c.type, scheduleDayNames().value(c.day - 1), QString::number(c.pair), c.description};
        for (int col = 0; col < cells.size(); ++col) {
            m_tableWidget->setItem(i, col, new QTableWidgetItem(cells[col]));
        }
    }

    const int remarks = static_cast<int>(std::count_if(m_conflicts.cbegin(), m_conflicts.cend(),
                                                       [](const ScheduleAnalyzer::Conflict &c) { return c.remark; }));
    const int conflicts = static_cast<int>(m_conflicts.size()) - remarks;
    ThemeManager::setRole(m_summaryLabel, conflicts > 0 || failed ? "error" : remarks > 0 ? "strong" : "success");
    if (failed) {
        m_summaryLabel->setText(Lang::tr("Перевірку не виконано. ") + Messages::readFailure(db.readError()));
    } else {
        QString summary = conflicts > 0 ? Lang::tr("Знайдено конфліктів: %1.").arg(conflicts)
                                        : Lang::tr("Конфліктів не знайдено. Усю базу розкладу перевірено.");
        if (remarks > 0) summary += Lang::tr(" Зауважень щодо місць і побажань викладачів: %1.").arg(remarks);
        m_summaryLabel->setText(summary);
    }
}

Report ConflictReportDialog::report() const {
    Report report;
    report.title = Lang::tr("Конфлікти розкладу");
    report.subtitle = Lang::tr("Станом на ") + QDate::currentDate().toString("dd.MM.yyyy") + ". " + m_summaryLabel->text();
    report.headers = QStringList{Lang::tr("Тип"), Lang::tr("День"), Lang::tr("Пара"), Lang::tr("Опис")};
    report.centered = {2};
    report.fileName = report.title;
    for (const auto &c : m_conflicts) report.rows << QStringList{c.type, scheduleDayNames().value(c.day - 1), QString::number(c.pair), c.description};
    return report;
}

void ConflictReportDialog::onRowActivated(int row) {
    if (row < 0 || row >= m_conflicts.size()) return;
    emit groupRequested(m_conflicts[row].groupId);
    accept();
}
