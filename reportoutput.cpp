#include "reportoutput.h"
#include "language.h"
#include "filedialogs.h"
#include "lineicon.h"
#include "messages.h"
#include "tablefile.h"
#include <QHBoxLayout>
#include <QPrintPreviewDialog>
#include <QPrinter>
#include <QPushButton>

void ReportOutput::preview(QWidget *parent, const QStringList &pages, qreal minScale, qreal maxScale) {
    QPrinter printer(QPrinter::HighResolution);
    printer.setPageOrientation(QPageLayout::Landscape);
    printer.setPageMargins(QMarginsF(10, 10, 10, 10), QPageLayout::Millimeter);

    QPrintPreviewDialog dialog(&printer, parent);
    dialog.resize(1000, 700);
    QObject::connect(&dialog, &QPrintPreviewDialog::paintRequested, &dialog, [&pages, minScale, maxScale](QPrinter *p) {
        ScheduleHtml::print(pages, p, minScale, maxScale);
    });
    dialog.exec();
}

void ReportOutput::print(QWidget *parent, const Report &report) {
    preview(parent, {report.html()}, report.minScale(), 1);
}

void ReportOutput::save(QWidget *parent, const Report &report) {
    const QString path = FileDialogs::saveFileAs(parent, report.title, TableFile::safeFileName(report.fileName) + ".pdf",
                                                 "PDF (*.pdf);;Excel (*.xlsx);;CSV (*.csv)");
    if (path.isEmpty()) return;

    QString error;
    if (report.save(path, error)) Messages::information(parent, Lang::tr("Експорт"), Lang::tr("Файл успішно збережено."));
    else Messages::critical(parent, Lang::tr("Помилка"), Lang::tr("Не вдалося зберегти файл: ") + error);
}

ReportButtons::ReportButtons(const std::function<Report()> &report, QWidget *parent) : QWidget(parent) {
    auto *printBtn = new QPushButton(LineIcon::get("printer"), Lang::tr("Друк..."), this);
    auto *saveBtn = new QPushButton(LineIcon::get("export"), Lang::tr("Зберегти..."), this);
    printBtn->setAutoDefault(false);
    saveBtn->setAutoDefault(false);
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(printBtn);
    layout->addWidget(saveBtn);
    connect(printBtn, &QPushButton::clicked, this, [this, report] { ReportOutput::print(window(), report()); });
    connect(saveBtn, &QPushButton::clicked, this, [this, report] { ReportOutput::save(window(), report()); });
}
