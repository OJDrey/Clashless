#include "setupwizard.h"
#include "autobackup.h"
#include "databasemanager.h"
#include "demodata.h"
#include "language.h"
#include "messages.h"
#include "theme.h"
#include "version.h"
#include "weekcycle.h"
#include <QButtonGroup>
#include <QCalendarWidget>
#include <QDir>
#include <QHBoxLayout>
#include <QVBoxLayout>

SetupWizard::SetupWizard(Mode mode, QWidget *parent) : QDialog(parent), m_mode(mode) {
    m_pages = new QStackedWidget(this);
    // Мову працюючої програми змінюють у меню «Налаштування».
    if (mode == Mode::FirstRun) m_pages->addWidget(languagePage());
    m_pages->addWidget(dataPage());
    m_pages->addWidget(semesterPage());

    m_stepLabel = new QLabel(this);
    ThemeManager::setRole(m_stepLabel, "secondary");
    m_backBtn = new QPushButton(this);
    m_backBtn->setAutoDefault(false);
    m_nextBtn = new QPushButton(this);
    m_nextBtn->setDefault(true);
    ThemeManager::setRole(m_nextBtn, "primary");

    auto *buttons = new QHBoxLayout();
    buttons->addWidget(m_stepLabel, 1);
    buttons->addWidget(m_backBtn);
    buttons->addWidget(m_nextBtn);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 20, 24, 20);
    layout->setSpacing(16);
    layout->addWidget(m_pages, 1);
    layout->addLayout(buttons);
    resize(560, 400);

    connect(m_backBtn, &QPushButton::clicked, this, [this] { showPage(m_pages->currentIndex() - 1); });
    connect(m_nextBtn, &QPushButton::clicked, this, [this] {
        if (m_pages->currentIndex() + 1 < m_pages->count()) showPage(m_pages->currentIndex() + 1);
        else onFinish();
    });
    translated([this] {
        setLocale(Lang::locale());
        setWindowTitle(m_mode == Mode::FirstRun ? QString(APP_NAME) : Lang::tr("Почати заново"));
        m_backBtn->setText(Lang::tr("Назад"));
        showPage(m_pages->currentIndex());
    });
}

void SetupWizard::translated(const std::function<void()> &setText) {
    m_texts << setText;
    setText();
}

QLabel *SetupWizard::hintLabel(const std::function<QString()> &text) {
    auto *label = new QLabel(this);
    label->setWordWrap(true);
    ThemeManager::setRole(label, "secondary");
    translated([label, text] { label->setText(text()); });
    return label;
}

QWidget *SetupWizard::page(const std::function<QString()> &title, const std::function<QString()> &hint, const QList<QWidget*> &content) {
    auto *widget = new QWidget(this);
    auto *titleLabel = new QLabel(widget);
    titleLabel->setWordWrap(true);
    ThemeManager::setRole(titleLabel, "title");
    translated([titleLabel, title] { titleLabel->setText(title()); });

    auto *layout = new QVBoxLayout(widget);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);
    layout->addWidget(titleLabel);
    layout->addWidget(hintLabel(hint));
    layout->addSpacing(6);
    for (QWidget *item : content) layout->addWidget(item);
    layout->addStretch(1);
    return widget;
}

QWidget *SetupWizard::languagePage() {
    QList<QWidget*> content;
    auto *group = new QButtonGroup(this);
    for (const QString &code : Lang::codes()) {
        auto *radio = new QRadioButton(Lang::nativeName(code), this);
        radio->setChecked(code == Lang::current());
        group->addButton(radio);
        connect(radio, &QRadioButton::toggled, this, [this, code](bool on) {
            if (!on) return;
            Lang::save(code);
            Lang::use(code);
            for (const auto &setText : std::as_const(m_texts)) setText();
        });
        content << radio;
    }
    return page([] { return Lang::tr("Вітаємо в Clashless"); },
                [] { return Lang::tr("Програма допомагає скласти розклад занять і стежить, щоб у ньому не було накладок. "
                                     "Виберіть мову; змінити її можна будь-коли в меню «Налаштування»."); },
                content);
}

QWidget *SetupWizard::dataPage() {
    const auto option = [this](const std::function<QString()> &name) {
        auto *radio = new QRadioButton(this);
        QFont font = radio->font();
        font.setBold(true);
        radio->setFont(font);
        translated([radio, name] { radio->setText(name()); });
        return radio;
    };
    const auto details = [this](const std::function<QString()> &text) {
        QLabel *label = hintLabel(text);
        label->setContentsMargins(24, 0, 0, 6);  // під назвою варіанта, а не під його позначкою
        return label;
    };
    m_demoRadio = option([] { return Lang::tr("Демонстраційний розклад"); });
    m_emptyRadio = option([] { return Lang::tr("Порожній розклад"); });
    (m_mode == Mode::FirstRun ? m_demoRadio : m_emptyRadio)->setChecked(true);

    return page([] { return Lang::tr("З чого почати?"); },
                [this] {
                    return m_mode == Mode::FirstRun
                               ? Lang::tr("Якщо ви ще не знаєте програму, спробуйте її на прикладі. Свій розклад можна почати пізніше: Файл → Почати заново.")
                               : Lang::tr("Усі дані програми буде замінено: групи, викладачів, предмети, аудиторії, дзвінки, розклад, план, заміни й дати. "
                                          "Перед цим програма збереже їхню копію.");
                },
                {m_demoRadio,
                 details([] { return Lang::tr("Вигадані групи, викладачі й аудиторії, готовий розклад трьох груп і навчальний план четвертої. "
                                              "Її розклад можна скласти автоматично: Керування даними → Скласти розклад."); }),
                 m_emptyRadio,
                 details([] { return Lang::tr("Лише типовий розклад дзвінків. Далі заповніть групи, предмети, викладачів та аудиторії "
                                              "в меню «Керування даними»."); })});
}

QWidget *SetupWizard::semesterPage() {
    m_startEdit = new QDateEdit(WeekCycle::semesterStart(), this);
    m_startEdit->setCalendarPopup(true);
    m_startEdit->calendarWidget()->setMinimumSize(300, 240);
    m_startEdit->setDisplayFormat("dd.MM.yyyy");
    m_startEdit->setMaximumWidth(180);
    translated([this] { m_startEdit->setAccessibleName(Lang::tr("Перший день семестру")); });

    return page([] { return Lang::tr("Перший день семестру"); },
                [] { return Lang::tr("Від нього програма рахує тижні: перший буде чисельником, другий знаменником, і далі по черзі."); },
                {m_startEdit,
                 hintLabel([] { return Lang::tr("Цю дату, кінець семестру, свята й навчальні суботи можна змінити в меню «Налаштування», "
                                                "а час пар у вікні «Керування даними → Розклад дзвінків»."); })});
}

void SetupWizard::showPage(int index) {
    m_pages->setCurrentIndex(index);
    const bool last = index + 1 == m_pages->count();
    m_stepLabel->setText(Lang::tr("Крок %1 з %2").arg(index + 1).arg(m_pages->count()));
    m_backBtn->setVisible(index > 0);
    m_nextBtn->setText(last ? Lang::tr("Готово", "майстер") : Lang::tr("Далі"));
}

void SetupWizard::onFinish() {
    auto &db = DatabaseManager::instance();
    QString error, copyPath;
    // Під час першого запуску база порожня, але дані могла записати друга копія програми.
    if (m_mode == Mode::StartOver || !db.isEmpty()) {
        const QString text = Lang::tr("Усі поточні дані буде замінено. Їхню копію програма збереже в теці автоматичних копій.")
                             + kNewLine + kNewLine + Lang::tr("Продовжити?");
        if (Messages::warning(this, Lang::tr("Почати заново"), text, QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
        if (!AutoBackup::saveBeforeReset(AutoBackup::folder(), copyPath, error)) {
            Messages::critical(this, Lang::tr("Помилка"), Lang::tr("Копію не збережено, тому дані не змінено.") + kNewLine + error);
            return;
        }
    }

    const QString start = m_startEdit->date().toString(Qt::ISODate);
    const bool saved = db.startOver([&] {
        if (!db.saveSetting("semesterStart", start)) {
            error = Lang::tr("Не вдалося зберегти дати семестру в базі даних.");
            return false;
        }
        return !m_demoRadio->isChecked() || DemoData::fill(error);
    }, error);
    if (!saved) {
        Messages::critical(this, Lang::tr("Помилка"), Lang::tr("Не вдалося записати дані. У базі нічого не змінено.") + kNewLine + error);
        return;
    }
    if (!copyPath.isEmpty()) {
        Messages::information(this, Lang::tr("Почати заново"),
                              Lang::tr("Попередні дані збережено у файлі: ") + QDir::toNativeSeparators(copyPath) + kNewLine + kNewLine
                                  + Lang::tr("Повернути їх можна так: Файл → Відновити базу з копії."));
    }
    accept();
}

void SetupWizard::showOnFirstRun() {
    auto &db = DatabaseManager::instance();
    if (!db.needsSetup()) return;
    SetupWizard wizard(Mode::FirstRun);
    if (wizard.exec() != QDialog::Accepted) db.saveSetting("setupPending", "0");
}
