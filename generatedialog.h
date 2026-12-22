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

// Складає розклад за навчальним планом, показує результат і записує його в базу лише за командою.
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

private:
    bool loadInput();
    void setRunning(bool running);
    void showResult();
    QString windowsSummary() const;

    GeneratorInput m_input;
    GeneratorResult m_result;  // показаний у вікні
    GeneratorResult m_next;    // його заповнює потік складання; вікно читає лише після завершення потоку
    std::unique_ptr<ScheduleGenerator> m_generator;
    std::unique_ptr<QThread> m_thread;
    QTimer m_timer;
    quint32 m_seed = 0;

    QCheckBox *m_rebuildCheck;
    QCheckBox *m_wishesCheck;
    QSpinBox *m_dayLimitSpin;
    QPushButton *m_startBtn;
    QPushButton *m_stopBtn;
    QProgressBar *m_progress;
    QLabel *m_summaryLabel;
    QTableWidget *m_unplacedTable;
    NameCombo *m_groupCombo;
    ScheduleGrid *m_grid;
    QPushButton *m_writeBtn;
};

#endif // GENERATEDIALOG_H
