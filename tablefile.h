#ifndef TABLEFILE_H
#define TABLEFILE_H

#include <QString>
#include <QStringList>
#include <QList>
#include <QColor>
#include <QBuffer>
#include <QSaveFile>
#include <QSet>
#include "csvutils.h"
#include "xlsxdocument.h"
#include "xlsxformat.h"
#include "xlsxcell.h"
#include "xlsxcelllocation.h"
#include "xlsxcellrange.h"
#include "xlsxworksheet.h"

namespace TableFile {

struct Sheet {
    QString name;
    QList<QStringList> rows;
    QSet<int> decimals = {};  // стовпці з дробовими числами; перший рядок - заголовки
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

// Excel зберігає 4.1 як 4.0999999999999996, а QVariant показує 100000 як 1e+05; повертаємо число таким, як його видно.
inline QString cellText(const QXlsx::Document &doc, int row, int column) {
    const QVariant value = doc.read(row, column);
    const QString text = value.toString().trimmed();
    const auto cell = doc.cellAt(row, column);
    const bool rawNumber = cell && cell->cellType() == QXlsx::Cell::CustomType
                           && (text.contains(QChar('.')) || text.contains(QChar('E'), Qt::CaseInsensitive));
    if (value.typeId() != QMetaType::Double && !rawNumber) return text;

    bool ok = false;
    const double number = value.toDouble(&ok);
    if (!ok) return text;
    const bool whole = qAbs(number) < 1e15 && number == static_cast<double>(static_cast<qint64>(number));
    return whole ? QString::number(static_cast<qint64>(number)) : QString::number(number, 'g', 15);
}

// Порожні рядки повертаються порожніми списками, щоб індекс відповідав номеру рядка в Excel.
inline QList<QStringList> readCurrentSheet(QXlsx::Document &doc) {
    const auto *sheet = doc.currentWorksheet();
    if (!sheet) return {};

    // Розмір, записаний у файлі, може бути відсутнім або хибним, тому межі беремо ще й зі справжніх клітинок.
    int lastRow = -1;
    int lastColumn = -1;
    const auto cells = sheet->getFullCells(&lastRow, &lastColumn);
    if (cells.isEmpty()) return {};
    int firstColumn = lastColumn;
    for (const auto &cell : cells) firstColumn = qMin(firstColumn, cell.col);

    const QXlsx::CellRange range = doc.dimension();
    if (range.firstColumn() >= 1) firstColumn = qMin(firstColumn, range.firstColumn());
    lastColumn = qMin(qMax(lastColumn, range.lastColumn()), firstColumn + MaxColumns - 1);

    QList<QStringList> rows;
    for (int r = 1; r <= lastRow; ++r) {
        QStringList row;
        bool empty = true;
        for (int c = firstColumn; c <= lastColumn; ++c) {
            // Захисний апостроф лишається в тексті, якщо CSV цієї програми перезберегли в Excel як XLSX.
            const QString value = Csv::unprotect(cellText(doc, r, c));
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

inline void writeRows(QXlsx::Document &doc, const QList<QStringList> &rows, const QSet<int> &decimals = {}) {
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

            bool isDecimal = false;
            const double decimal = r > 0 && decimals.contains(c) ? text.toDouble(&isDecimal) : 0;

            if (isDecimal) {
                doc.write(r + 1, c + 1, decimal, format);
            } else if (isNumber && QString::number(number) == text) {
                doc.write(r + 1, c + 1, number, format);
            } else {
                // Назву, що вже починається з такого апострофа, подвоюємо, щоб під час читання він не зник.
                const bool ambiguous = Csv::unprotect(text) != text;
                writeText(doc, r + 1, c + 1, ambiguous ? QChar('\'') + text : text, format);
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
    if (!isXlsx(path)) {
        // Excel з українськими налаштуваннями читає 12.5 як дату, а 12,5 - як число.
        auto rows = sheets.first().rows;
        for (qsizetype r = 1; r < rows.size(); ++r) {
            for (const int c : sheets.first().decimals) {
                if (c < rows[r].size()) rows[r][c].replace(QChar('.'), QChar(','));
            }
        }
        return Csv::write(path, rows, error);
    }

    QXlsx::Document doc;
    const QString defaultSheet = doc.sheetNames().value(0);
    for (const auto &sheet : sheets) {
        doc.addSheet(sheet.name);
        writeRows(doc, sheet.rows, sheet.decimals);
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
