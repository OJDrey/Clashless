#include "saturdaydialog.h"
#include "language.h"
#include "messages.h"
#include "theme.h"
#include "weekcycle.h"
#include <QCalendarWidget>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QVBoxLayout>

SaturdayDialog::SaturdayDialog(QWidget *parent) : QDialog(parent) {
    setWindowTitle(Lang::tr("Навчальні суботи"));
    setMinimumWidth(400);

    m_modeCombo = new QComboBox(this);
    m_modeCombo->addItem(Lang::tr("Вихідні"), DayOff);
    m_modeCombo->addItem(Lang::tr("Навчальні весь семестр"), EveryWeek);
    m_modeCombo->addItem(Lang::tr("Навчальні в певний період"), Period);

    const auto dateEdit = [this] {
        auto *edit = new QDateEdit(this);
        edit->setCalendarPopup(true);
        edit->calendarWidget()->setMinimumSize(300, 240);
        edit->setDisplayFormat("dd.MM.yyyy");
        return edit;
    };
    m_fromEdit = dateEdit();
    m_toEdit = dateEdit();

    m_infoLabel = new QLabel(this);
    m_infoLabel->setWordWrap(true);
    m_infoLabel->setMinimumHeight(2 * fontMetrics().lineSpacing());  // вікно не змінює висоти разом із текстом

    m_saveBtn = new QPushButton(Lang::tr("Зберегти"), this);
    ThemeManager::setRole(m_saveBtn, "primary");
    auto *cancelBtn = new QPushButton(Lang::tr("Скасувати"), this);

    auto *form = new QFormLayout();
    form->addRow(Lang::tr("Суботи:"), m_modeCombo);
    form->addRow(Lang::tr("Від:"), m_fromEdit);
    form->addRow(Lang::tr("До:"), m_toEdit);

    auto *buttons = new QHBoxLayout();
    buttons->addStretch(1);
    buttons->addWidget(m_saveBtn);
    buttons->addWidget(cancelBtn);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(m_infoLabel);
    layout->addLayout(buttons);

    auto &db = DatabaseManager::instance();
    const bool enabled = db.studyDays() == MaxWeekDays;
    const SaturdayPeriod period = db.saturdayPeriod();
    const QDate start = WeekCycle::semesterStart(), end = WeekCycle::lastDay(start, db.studyBreaks());
    m_modeCombo->setCurrentIndex(m_modeCombo->findData(!enabled ? DayOff : period.isLimited() ? Period : EveryWeek));
    m_fromEdit->setDate(period.isLimited() ? period.from : start);
    m_toEdit->setDate(period.isLimited() ? period.to : end);

    connect(m_modeCombo, &QComboBox::currentIndexChanged, this, &SaturdayDialog::updateState);
    connect(m_fromEdit, &QDateEdit::dateChanged, this, &SaturdayDialog::updateState);
    connect(m_toEdit, &QDateEdit::dateChanged, this, &SaturdayDialog::updateState);
    connect(m_saveBtn, &QPushButton::clicked, this, &SaturdayDialog::onSaveClicked);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    updateState();
}

void SaturdayDialog::updateState() {
    m_fromEdit->setEnabled(mode() == Period);
    m_toEdit->setEnabled(mode() == Period);

    QString error, info;
    if (mode() == DayOff) {
        info = Lang::tr("Розклад показує п'ять днів, з понеділка до п'ятниці.");
    } else if (mode() == EveryWeek) {
        info = Lang::tr("Пари в суботу проходять щотижня.");
    } else {
        const SaturdayPeriod period{m_fromEdit->date(), m_toEdit->date()};
        const auto saturdays = period.saturdays();
        if (period.from > period.to) {
            error = Lang::tr("Кінець періоду раніше за початок.");
        } else if (saturdays.isEmpty()) {
            error = Lang::tr("Між цими датами немає жодної суботи.");
        } else {
            info = Lang::tr("Субот у періоді: %1. Перша %2, остання %3.").arg(saturdays.size())
                       .arg(saturdays.first().toString("dd.MM.yyyy"), saturdays.last().toString("dd.MM.yyyy"));
        }
    }
    ThemeManager::setRole(m_infoLabel, error.isEmpty() ? "secondary" : "error");
    m_infoLabel->setText(error.isEmpty() ? info : error);
    m_saveBtn->setEnabled(error.isEmpty());
}

void SaturdayDialog::onSaveClicked() {
    auto &db = DatabaseManager::instance();
    const int lessons = mode() == DayOff ? db.countLessonsOnDay(MaxWeekDays) : 0;
    if (lessons > 0) {
        Messages::information(this, Lang::tr("Навчальні суботи"),
                              Lang::tr("У суботу вже є пари: %1. Щоб прибрати цей день, спершу перенесіть або видаліть їх. "
                                      "Якщо суботи навчальні лише частину семестру, вкажіть період.").arg(lessons));
        return;
    }
    const SaturdayPeriod period = mode() == Period ? SaturdayPeriod{m_fromEdit->date(), m_toEdit->date()} : SaturdayPeriod();
    if (lessons < 0 || !db.saveSaturday(mode() != DayOff, period)) {
        Messages::critical(this, Lang::tr("Помилка"), Lang::tr("Не вдалося змінити налаштування в базі даних."));
        return;
    }
    accept();
}
