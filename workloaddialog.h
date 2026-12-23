#ifndef WORKLOADDIALOG_H
#define WORKLOADDIALOG_H

#include <QDialog>
#include <QComboBox>
#include <QDateEdit>
#include <QLabel>
#include <QTableWidget>
#include <QPushButton>
#include <QWidget>
#include "databasemanager.h"
#include "reportoutput.h"
#include "scheduleanalysis.h"
#include "studycalendar.h"

class BarChartWidget : public QWidget {
    Q_OBJECT

public:
    explicit BarChartWidget(QWidget *parent = nullptr);
    void setData(const QString &title, const QStringList &labels, const QList<double> &values,
                 const QString &suffix = QString(), double fixedMax = 0);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QString m_title;
    QString m_suffix;
    QStringList m_labels;
    QList<double> m_values;
    double m_fixedMax = 0;
};

class WorkloadDialog : public QDialog {
    Q_OBJECT

public:
    explicit WorkloadDialog(QWidget *parent = nullptr);

private slots:
    void reload();
    void updateChart();
    void onShowScheduleClicked();

private:
    struct Row {
        int teacherId = 0;
        QString name;
        QString department;
        // Три числові стовпці таблиці: за розкладом це пари, години й вікна на тиждень, за період - проведені пари,
        // проведені години й години за розкладом.
        double values[3] = {0, 0, 0};
    };
    static constexpr int ActualPeriod = -1;

    bool isActual() const { return m_weekCombo->currentData().toInt() == ActualPeriod; }
    QStringList headers() const;
    QString periodText() const;
    void fillMetrics();

    QComboBox *m_weekCombo;
    QComboBox *m_metricCombo;
    QDateEdit *m_fromEdit;
    QDateEdit *m_toEdit;
    QWidget *m_periodPanel;
    Report report() const;

    QLabel *m_infoLabel;
    ReportButtons *m_reportButtons;
    QTableWidget *m_tableWidget;
    BarChartWidget *m_chart;
    QList<Row> m_rows;
};

#endif // WORKLOADDIALOG_H
