#ifndef SATURDAYDIALOG_H
#define SATURDAYDIALOG_H

#include <QComboBox>
#include <QDateEdit>
#include <QDialog>
#include <QLabel>
#include <QPushButton>
#include "databasemanager.h"

// Чи навчальна субота і, якщо не весь семестр, з якої до якої дати.
class SaturdayDialog : public QDialog {
    Q_OBJECT

public:
    explicit SaturdayDialog(QWidget *parent = nullptr);

private slots:
    void updateState();
    void onSaveClicked();

private:
    enum Mode { DayOff, EveryWeek, Period };

    Mode mode() const { return static_cast<Mode>(m_modeCombo->currentData().toInt()); }

    QComboBox *m_modeCombo;
    QDateEdit *m_fromEdit;
    QDateEdit *m_toEdit;
    QLabel *m_infoLabel;
    QPushButton *m_saveBtn;
};

#endif // SATURDAYDIALOG_H
