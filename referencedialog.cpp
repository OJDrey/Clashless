#include "referencedialog.h"
#include "language.h"
#include "namelookup.h"
#include "theme.h"
#include "lineicon.h"
#include "filedialogs.h"
#include "tablefile.h"
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QComboBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QDialogButtonBox>
#include <QLineEdit>
#include <QSpinBox>
#include <QColorDialog>
#include "messages.h"

ReferenceDialog::ReferenceDialog(const ReferenceConfig &config, QWidget *parent)
    : QDialog(parent), m_config(config)
{
    setWindowTitle(m_config.title);
    resize(620, 420);

    QStringList headers;
    for (const auto &field : m_config.fields) {
        headers << field.label;
    }

    m_tableWidget = new QTableWidget(0, headers.size(), this);
    m_tableWidget->setHorizontalHeaderLabels(headers);
    m_tableWidget->verticalHeader()->hide();
    m_tableWidget->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_tableWidget->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_tableWidget->setSelectionMode(QAbstractItemView::SingleSelection);
    m_tableWidget->setEditTriggers(QAbstractItemView::NoEditTriggers);

    m_addBtn = new QPushButton(LineIcon::get("plus", QPalette::HighlightedText), Lang::tr("Додати"), this);
    ThemeManager::setRole(m_addBtn, "primary");
    m_editBtn = new QPushButton(LineIcon::get("pencil"), Lang::tr("Редагувати"), this);
    m_deleteBtn = new QPushButton(LineIcon::get("trash"), Lang::tr("Видалити"), this);
    m_closeBtn = new QPushButton(Lang::tr("Закрити"), this);

    auto *topBtnLayout = new QHBoxLayout();
    topBtnLayout->addWidget(m_addBtn);
    topBtnLayout->addWidget(m_editBtn);
    topBtnLayout->addWidget(m_deleteBtn);
    if (m_config.extra) {
        auto *extraBtn = new QPushButton(LineIcon::get(m_config.extraIcon), m_config.extraText, this);
        topBtnLayout->addWidget(extraBtn);
        connect(extraBtn, &QPushButton::clicked, this, &ReferenceDialog::onExtraClicked);
    }
    topBtnLayout->addStretch(1);

    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->addLayout(topBtnLayout);
    m_importBtn = new QPushButton(LineIcon::get("import"), Lang::tr("Імпорт (Excel/CSV)"), this);
    m_exportBtn = new QPushButton(LineIcon::get("export"), Lang::tr("Експорт (Excel/CSV)"), this);
    auto *csvLayout = new QHBoxLayout();
    csvLayout->addWidget(m_importBtn);
    csvLayout->addWidget(m_exportBtn);
    csvLayout->addStretch(1);
    csvLayout->addWidget(m_closeBtn);

    mainLayout->addWidget(m_tableWidget);
    mainLayout->addLayout(csvLayout);

    connect(m_addBtn, &QPushButton::clicked, this, &ReferenceDialog::onAddClicked);
    connect(m_editBtn, &QPushButton::clicked, this, &ReferenceDialog::onEditClicked);
    connect(m_deleteBtn, &QPushButton::clicked, this, &ReferenceDialog::onDeleteClicked);
    connect(m_tableWidget, &QTableWidget::cellDoubleClicked, this, &ReferenceDialog::onEditClicked);
    connect(m_importBtn, &QPushButton::clicked, this, &ReferenceDialog::onImportClicked);
    connect(m_exportBtn, &QPushButton::clicked, this, &ReferenceDialog::onExportClicked);
    connect(m_closeBtn, &QPushButton::clicked, this, &QDialog::accept);

    reload();
}

void ReferenceDialog::reload() {
    auto &db = DatabaseManager::instance();
    db.clearReadError();
    const auto rows = m_config.load();
    if (!db.readError().isEmpty()) {
        // Поки вікно ще не показано, про збій повідомляє той, хто його відкриває.
        if (isVisible()) Messages::critical(this, Lang::tr("Помилка"), Messages::readFailure(db.readError()));
        return;
    }

    m_tableWidget->setRowCount(0);
    m_tableWidget->setRowCount(rows.size());

    for (int r = 0; r < rows.size(); ++r) {
        for (int c = 0; c < m_config.fields.size(); ++c) {
            auto *item = new QTableWidgetItem(rows[r].values.value(c));
            const auto type = m_config.fields[c].type;

            if (type == ReferenceField::Number) {
                item->setTextAlignment(Qt::AlignCenter);
            } else if (type == ReferenceField::Color) {
                const QColor color(item->text());
                if (color.isValid()) item->setIcon(ThemeManager::colorDot(color));
            }

            if (c == 0) item->setData(Qt::UserRole, rows[r].id);
            m_tableWidget->setItem(r, c, item);
        }
    }
}

int ReferenceDialog::currentId() const {
    const auto *item = m_tableWidget->item(m_tableWidget->currentRow(), 0);
    return item ? item->data(Qt::UserRole).toInt() : 0;
}

QStringList ReferenceDialog::currentValues() const {
    QStringList values;
    const int row = m_tableWidget->currentRow();
    for (int c = 0; c < m_tableWidget->columnCount(); ++c) {
        const auto *item = m_tableWidget->item(row, c);
        values << (item ? item->text() : QString());
    }
    return values;
}

bool ReferenceDialog::runEditor(int id, const QStringList &initial) {
    QDialog dlg(this);
    dlg.setWindowTitle(id > 0 ? Lang::tr("Редагування запису") : Lang::tr("Додавання запису"));
    dlg.setMinimumWidth(380);

    auto *form = new QFormLayout();
    QList<std::function<QString()>> getters;

    for (int i = 0; i < m_config.fields.size(); ++i) {
        const auto &field = m_config.fields[i];
        const QString value = initial.value(i);

        if (field.type == ReferenceField::Number) {
            auto *spin = new QSpinBox(&dlg);
            spin->setRange(field.minimum, 500);
            if (field.minimum == 0) spin->setSpecialValueText(Lang::tr("не вказано"));
            spin->setValue(value.toInt() > 0 ? value.toInt() : field.minimum == 0 ? 0 : 30);
            form->addRow(field.label + ":", spin);
            getters.append([spin] { return QString::number(spin->value()); });
        } else if (field.type == ReferenceField::Color) {
            auto *button = new QPushButton(&dlg);
            button->setProperty("color", QColor(value).isValid() ? value : QString("#4CAF50"));

            auto applyColor = [button] {
                const QString hex = button->property("color").toString();
                button->setText(hex);
                button->setIcon(ThemeManager::colorDot(QColor(hex)));
            };
            applyColor();

            connect(button, &QPushButton::clicked, &dlg, [button, applyColor, &dlg] {
                const QColor chosen = QColorDialog::getColor(QColor(button->property("color").toString()), &dlg);
                if (chosen.isValid()) {
                    button->setProperty("color", chosen.name());
                    applyColor();
                }
            });

            form->addRow(field.label + ":", button);
            getters.append([button] { return button->property("color").toString(); });
        } else if (field.type == ReferenceField::Choice) {
            auto *combo = new QComboBox(&dlg);
            combo->addItem(Lang::tr("Не вказано"));
            combo->addItems(field.choices);
            combo->setCurrentIndex(static_cast<int>(field.choices.indexOf(value)) + 1);
            form->addRow(field.label + ":", combo);
            getters.append([combo] { return combo->currentIndex() > 0 ? combo->currentText() : QString(); });
        } else {
            auto *edit = new QLineEdit(value, &dlg);
            form->addRow(field.label + ":", edit);
            getters.append([edit] { return edit->text(); });
        }
    }

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    buttons->button(QDialogButtonBox::Ok)->setText(Lang::tr("Зберегти"));
    buttons->button(QDialogButtonBox::Cancel)->setText(Lang::tr("Скасувати"));

    auto *layout = new QVBoxLayout(&dlg);
    layout->addLayout(form);
    layout->addWidget(buttons);

    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, [&] {
        QStringList values;
        for (const auto &getter : getters) {
            values << getter();
        }

        QString error;
        const UndoStep step(QString(id > 0 ? Lang::tr("зміна «%1»") : Lang::tr("додавання «%1»")).arg(values.first().trimmed()));
        if (m_config.save(id, values, error)) {
            dlg.accept();
        } else {
            Messages::critical(&dlg, Lang::tr("Помилка"), error);
        }
    });

    return dlg.exec() == QDialog::Accepted;
}

void ReferenceDialog::onAddClicked() {
    if (runEditor(0, QStringList())) {
        reload();
    }
}

void ReferenceDialog::onEditClicked() {
    const int id = currentId();
    if (id <= 0) {
        Messages::information(this, Lang::tr("Інформація"), Lang::tr("Оберіть запис для редагування."));
        return;
    }

    if (runEditor(id, currentValues())) {
        reload();
    }
}

void ReferenceDialog::onDeleteClicked() {
    const int id = currentId();
    if (id <= 0) {
        Messages::information(this, Lang::tr("Інформація"), Lang::tr("Оберіть запис для видалення."));
        return;
    }

    const QString name = m_tableWidget->item(m_tableWidget->currentRow(), 0)->text();
    const int lessons = m_config.usage ? m_config.usage(id) : 0;

    QString question = Lang::tr("Видалити запис «%1»?").arg(name);
    if (lessons > 0) {
        question += kNewLine + Lang::tr("Разом з ним буде видалено занять у розкладі: %1.").arg(lessons);
    } else if (lessons < 0) {
        question += QString(kNewLine) + Lang::tr("Не вдалося перевірити розклад: разом із записом можуть зникнути його заняття.");
    }
    const int planRows = m_config.planUsage ? m_config.planUsage(id) : 0;
    if (planRows > 0) question += kNewLine + Lang::tr("Зміниться й навчальний план, рядків: %1.").arg(planRows);
    const int substitutions = m_config.substitutionUsage ? m_config.substitutionUsage(id) : 0;
    if (substitutions > 0) question += kNewLine + Lang::tr("Зникнуть і заміни викладачів: %1.").arg(substitutions);
    const int changes = m_config.changeUsage ? m_config.changeUsage(id) : 0;
    if (changes > 0) question += kNewLine + Lang::tr("Зникнуть і разові зміни пар: %1.").arg(changes);

    if (Messages::question(this, Lang::tr("Підтвердження"), question, QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes) {
        return;
    }

    QString error;
    const UndoStep step(Lang::tr("видалення «%1»").arg(name));
    if (m_config.remove(id, error)) {
        reload();
    } else {
        Messages::critical(this, Lang::tr("Помилка"), error);
    }
}

void ReferenceDialog::onExtraClicked() {
    const int id = currentId();
    if (id <= 0) {
        Messages::information(this, Lang::tr("Інформація"), Lang::tr("Спершу оберіть запис у таблиці."));
        return;
    }
    m_config.extra(id, currentValues().value(0), this);
}

void ReferenceDialog::onImportClicked() {
    const QString path = FileDialogs::openFile(this, Lang::tr("Імпорт довідника"), Lang::tr("Таблиці (*.xlsx *.csv *.txt);;Excel (*.xlsx);;CSV (*.csv *.txt)"));
    if (path.isEmpty()) return;

    QString error;
    auto rows = TableFile::read(path, error);
    rows.removeIf([](const QStringList &row) { return row.isEmpty(); });
    if (rows.isEmpty()) {
        Messages::warning(this, Lang::tr("Імпорт"), error.isEmpty() ? Lang::tr("Файл порожній.") : error);
        return;
    }

    // Заголовок міг бути збережений іншою мовою інтерфейсу.
    const char *titles[] = {"Назва групи", "Назва предмета", "ПІБ викладача", "Номер аудиторії"};
    const QString title = rows.first().value(0);
    QStringList header;
    if (std::any_of(std::begin(titles), std::end(titles), [&title](const char *source) { return NameLookup::isLabel(title, source); })) {
        header = rows.takeFirst();
    }

    const int columns = m_config.fields.size();
    int imported = 0;
    QStringList problems;

    // Одна транзакція на весь файл: інакше кожен рядок окремо записується на диск.
    auto &db = DatabaseManager::instance();
    const UndoStep step(Lang::tr("імпорт довідника"));
    if (!db.beginTransaction()) {
        Messages::critical(this, Lang::tr("Імпорт"), Lang::tr("Не вдалося почати запис у базу даних."));
        return;
    }

    for (const auto &row : rows) {
        QStringList values = row.mid(0, columns);
        while (values.size() < columns) {
            values << QString();
        }
        for (int c = 0; c < columns; ++c) {
            if (m_config.fields[c].source) values[c] = row.value(NameLookup::columnOf(header, m_config.fields[c].source, 1));
        }

        QString rowError;
        if (m_config.save(0, values, rowError)) {
            ++imported;
        } else {
            if (!db.transactionActive()) {
                Messages::critical(this, Lang::tr("Імпорт"), Lang::tr("Збій запису в базу даних. Довідник не змінено.") + QString(kNewLine) + rowError);
                return;
            }
            if (problems.size() < 5) problems << Lang::tr("«%1»: %2").arg(values.first(), rowError);
        }
    }

    if (!db.commitTransaction()) {
        db.rollbackTransaction();
        Messages::critical(this, Lang::tr("Імпорт"), Lang::tr("Не вдалося зберегти зміни. Довідник не змінено."));
        return;
    }

    QString report = Lang::tr("Імпортовано записів: %1").arg(imported);
    const int skipped = rows.size() - imported;
    if (skipped > 0) {
        report += kNewLine + Lang::tr("Пропущено: %1").arg(skipped) + kNewLine + problems.join(kNewLine);
    }

    Messages::information(this, Lang::tr("Імпорт"), report);
    reload();
}

void ReferenceDialog::onExportClicked() {
    QString selectedFilter;
    QString path = FileDialogs::saveFile(this, Lang::tr("Експорт довідника"), m_config.title + ".xlsx", "Excel (*.xlsx);;CSV (*.csv)", &selectedFilter);
    if (path.isEmpty()) return;
    if (!TableFile::hasKnownSuffix(path)) path += selectedFilter.contains("csv") ? ".csv" : ".xlsx";

    QStringList header;
    for (const auto &field : m_config.fields) {
        header << field.label;
    }

    QList<QStringList> rows;
    rows.append(header);
    auto &db = DatabaseManager::instance();
    db.clearReadError();
    for (const auto &row : m_config.load()) {
        rows.append(row.values);
    }
    if (!db.readError().isEmpty()) {
        Messages::critical(this, Lang::tr("Помилка"), Messages::readFailure(db.readError()));
        return;
    }

    QString error;
    if (TableFile::write(path, rows, error)) {
        Messages::information(this, Lang::tr("Експорт"), Lang::tr("Дані успішно збережено."));
    } else {
        Messages::critical(this, Lang::tr("Помилка"), Lang::tr("Не вдалося зберегти файл: ") + error);
    }
}
