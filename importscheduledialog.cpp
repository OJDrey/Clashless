#include "importscheduledialog.h"
#include "language.h"
#include "theme.h"
#include "lineicon.h"
#include "filedialogs.h"
#include "tablefile.h"
#include "scheduleanalysis.h"
#include "schedulefilter.h"
#include "themepalette.h"
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QHeaderView>
#include "messages.h"

ImportScheduleDialog::ImportScheduleDialog(QWidget *parent) : QDialog(parent) {
    setWindowTitle(Lang::tr("Імпорт розкладу з Excel / CSV"));
    resize(1160, 600);

    m_fileLabel = new QLabel(Lang::tr("Файл не вибрано. Використовуйте файл, експортований цією програмою (аркуш «Дані»)."), this);
    m_fileLabel->setTextFormat(Qt::PlainText);
    m_fileLabel->setWordWrap(true);
    m_summaryLabel = new QLabel(this);
    ThemeManager::setRole(m_summaryLabel, "strong");
    m_summaryLabel->setWordWrap(true);

    m_chooseBtn = new QPushButton(LineIcon::get("folder"), Lang::tr("Вибрати файл..."), this);
    m_importBtn = new QPushButton(LineIcon::get("import", QPalette::HighlightedText), Lang::tr("Імпортувати"), this);
    ThemeManager::setRole(m_importBtn, "primary");
    m_importBtn->setEnabled(false);
    m_cancelBtn = new QPushButton(Lang::tr("Скасувати"), this);

    m_replaceCheck = new QCheckBox(Lang::tr("Замінити розклад груп, що є у файлі (старі пари цих груп буде видалено)"), this);
    m_createCheck = new QCheckBox(Lang::tr("Створювати відсутні групи, предмети, викладачів та аудиторії"), this);
    m_createCheck->setChecked(true);

    const QStringList headers = {Lang::tr("Рядок"), Lang::tr("Група"), Lang::tr("День"), Lang::tr("Пара"), Lang::tr("Тиждень"), Lang::tr("Предмет"), Lang::tr("Викладач"), Lang::tr("Аудиторія"), Lang::tr("Підгрупа"), Lang::tr("Тип заняття"), Lang::tr("Статус")};
    m_tableWidget = new QTableWidget(0, headers.size(), this);
    m_tableWidget->setHorizontalHeaderLabels(headers);
    m_tableWidget->setColumnHidden(9, !DatabaseManager::instance().usesLessonTypes());
    m_tableWidget->verticalHeader()->hide();
    m_tableWidget->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_tableWidget->horizontalHeader()->setStretchLastSection(true);
    m_tableWidget->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_tableWidget->setSelectionBehavior(QAbstractItemView::SelectRows);

    auto *topLayout = new QHBoxLayout();
    topLayout->addWidget(m_chooseBtn);
    topLayout->addWidget(m_fileLabel, 1);

    auto *bottomLayout = new QHBoxLayout();
    bottomLayout->addWidget(m_summaryLabel, 1);
    bottomLayout->addWidget(m_importBtn);
    bottomLayout->addWidget(m_cancelBtn);

    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->addLayout(topLayout);
    mainLayout->addWidget(m_replaceCheck);
    mainLayout->addWidget(m_createCheck);
    mainLayout->addWidget(m_tableWidget);
    mainLayout->addLayout(bottomLayout);

    connect(m_chooseBtn, &QPushButton::clicked, this, &ImportScheduleDialog::onChooseFile);
    connect(m_importBtn, &QPushButton::clicked, this, &ImportScheduleDialog::onImportClicked);
    connect(m_cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_createCheck, &QCheckBox::toggled, this, &ImportScheduleDialog::refreshPreview);
    connect(m_replaceCheck, &QCheckBox::toggled, this, &ImportScheduleDialog::refreshPreview);
}

void ImportScheduleDialog::onChooseFile() {
    const QString path = FileDialogs::openFile(this, Lang::tr("Імпорт розкладу"), Lang::tr("Таблиці (*.xlsx *.csv);;Excel (*.xlsx);;CSV (*.csv)"));
    if (path.isEmpty()) return;

    QString error;
    const auto rows = TableFile::readSheet(path, "Дані", error);
    if (rows.isEmpty()) {
        Messages::warning(this, Lang::tr("Імпорт"), error.isEmpty() ? Lang::tr("Файл порожній.") : error);
        return;
    }

    m_fileLabel->setText(path);
    m_rows = ScheduleImporter::parse(rows);
    refreshPreview();
}

void ImportScheduleDialog::refreshPreview() {
    auto &db = DatabaseManager::instance();
    db.clearReadError();
    ScheduleImporter::resolveReferences(m_rows);
    if (!db.readError().isEmpty()) {
        m_tableWidget->setRowCount(0);
        m_summaryLabel->setText(Messages::readFailure(db.readError()));
        m_importBtn->setEnabled(false);
        return;
    }

    const bool create = m_createCheck->isChecked();
    int ready = 0;
    int broken = 0;

    m_tableWidget->setRowCount(m_rows.size());
    for (int i = 0; i < m_rows.size(); ++i) {
        const ImportRow &row = m_rows[i];

        QString status;
        QString icon = "check";
        bool ok = true;
        if (!row.error.isEmpty()) {
            status = row.error;
            icon = "cross";
            ok = false;
        } else if (!row.missing.isEmpty()) {
            if (create) {
                status = Lang::tr("Буде створено: ") + row.missing.join(", ");
                icon = "plus";
            } else {
                status = Lang::tr("Немає в довідниках: ") + row.missing.join(", ");
                icon = "cross";
                ok = false;
            }
        } else {
            status = Lang::tr("Готово");
        }

        ok ? ++ready : ++broken;

        // Короткі тиждень і підгрупа, щоб статус рядка лишався на екрані.
        const QString subgroup = row.record.subgroup > 0 ? QString::number(row.record.subgroup) : QString();
        const QStringList cells = {
            QString::number(row.sourceRow), row.groupName, scheduleDayNames().value(row.record.dayOfWeek - 1),
            QString::number(row.record.pairNumber), weekTypeName(row.record.weekType).section(" (", 0, 0),
            row.subjectName, row.teacherName, row.roomName, subgroup, typeName(row.record.lessonType), status
        };
        const QColor statusColor = ok ? ThemePalette::successColor(palette()) : ThemePalette::errorColor(palette());
        for (int c = 0; c < cells.size(); ++c) {
            auto *item = new QTableWidgetItem(cells[c]);
            if (!ok) item->setForeground(ThemePalette::errorColor(palette()));
            if (c == cells.size() - 1) {
                item->setIcon(LineIcon::colored(icon, statusColor));
                // Довгий статус може не вміститися. Назви з файлу екрановано, щоб вони не стали розміткою.
                item->setToolTip("<p>" + status.toHtmlEscaped() + "</p>");
            }
            m_tableWidget->setItem(i, c, item);
        }
    }

    // Заміна виконується повністю або не виконується, тож із хибними рядками її точно буде скасовано.
    const bool blocked = m_replaceCheck->isChecked() && broken > 0;
    QString summary = Lang::tr("Рядків: %1 | готово до імпорту: %2 | з помилками: %3").arg(m_rows.size()).arg(ready).arg(broken);
    if (blocked) summary += QString(kNewLine) + Lang::tr("Щоб замінити розклад, спочатку виправте рядки з помилками.");
    const QString cycle = cycleChange();
    if (!cycle.isEmpty()) summary += kNewLine + cycle;
    m_summaryLabel->setText(summary);
    m_importBtn->setEnabled(ready > 0 && !blocked);
}

QString ImportScheduleDialog::cycleChange() const {
    const auto before = DatabaseManager::instance().getAllScheduleRecords();
    auto after = before;
    for (const auto &row : m_rows) {
        if (!row.error.isEmpty() || (!row.missing.isEmpty() && !m_createCheck->isChecked())) continue;
        if (m_replaceCheck->isChecked()) after.removeIf([&row](const ScheduleRecord &r) { return r.id > 0 && r.groupId == row.record.groupId; });
        after.append(row.record);
    }
    return ScheduleAnalyzer::cycleChange(before, after);
}

void ImportScheduleDialog::onImportClicked() {
    if (m_replaceCheck->isChecked()) {
        const auto answer = Messages::warning(this, Lang::tr("Підтвердження"),
                                                 Lang::tr("Поточний розклад груп, що є у файлі, буде видалено і замінено даними з файлу. Продовжити?"),
                                                 QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (answer != QMessageBox::Yes) return;
    }

    ImportOptions options;
    options.replaceGroups = m_replaceCheck->isChecked();
    options.createMissing = m_createCheck->isChecked();
    const UndoStep step(Lang::tr("імпорт розкладу"));
    const ImportReport report = ScheduleImporter::run(m_rows, options);

    QString text = Lang::tr("Імпортовано пар: %1 з %2.").arg(report.imported).arg(report.total);
    if (!report.failure.isEmpty()) {
        text = Lang::tr("Імпорт скасовано через збій бази даних. Поточний розклад не змінено.");
    } else if (report.cancelled) {
        text = Lang::tr("Імпорт скасовано, бо не всі рядки вдалося додати. Поточний розклад не змінено.");
    }
    if (!report.errors.isEmpty()) {
        text += QString(kNewLine) + kNewLine + (report.cancelled ? Lang::tr("Проблеми:") : Lang::tr("Пропущено:")) + kNewLine + report.errors.mid(0, 10).join(kNewLine);
        if (report.errors.size() > 10) text += QString(kNewLine) + Lang::tr("... та ще %1").arg(report.errors.size() - 10);
    }

    Messages::information(this, Lang::tr("Результат імпорту"), text);
    if (report.imported > 0) accept();
}
