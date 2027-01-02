#ifndef REFERENCEDIALOG_H
#define REFERENCEDIALOG_H

#include <QDialog>
#include <QTableWidget>
#include <QPushButton>
#include <QStringList>
#include <functional>
#include "databasemanager.h"

struct ReferenceField {
    enum Type { Text, Number, Color, Choice };
    QString label;
    Type type = Text;
    int minimum = 1;  // для чисел; 0 означає, що значення можна не вказувати
    QStringList choices;  // для Choice; значення можна й не вибирати
    const char *source = nullptr;  // для Choice: назва стовпця українською. У файлах, де її немає, у стовпці можуть бути власні нотатки
};

struct ReferenceRow {
    int id = 0;
    QStringList values;
};

struct ReferenceConfig {
    QString title;
    QList<ReferenceField> fields;
    std::function<QList<ReferenceRow>()> load;
    std::function<bool(int, const QStringList &, QString &)> save;
    std::function<bool(int, QString &)> remove;
    std::function<int(int)> usage;
    std::function<int(int)> planUsage;  // скільки рядків навчального плану зачепить видалення
    std::function<int(int)> substitutionUsage;  // скільки замін на певну дату зникне разом із записом
    std::function<int(int)> changeUsage;        // те саме для разових змін пар
    QString extraText;  // додаткова дія з вибраним записом; порожньо, якщо її немає
    QString extraIcon;
    std::function<void(int, const QString &, QWidget *)> extra;
};

class ReferenceDialog : public QDialog {
    Q_OBJECT

public:
    explicit ReferenceDialog(const ReferenceConfig &config, QWidget *parent = nullptr);

private slots:
    void onAddClicked();
    void onEditClicked();
    void onDeleteClicked();
    void onExtraClicked();
    void onImportClicked();
    void onExportClicked();

private:
    void reload();
    int currentId() const;
    QStringList currentValues() const;
    bool runEditor(int id, const QStringList &initial);

    ReferenceConfig m_config;
    QTableWidget *m_tableWidget;
    QPushButton *m_addBtn;
    QPushButton *m_editBtn;
    QPushButton *m_deleteBtn;
    QPushButton *m_importBtn;
    QPushButton *m_exportBtn;
    QPushButton *m_closeBtn;
};

#endif // REFERENCEDIALOG_H
