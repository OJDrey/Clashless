#ifndef CONFLICTREPORTDIALOG_H
#define CONFLICTREPORTDIALOG_H

#include <QDialog>
#include <QLabel>
#include <QTableWidget>
#include "reportoutput.h"
#include "scheduleanalysis.h"

class ConflictReportDialog : public QDialog {
    Q_OBJECT

public:
    explicit ConflictReportDialog(QWidget *parent = nullptr);

signals:
    void groupRequested(int groupId);

private slots:
    void runCheck();
    void onRowActivated(int row);

private:
    Report report() const;

    QLabel *m_summaryLabel;
    ReportButtons *m_reportButtons;
    QTableWidget *m_tableWidget;
    QList<ScheduleAnalyzer::Conflict> m_conflicts;
};

#endif // CONFLICTREPORTDIALOG_H
