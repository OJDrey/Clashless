#ifndef TABLEFILE_H
#define TABLEFILE_H

#include <QString>
#include <QStringList>
#include <QList>
#include <QColor>
#include <QBuffer>
#include <QSaveFile>
#include "csvutils.h"
#include "xlsxdocument.h"
#include "xlsxformat.h"
#include "xlsxcellrange.h"
#include "xlsxworksheet.h"

namespace TableFile {

struct Sheet {
    QString name;
    QList<QStringList> rows;
};

inline bool isXlsx(const QString &path) {
    return path.endsWith(".xlsx", Qt::CaseInsensitive);
}

inline bool hasKnownSuffix(const QString &path) {
    return isXlsx(path) || path.endsWith(".csv", Qt::CaseInsensitive);
}

// Випадкова клітинка далеко праворуч розтягує аркуш до 16384 стовпців; нам потрібні лише перші.
inline constexpr int MaxColumns = 20;

inline QString safeFileName(QString name) {
    for (QChar &ch : name) {
        if (ch < QChar(' ') || QString("\\/:*?\"<>|").contains(ch)) ch = QChar('_');
    }
    return name;
}

// Document::saveAs(path) у разі збою лишає обрізаний файл, тому записуємо через QSaveFile.
inline bool saveDocument(const QXlsx::Document &doc, const QString &path, QString &error) {
    QByteArray data;
    QBuffer buffer(&data);
    if (!buffer.open(QIODevice::WriteOnly) || !doc.saveAs(&buffer) || data.isEmpty()) {
        error = "не вдалося сформувати файл Excel.";
        return false;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        error = file.errorString();
        return false;
    }
    return true;
}

// Порожні рядки повертаються порожніми списками, щоб індекс відповідав номеру рядка в Excel.
inline QList<QStringList> readCurrentSheet(QXlsx::Document &doc) {
    const QXlsx::CellRange range = doc.dimension();
    if (!range.isValid()) return {};

    const int lastColumn = qMin(range.lastColumn(), range.firstColumn() + MaxColumns - 1);
    QList<QStringList> rows;
    for (int r = 1; r <= range.lastRow(); ++r) {
        QStringList row;
        bool empty = true;
        for (int c = range.firstColumn(); c <= lastColumn; ++c) {
            const QString value = doc.read(r, c).toString().trimmed();
            if (!value.isEmpty()) empty = false;
            row << value;
        }
        rows.append(empty ? QStringList() : row);
    }
    while (!rows.isEmpty() && rows.last().isEmpty()) rows.removeLast();
    return rows;
}

inline QList<QStringList> read(const QString &path, QString &error) {
    if (!isXlsx(path)) return Csv::read(path, error);

    QXlsx::Document doc(path);
    if (!doc.load()) {
        error = "Не вдалося відкрити файл Excel.";
        return {};
    }
    return readCurrentSheet(doc);
}

inline QList<QStringList> readSheet(const QString &path, const QString &sheetName, QString &error) {
    if (!isXlsx(path)) return Csv::read(path, error);

    QXlsx::Document doc(path);
    if (!doc.load()) {
        error = "Не вдалося відкрити файл Excel.";
        return {};
    }
    if (!doc.sheetNames().contains(sheetName)) {
        error = QString("Аркуш «%1» не знайдено. Імпортуйте файл, експортований цією програмою.").arg(sheetName);
        return {};
    }
    doc.selectSheet(sheetName);
    return readCurrentSheet(doc);
}

// Document::write() перетворює текст, що починається з «=», на формулу; тут текст завжди лишається текстом.
inline void writeText(QXlsx::Document &doc, int row, int column, const QString &text, const QXlsx::Format &format) {
    if (auto *sheet = doc.currentWorksheet()) sheet->writeString(row, column, text, format);
}

inline void writeRows(QXlsx::Document &doc, const QList<QStringList> &rows) {
    QXlsx::Format headerFormat;
    headerFormat.setFontBold(true);
    headerFormat.setBorderStyle(QXlsx::Format::BorderThin);
    headerFormat.setFillPattern(QXlsx::Format::PatternSolid);
    headerFormat.setPatternBackgroundColor(QColor("#BBDEFB"));

    QList<int> widths;
    for (int r = 0; r < rows.size(); ++r) {
        for (int c = 0; c < rows[r].size(); ++c) {
            const QString &text = rows[r][c];

            bool isNumber = false;
            const int number = text.toInt(&isNumber);
            const QXlsx::Format format = r == 0 ? headerFormat : QXlsx::Format();

            if (isNumber && QString::number(number) == text) {
                doc.write(r + 1, c + 1, number, format);
            } else {
                writeText(doc, r + 1, c + 1, text, format);
            }

            while (widths.size() <= c) widths << 10;
            widths[c] = qBound(10, qMax(widths[c], static_cast<int>(text.size()) + 2), 60);
        }
    }

    for (int c = 0; c < widths.size(); ++c) {
        doc.setColumnWidth(c + 1, widths[c]);
    }
}

inline bool writeSheets(const QString &path, const QList<Sheet> &sheets, QString &error) {
    if (sheets.isEmpty()) {
        error = "Немає даних для запису.";
        return false;
    }
    if (!isXlsx(path)) return Csv::write(path, sheets.first().rows, error);

    QXlsx::Document doc;
    const QString defaultSheet = doc.sheetNames().value(0);
    for (const auto &sheet : sheets) {
        doc.addSheet(sheet.name);
        writeRows(doc, sheet.rows);
    }
    doc.deleteSheet(defaultSheet);
    doc.selectSheet(sheets.first().name);

    return saveDocument(doc, path, error);
}

inline bool write(const QString &path, const QList<QStringList> &rows, QString &error) {
    return writeSheets(path, {Sheet{"Аркуш1", rows}}, error);
}

}

#endif // TABLEFILE_H
