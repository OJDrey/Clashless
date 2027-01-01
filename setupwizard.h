#ifndef SETUPWIZARD_H
#define SETUPWIZARD_H

#include <QDateEdit>
#include <QDialog>
#include <QLabel>
#include <QList>
#include <QPushButton>
#include <QRadioButton>
#include <QStackedWidget>
#include <functional>

// Майстер першого запуску: мова, демонстраційний розклад чи порожня база, початок семестру.
// До кнопки «Готово» в базі нічого не змінюється.
class SetupWizard : public QDialog {
    Q_OBJECT

public:
    enum class Mode {
        FirstRun,  // щойно створена база
        StartOver  // з меню: замінює наявні дані, а їхню копію зберігає
    };
    explicit SetupWizard(Mode mode, QWidget *parent = nullptr);

    // Закрите вікно означає порожню базу: вдруге само воно не з'явиться.
    static void showOnFirstRun();

private:
    QWidget *languagePage();
    QWidget *dataPage();
    QWidget *semesterPage();
    QWidget *page(const std::function<QString()> &title, const std::function<QString()> &hint, const QList<QWidget*> &content);
    QLabel *hintLabel(const std::function<QString()> &text);
    void translated(const std::function<void()> &setText);  // виконує зараз і після кожної зміни мови
    void showPage(int index);
    void onFinish();

    Mode m_mode;
    QList<std::function<void()>> m_texts;
    QStackedWidget *m_pages;
    QRadioButton *m_demoRadio;
    QRadioButton *m_emptyRadio;
    QDateEdit *m_startEdit;
    QLabel *m_stepLabel;
    QPushButton *m_backBtn;
    QPushButton *m_nextBtn;
};

#endif // SETUPWIZARD_H
