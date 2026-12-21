#ifndef NAMECOMBO_H
#define NAMECOMBO_H

#include <QAbstractItemView>
#include <QComboBox>
#include <QHelpEvent>
#include <QStyle>
#include <QStyleOptionComboBox>
#include <QToolTip>

// Поле вибору назви, список якого змінюється після показу вікна. Звичайне QComboBox пам'ятає
// найменшу ширину за першим списком, тому після назв груп обрізало імена викладачів.
class NameCombo : public QComboBox {
public:
    explicit NameCombo(QWidget *parent = nullptr) : QComboBox(parent) {
        setSizeAdjustPolicy(QComboBox::AdjustToContents);
    }

    // Стиль малює напис із відступом в один піксель від країв, тож без запасу скоротився б і той, що вміщається.
    QSize sizeHint() const override { return QComboBox::sizeHint() + QSize(4, 0); }

    // Уміщає найдовшу назву, але не розтягує вікно заради дуже довгої: її видно в підказці.
    QSize minimumSizeHint() const override {
        const QSize size = sizeHint();
        return QSize(qMin(size.width(), fontMetrics().horizontalAdvance('X') * 26), size.height());
    }

    // Список завширшки з найдовшу назву, навіть якщо саме поле вужче.
    void showPopup() override {
        view()->setMinimumWidth(view()->sizeHintForColumn(0) + 2 * view()->frameWidth() + 12);
        QComboBox::showPopup();
    }

protected:
    // Назву, що не вмістилася, скорочуємо трикрапкою, а не обрізаємо посеред літери.
    void initStyleOption(QStyleOptionComboBox *option) const override {
        QComboBox::initStyleOption(option);
        const int width = style()->subControlRect(QStyle::CC_ComboBox, option, QStyle::SC_ComboBoxEditField, this).width() - 2;
        option->currentText = fontMetrics().elidedText(option->currentText, Qt::ElideRight, width);
    }

    bool event(QEvent *event) override {
        if (event->type() != QEvent::ToolTip) return QComboBox::event(event);
        QStyleOptionComboBox option;
        initStyleOption(&option);
        const bool shortened = option.currentText != currentText();
        // Підказка сприймає схожий на HTML текст як розмітку, а назва має лишитися текстом.
        const QString text = shortened ? "<p style='white-space:pre'>" + currentText().toHtmlEscaped() + "</p>" : QString();
        QToolTip::showText(static_cast<QHelpEvent *>(event)->globalPos(), text, this);
        return true;
    }
};

#endif // NAMECOMBO_H
