#ifndef GENERATEDIALOG_H
#define GENERATEDIALOG_H

#include <QCheckBox>
#include <QDialog>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QThread>
#include <QTimer>
#include <memory>
#include "namecombo.h"
#include "schedulegenerator.h"
#include "schedulegrid.h"

// Складає розклад за навчальним планом, показує й порівнює варіанти та записує вибраний у базу лише за командою.
class GenerateDialog : public QDialog {
    Q_OBJECT

public:
    explicit GenerateDialog(QWidget *parent = nullptr);
    ~GenerateDialog() override;

private slots:
    void onStartClicked();
    void onFinished();
    void onWriteClicked();
    void showGroup();
    void showVariant();

private:
    struct Variant {
        GeneratorInput input;
        GeneratorResult result;
    };

    bool loadInput(GeneratorInput &input) const;
    void addVariantRow(const Variant &variant);
    void setRunning(bool running);
    void showResult();

    Variant m_shown;           // показаний у вікні
    Variant m_next;            // його результат заповнює потік складання; вікно читає лише після завершення потоку
    QList<Variant> m_variants;
    std::unique_ptr<ScheduleGenerator> m_generator;
    std::unique_ptr<QThread> m_thread;
    QTimer m_timer;
    quint32 m_seed = 0;

    QCheckBox *m_rebuildCheck;
    QSpinBox *m_dayLimitSpin;
    QSpinBox *m_teacherLimitSpin;
    QPushButton *m_startBtn;
    QPushButton *m_stopBtn;
    QProgressBar *m_progress;
    QLabel *m_summaryLabel;
    QTableWidget *m_variantsTable;
    QTableWidget *m_unplacedTable;
    NameCombo *m_groupCombo;
    ScheduleGrid *m_grid;
    QPushButton *m_writeBtn;
};

#endif // GENERATEDIALOG_H
