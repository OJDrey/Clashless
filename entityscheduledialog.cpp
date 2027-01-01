#include "entityscheduledialog.h"
#include "language.h"
#include "theme.h"
#include "lineicon.h"
#include "messages.h"
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QPushButton>

EntityScheduleDialog::EntityScheduleDialog(ViewMode mode, int entityId, const QString &name, QWidget *parent)
    : QDialog(parent), m_mode(mode), m_entityId(entityId)
{
    setWindowTitle(viewModeTitle(mode) + ": " + name);
    resize(980, 620);

    m_weekCombo = new QComboBox(this);
    m_weekCombo->addItem(Lang::tr("Усі тижні"), 0);
    for (int w = 1; w <= 4; ++w) {
        m_weekCombo->addItem(weekTypeName(w), w);
    }

    m_windowsLabel = new QLabel(this);
    m_windowsLabel->setWordWrap(true);

    m_grid = new ScheduleGrid(this);

    auto *closeBtn = new QPushButton(Lang::tr("Закрити"), this);

    auto *topLayout = new QHBoxLayout();
    topLayout->addWidget(new QLabel(Lang::tr("Фільтр тижня:"), this));
    topLayout->addWidget(m_weekCombo);
    topLayout->addWidget(m_windowsLabel, 1);

    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->addLayout(topLayout);
    mainLayout->addWidget(m_grid);
    mainLayout->addWidget(closeBtn, 0, Qt::AlignRight);

    connect(m_weekCombo, &QComboBox::currentIndexChanged, this, &EntityScheduleDialog::reload);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);

    reload();
}

void EntityScheduleDialog::showFor(ViewMode mode, int entityId, const QString &name, QWidget *parent) {
    EntityScheduleDialog dlg(mode, entityId, name, parent);
    const QString error = DatabaseManager::instance().readError();
    if (error.isEmpty()) {
        dlg.exec();
    } else {
        Messages::critical(parent, Lang::tr("Помилка"), Messages::readFailure(error));
    }
}

void EntityScheduleDialog::reload() {
    auto &db = DatabaseManager::instance();
    db.clearReadError();
    const int week = m_weekCombo->currentData().toInt();
    const auto records = db.getScheduleForEntity(entityOf(m_mode), m_entityId, week);

    const auto bells = db.getBellSchedule();
    const int days = db.studyDays();
    const auto saturdays = db.saturdayPeriod();
    const auto wishes = m_mode == ViewMode::Teacher ? db.getTeacherWishes(m_entityId) : TeacherWishes();

    const bool failed = !db.readError().isEmpty();
    ThemeManager::setRole(m_windowsLabel, failed ? "error" : "strong");
    if (failed) {
        m_windowsLabel->setText(Messages::readFailure(db.readError()));
        return;
    }

    const bool windows = m_mode != ViewMode::Classroom;
    m_grid->setBells(bells, days, saturdays, db.studyBreaks());
    m_grid->showRecords(records, m_mode, ScheduleFilter(), windows, week, wishes);
    m_windowsLabel->setText(windows ? Lang::tr("Вікон у розкладі: %1").arg(m_grid->windowsCount()) : QString());
}
