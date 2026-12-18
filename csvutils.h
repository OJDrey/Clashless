#ifndef CSVUTILS_H
#define CSVUTILS_H

#include <QByteArray>
#include <QFile>
#include <QSaveFile>
#include <QTextStream>
#include <QStringConverter>
#include <QStringList>
#include <QList>
#include "databasemanager.h"

namespace Csv {

inline constexpr QChar Quote('"');
inline constexpr QChar Separator(';');

// Excel виконує клітинки, що починаються з цих символів, як формули.
inline bool looksLikeFormula(const QString &value) {
    int i = 0;
    while (i < value.size() && value.at(i) == QChar('\'')) ++i;
    return i < value.size() && QString("=+-@\t\r").contains(value.at(i));
}

// Апостроф на початку вимикає формулу; unprotect() повертає початкове значення під час читання.
inline QString protect(const QString &value) {
    return looksLikeFormula(value) ? QChar('\'') + value : value;
}

inline QString unprotect(const QString &value) {
    return value.startsWith(QChar('\'')) && looksLikeFormula(value) ? value.mid(1) : value;
}

inline QString decodeCp1251(const QByteArray &data) {
    static const char16_t high[] =
        u"\u0402\u0403\u201A\u0453\u201E\u2026\u2020\u2021\u20AC\u2030\u0409\u2039\u040A\u040C\u040B\u040F"
        u"\u0452\u2018\u2019\u201C\u201D\u2022\u2013\u2014\uFFFD\u2122\u0459\u203A\u045A\u045C\u045B\u045F"
        u"\u00A0\u040E\u045E\u0408\u00A4\u0490\u00A6\u00A7\u0401\u00A9\u0404\u00AB\u00AC\u00AD\u00AE\u0407"
        u"\u00B0\u00B1\u0406\u0456\u0491\u00B5\u00B6\u00B7\u0451\u2116\u0454\u00BB\u0458\u0405\u0455\u0457";
    QString text;
    text.reserve(data.size());
    for (const char ch : data) {
        const uchar byte = static_cast<uchar>(ch);
        if (byte < 0x80) text += QChar(byte);
        else if (byte < 0xC0) text += QChar(high[byte - 0x80]);
        else text += QChar(0x0410 + byte - 0xC0);
    }
    return text;
}

// Український Excel часто зберігає CSV у Windows-1251, а не в UTF-8.
inline QString decode(const QByteArray &data) {
    // Мітка на початку файлу (UTF-8, UTF-16, UTF-32) однозначно задає кодування.
    if (const auto marked = QStringConverter::encodingForData(data)) {
        QStringDecoder decoder(*marked, QStringConverter::Flag::Stateless);
        return decoder.decode(data);
    }
    QStringDecoder utf8(QStringConverter::Utf8, QStringConverter::Flag::Stateless);
    const QString text = utf8.decode(data);
    return utf8.hasError() ? decodeCp1251(data) : text;
}

inline QString escape(const QString &source) {
    const QString value = protect(source);
    const bool needsQuotes = value.contains(Separator) || value.contains(Quote) || value.contains(kNewLine);
    if (!needsQuotes) return value;

    QString escaped = value;
    escaped.replace(Quote, QString(Quote) + Quote);
    return QString(Quote) + escaped + Quote;
}

inline bool write(const QString &path, const QList<QStringList> &rows, QString &error) {
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        error = file.errorString();
        return false;
    }

    QTextStream out(&file);
    out.setEncoding(QStringConverter::Utf8);
    out.setGenerateByteOrderMark(true);

    for (const auto &row : rows) {
        QStringList cells;
        for (const auto &cell : row) {
            cells << escape(cell);
        }
        out << cells.join(Separator) << kNewLine;
    }
    out.flush();
    if (out.status() != QTextStream::Ok || !file.commit()) {
        error = file.errorString();
        return false;
    }
    return true;
}

inline QList<QStringList> read(const QString &path, QString &error) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error = file.errorString();
        return {};
    }

    QString text = decode(file.readAll());
    text.replace("\r\n", "\n");
    if (text.startsWith(QChar(0xFEFF))) text.remove(0, 1);

    const int eol = text.indexOf(kNewLine);
    const QString firstLine = eol < 0 ? text : text.left(eol);
    const QChar separator = firstLine.count(QChar(';')) >= firstLine.count(QChar(',')) ? QChar(';') : QChar(',');

    QList<QStringList> rows;
    QStringList row;
    QString cell;
    bool quoted = false;

    auto endCell = [&] {
        row << unprotect(cell);
        cell.clear();
    };
    auto endRow = [&] {
        endCell();
        // Порожній рядок лишається порожнім списком, щоб номери рядків збігалися з файлом.
        bool blank = true;
        for (const auto &value : row) blank = blank && value.trimmed().isEmpty();
        rows.append(blank ? QStringList() : row);
        row.clear();
    };

    for (int i = 0; i < text.size(); ++i) {
        const QChar ch = text.at(i);
        if (quoted) {
            if (ch == Quote) {
                if (i + 1 < text.size() && text.at(i + 1) == Quote) {
                    cell += Quote;
                    ++i;
                } else {
                    quoted = false;
                }
            } else {
                cell += ch;
            }
        } else if (ch == Quote) {
            quoted = true;
        } else if (ch == separator) {
            endCell();
        } else if (ch == kNewLine) {
            endRow();
        } else if (ch != QChar(QChar::CarriageReturn)) {
            cell += ch;
        }
    }
    if (!cell.isEmpty() || !row.isEmpty()) endRow();
    while (!rows.isEmpty() && rows.last().isEmpty()) rows.removeLast();

    return rows;
}

}

#endif // CSVUTILS_H
