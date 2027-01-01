#ifndef TABLEFILE_H
#define TABLEFILE_H

#include <QString>
#include "language.h"
#include <QStringList>
#include <QList>
#include <QColor>
#include <QBuffer>
#include <QSaveFile>
#include <QSet>
#include "csvutils.h"
#include "exportstyle.h"
#include "xlsxdocument.h"
#include "xlsxformat.h"
#include "xlsxcell.h"
#include "xlsxcelllocation.h"
#include "xlsxcellrange.h"
#include "xlsxworksheet.h"
#include "xlsxzipreader_p.h"
#include "xlsxzipwriter_p.h"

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

// Те, чого не вміє QXlsx: закріплені заголовки, фільтр і друк на A4 за шириною сторінки.
struct SheetLayout {
    int frozenRows = 0;
    int frozenColumns = 0;
    bool onePage = false;  // увесь аркуш на одній сторінці
    bool portrait = false;
    QString filter;        // діапазон із кнопками фільтра, наприклад A1:H20
};

inline SheetLayout listLayout(const QList<QStringList> &rows) {
    SheetLayout layout;
    if (rows.isEmpty() || rows.first().isEmpty()) return layout;
    layout.frozenRows = 1;
    layout.filter = QXlsx::CellRange(1, 1, static_cast<int>(rows.size()), static_cast<int>(rows.first().size())).toString();
    return layout;
}

// Порядок елементів у файлі заданий стандартом: за іншого Excel пропонує «відновити» книгу.
inline QByteArray withLayout(QByteArray xml, const SheetLayout &layout) {
    const auto insertBefore = [&xml](const char *place, const QByteArray &text) {
        const qsizetype at = xml.indexOf(place);
        if (at >= 0) xml.insert(at, text);
    };
    insertBefore("<dimension", "<sheetPr><pageSetUpPr fitToPage=\"1\"/></sheetPr>");
    if (layout.frozenRows > 0) {
        const QByteArray corner = QXlsx::CellReference(layout.frozenRows + 1, layout.frozenColumns + 1).toString().toLatin1();
        const QByteArray pane = layout.frozenColumns > 0 ? "bottomRight" : "bottomLeft";
        const QByteArray split = layout.frozenColumns > 0 ? "xSplit=\"" + QByteArray::number(layout.frozenColumns) + "\" " : QByteArray();
        xml.replace("workbookViewId=\"0\"/>", "workbookViewId=\"0\"><pane " + split + "ySplit=\"" + QByteArray::number(layout.frozenRows) + "\" topLeftCell=\"" + corner
                                                  + "\" activePane=\"" + pane + "\" state=\"frozen\"/><selection pane=\"" + pane + "\" activeCell=\"" + corner
                                                  + "\" sqref=\"" + corner + "\"/></sheetView>");
    }
    if (!layout.filter.isEmpty()) xml.replace("</sheetData>", "</sheetData><autoFilter ref=\"" + layout.filter.toLatin1() + "\"/>");
    insertBefore("</worksheet>", "<pageMargins left=\"0.4\" right=\"0.4\" top=\"0.4\" bottom=\"0.4\" header=\"0.2\" footer=\"0.2\"/>"
                                 "<pageSetup paperSize=\"9\" fitToHeight=\"" + QByteArray(layout.onePage ? "1" : "0") + "\" orientation=\"" + (layout.portrait ? "portrait" : "landscape") + "\"/>");
    return xml;
}

inline QByteArray withLayouts(QByteArray book, const QList<SheetLayout> &layouts) {
    QBuffer source(&book);
    if (!source.open(QIODevice::ReadOnly)) return {};
    const QXlsx::ZipReader reader(&source);

    QByteArray result;
    QBuffer target(&result);
    if (!target.open(QIODevice::WriteOnly)) return {};
    QXlsx::ZipWriter writer(&target);
    for (const QString &file : reader.filePaths()) {
        QByteArray data = reader.fileData(file);
        for (qsizetype i = 0; i < layouts.size(); ++i) {
            if (file == QString("xl/worksheets/sheet%1.xml").arg(i + 1)) data = withLayout(data, layouts[i]);
        }
        writer.addFile(file, data);
    }
    writer.close();
    return writer.error() ? QByteArray() : result;
}

// Document::saveAs(path) у разі збою лишає обрізаний файл, тому записуємо через QSaveFile. Вигляд задають у порядку аркушів.
inline bool saveDocument(const QXlsx::Document &doc, const QString &path, QString &error, const QList<SheetLayout> &layouts = {}) {
    QByteArray data;
    QBuffer buffer(&data);
    const bool written = buffer.open(QIODevice::WriteOnly) && doc.saveAs(&buffer);
    buffer.close();
    if (written && !layouts.isEmpty()) data = withLayouts(data, layouts);
    if (!written || data.isEmpty()) {
        error = Lang::tr("не вдалося сформувати файл Excel.");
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
        error = Lang::tr("Не вдалося відкрити файл Excel.");
        return {};
    }
    return readCurrentSheet(doc);
}

// source - назва аркуша українською; підходить і аркуш, який програма назвала англійською.
inline QList<QStringList> readSheet(const QString &path, const char *source, QString &error) {
    if (!isXlsx(path)) return Csv::read(path, error);

    QXlsx::Document doc(path);
    if (!doc.load()) {
        error = Lang::tr("Не вдалося відкрити файл Excel.");
        return {};
    }
    for (const QString &name : Lang::everywhere(source)) {
        if (!doc.sheetNames().contains(name)) continue;
        doc.selectSheet(name);
        return readCurrentSheet(doc);
    }
    error = Lang::tr("Аркуш «%1» не знайдено. Імпортуйте файл, експортований цією програмою.").arg(Lang::tr(source));
    return {};
}

// Document::write() перетворює текст, що починається з «=», на формулу; тут текст завжди лишається текстом.
inline void writeText(QXlsx::Document &doc, int row, int column, const QString &text, const QXlsx::Format &format) {
    if (auto *sheet = doc.currentWorksheet()) sheet->writeString(row, column, text, format);
}

inline void writeRows(QXlsx::Document &doc, const QList<QStringList> &rows, const QSet<int> &decimals = {}) {
    QXlsx::Format cellFormat;
    cellFormat.setTextWrap(true);
    cellFormat.setVerticalAlignment(QXlsx::Format::AlignTop);
    cellFormat.setBorderStyle(QXlsx::Format::BorderThin);
    cellFormat.setBorderColor(QColor(ExportStyle::Line));
    QXlsx::Format headerFormat = cellFormat;
    headerFormat.setFontBold(true);
    headerFormat.setFillPattern(QXlsx::Format::PatternSolid);
    headerFormat.setPatternBackgroundColor(QColor(ExportStyle::HeaderFill));

    QList<int> widths;
    for (int r = 0; r < rows.size(); ++r) {
        for (int c = 0; c < rows[r].size(); ++c) {
            const QString &text = rows[r][c];

            bool isNumber = false;
            const int number = text.toInt(&isNumber);
            const QXlsx::Format &format = r == 0 ? headerFormat : cellFormat;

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
            widths[c] = qBound(10, qMax(widths[c], static_cast<int>(text.size()) + (r == 0 ? 5 : 4)), 60);
        }
    }

    for (int c = 0; c < widths.size(); ++c) {
        doc.setColumnWidth(c + 1, widths[c]);
    }
}

inline bool writeSheets(const QString &path, const QList<Sheet> &sheets, QString &error) {
    if (sheets.isEmpty()) {
        error = Lang::tr("Немає даних для запису.");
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
    QList<SheetLayout> layouts;
    for (const auto &sheet : sheets) {
        doc.addSheet(sheet.name);
        writeRows(doc, sheet.rows, sheet.decimals);
        layouts << listLayout(sheet.rows);
    }
    doc.deleteSheet(defaultSheet);
    doc.selectSheet(sheets.first().name);

    return saveDocument(doc, path, error, layouts);
}

inline bool write(const QString &path, const QList<QStringList> &rows, QString &error) {
    return writeSheets(path, {Sheet{Lang::tr("Аркуш1"), rows}}, error);
}

}

#endif // TABLEFILE_H
