#ifndef MESSAGES_H
#define MESSAGES_H

#include <QMessageBox>
#include "language.h"
#include <QPushButton>

// Вікна повідомлень, що завжди показують звичайний текст: назви з бази та імпортованих
// файлів не повинні оброблятися як HTML (інакше <img src=...> завантажить файл).
namespace Messages {

inline QMessageBox::StandardButton show(QMessageBox::Icon icon, QWidget *parent, const QString &title, const QString &text,
                                        QMessageBox::StandardButtons buttons, QMessageBox::StandardButton defaultButton) {
    QMessageBox box(icon, title, QString(), buttons, parent);
    box.setTextFormat(Qt::PlainText);
    box.setText(text);
    if (defaultButton != QMessageBox::NoButton) box.setDefaultButton(defaultButton);
    return static_cast<QMessageBox::StandardButton>(box.exec());
}

inline QString readFailure(const QString &details) {
    return Lang::tr("Не вдалося прочитати базу даних (") + details + Lang::tr("). Перевірте диск із базою та перезапустіть програму.");
}

// Вибір однієї з кількох дій. Повертає її номер або -1, якщо обрано «Скасувати».
inline int choose(QWidget *parent, const QString &title, const QString &text, const QStringList &actions) {
    QMessageBox box(QMessageBox::Question, title, QString(), QMessageBox::NoButton, parent);
    box.setTextFormat(Qt::PlainText);
    box.setText(text);
    QList<QAbstractButton *> buttons;
    for (const QString &action : actions) buttons << box.addButton(action, QMessageBox::ActionRole);
    auto *cancel = box.addButton(Lang::tr("Скасувати"), QMessageBox::RejectRole);
    box.setDefaultButton(cancel);
    box.setEscapeButton(cancel);
    box.exec();
    return static_cast<int>(buttons.indexOf(box.clickedButton()));
}

inline QMessageBox::StandardButton information(QWidget *parent, const QString &title, const QString &text) {
    return show(QMessageBox::Information, parent, title, text, QMessageBox::Ok, QMessageBox::NoButton);
}

inline QMessageBox::StandardButton critical(QWidget *parent, const QString &title, const QString &text) {
    return show(QMessageBox::Critical, parent, title, text, QMessageBox::Ok, QMessageBox::NoButton);
}

inline QMessageBox::StandardButton warning(QWidget *parent, const QString &title, const QString &text,
                                           QMessageBox::StandardButtons buttons = QMessageBox::Ok,
                                           QMessageBox::StandardButton defaultButton = QMessageBox::NoButton) {
    return show(QMessageBox::Warning, parent, title, text, buttons, defaultButton);
}

inline QMessageBox::StandardButton question(QWidget *parent, const QString &title, const QString &text,
                                            QMessageBox::StandardButtons buttons = QMessageBox::Yes | QMessageBox::No,
                                            QMessageBox::StandardButton defaultButton = QMessageBox::NoButton) {
    return show(QMessageBox::Question, parent, title, text, buttons, defaultButton);
}

}

#endif // MESSAGES_H
