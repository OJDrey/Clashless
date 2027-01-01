#include "schedulesitedialog.h"
#include "language.h"
#include "filedialogs.h"
#include "messages.h"
#include "tablefile.h"
#include "theme.h"
#include <QDesktopServices>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QSignalBlocker>
#include <QUrl>
#include <QVBoxLayout>

ScheduleSiteDialog::ScheduleSiteDialog(QWidget *parent) : QDialog(parent) {
    setWindowTitle(Lang::tr("Сторінка розкладу для сайту"));
    resize(500, 540);

    auto &db = DatabaseManager::instance();
    db.clearReadError();
    m_calendar = StudyCalendar::load();
    m_records = db.getAllScheduleRecords();
    m_page.bells = db.getBellSchedule();
    m_page.days = db.studyDays();
    m_page.saturdays = db.saturdayPeriod();
    const auto groups = db.getGroups();
    QSet<int> all;
    for (const auto &group : groups) all.insert(group.id);

    m_titleEdit = new QLineEdit(Lang::tr("Розклад занять"), this);
    m_titleEdit->setMaxLength(150);
    m_allCheck = new QCheckBox(Lang::tr("Усі групи"), this);
    m_groupList = new GroupChecklist(this);
    m_groupList->setGroups(groups, all);

    auto *hint = new QLabel(Lang::tr("Програма зберігає один файл .html і нікуди його не надсилає: на сайт його викладаєте ви. "
                            "У файлі є прізвища викладачів. Після змін у розкладі збережіть його знову."), this);
    hint->setWordWrap(true);
    ThemeManager::setRole(hint, "secondary");
    m_infoLabel = new QLabel(this);
    m_infoLabel->setWordWrap(true);

    m_saveBtn = new QPushButton(Lang::tr("Зберегти файл..."), this);
    ThemeManager::setRole(m_saveBtn, "primary");
    auto *cancelBtn = new QPushButton(Lang::tr("Скасувати"), this);

    auto *form = new QFormLayout();
    form->addRow(Lang::tr("Заголовок:"), m_titleEdit);
    auto *buttons = new QHBoxLayout();
    buttons->addWidget(m_infoLabel, 1);
    buttons->addWidget(m_saveBtn);
    buttons->addWidget(cancelBtn);
    auto *layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(m_allCheck);
    layout->addWidget(m_groupList, 1);
    layout->addWidget(hint);
    layout->addLayout(buttons);

    connect(m_titleEdit, &QLineEdit::textChanged, this, &ScheduleSiteDialog::updateState);
    connect(m_groupList, &QListWidget::itemChanged, this, &ScheduleSiteDialog::updateState);
    connect(m_allCheck, &QCheckBox::clicked, this, &ScheduleSiteDialog::checkAll);
    connect(m_saveBtn, &QPushButton::clicked, this, &ScheduleSiteDialog::onSaveClicked);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    updateState();
}

void ScheduleSiteDialog::checkAll(bool checked) {
    {
        const QSignalBlocker blocker(m_groupList);
        for (int i = 0; i < m_groupList->count(); ++i) m_groupList->item(i)->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
    }
    m_groupList->viewport()->update();
    updateState();
}

void ScheduleSiteDialog::updateState() {
    const auto count = m_groupList->checkedGroups().size();
    m_allCheck->setEnabled(m_groupList->count() > 0);
    m_allCheck->setChecked(count > 0 && count == m_groupList->count());

    const QString problem = m_groupList->count() == 0 ? Lang::tr("У довіднику ще немає груп.")
                            : count == 0 ? Lang::tr("Позначте хоча б одну групу.")
                            : m_titleEdit->text().trimmed().isEmpty() ? Lang::tr("Введіть заголовок сторінки.") : "";
    ThemeManager::setRole(m_infoLabel, problem.isEmpty() ? "secondary" : "error");
    m_infoLabel->setText(problem.isEmpty() ? Lang::tr("Груп на сторінці: %1.").arg(count) : problem);
    m_saveBtn->setEnabled(problem.isEmpty());
}

void ScheduleSiteDialog::onSaveClicked() {
    const QString title = m_titleEdit->text().trimmed();
    const QString path = FileDialogs::saveFileAs(this, Lang::tr("Сторінка розкладу для сайту"), TableFile::safeFileName(title) + ".html", Lang::tr("Вебсторінка (*.html)"));
    if (path.isEmpty()) return;

    m_page.title = title;
    m_page.created = QDate::currentDate();
    m_page.groups.clear();
    for (const auto &group : m_groupList->checkedGroups()) {
        ScheduleSite::Group entry{group, {}};
        for (const auto &r : m_records) {
            if (r.groupId == group.id) entry.records << r;
        }
        m_page.groups << entry;
    }

    QString error;
    if (!ScheduleSite::save(path, ScheduleSite::html(m_page, m_calendar), error)) {
        Messages::critical(this, Lang::tr("Помилка"), Lang::tr("Не вдалося зберегти файл: ") + error);
        return;
    }
    if (Messages::question(this, Lang::tr("Сторінка для сайту"), Lang::tr("Сторінку збережено на цьому комп'ютері. Відкрити її в браузері?")) == QMessageBox::Yes) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(path));
    }
    accept();
}
