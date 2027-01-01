#include "userguide.h"
#include "language.h"
#include <QAbstractTextDocumentLayout>
#include <QDesktopServices>
#include <QEvent>
#include <QFile>
#include <QHBoxLayout>
#include <QImage>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollBar>
#include <QTextBlock>
#include <QVBoxLayout>

namespace {
constexpr int kImageWidth = 720;  // ширші знімки вікон зменшуємо, щоб їх було видно цілком
}

GuideBrowser::GuideBrowser(QWidget *parent) : QTextBrowser(parent) {
    setOpenLinks(false);
    document()->setDocumentMargin(16);
    connect(this, &QTextBrowser::anchorClicked, this, &GuideBrowser::openLink);
    load();
}

void GuideBrowser::load() {
    QFile file(Lang::isEnglish() ? ":/guide/user-guide.en.md" : ":/guide/user-guide.md");
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return;
    // Хто читає інструкцію тут, програму вже має, тому розділ про встановлення лишається тільки на GitHub.
    static const QRegularExpression onlyOnGitHub("<!-- лише на GitHub -->.*?<!-- кінець -->\\n",
                                                 QRegularExpression::DotMatchesEverythingOption);
    setMarkdown(QString::fromUtf8(file.readAll()).remove(onlyOnGitHub));
}

QString GuideBrowser::anchorOf(const QString &heading) {
    static const QRegularExpression punctuation("[^\\w\\- ]", QRegularExpression::UseUnicodePropertiesOption);
    return heading.toLower().remove(punctuation).replace(' ', '-');
}

bool GuideBrowser::showSection(const QString &anchor) {
    for (QTextBlock block = document()->begin(); block.isValid(); block = block.next()) {
        if (block.blockFormat().headingLevel() == 0 || anchorOf(block.text()) != anchor) continue;
        verticalScrollBar()->setValue(qRound(document()->documentLayout()->blockBoundingRect(block).top()));
        return true;
    }
    return false;
}

void GuideBrowser::openLink(const QUrl &link) {
    if (link.scheme().isEmpty() && link.hasFragment()) showSection(link.fragment(QUrl::FullyDecoded));
    else QDesktopServices::openUrl(link);
}

QVariant GuideBrowser::loadResource(int type, const QUrl &name) {
    if (type != QTextDocument::ImageResource) return QTextBrowser::loadResource(type, name);
    QImage image(":/guide/" + name.path());
    if (image.width() <= kImageWidth) return image;
    // На екранах із масштабом лишаємо більше точок, щоб текст на знімку був чіткий.
    const qreal ratio = devicePixelRatioF();
    image = image.scaledToWidth(qMin(image.width(), qRound(kImageWidth * ratio)), Qt::SmoothTransformation);
    image.setDevicePixelRatio(image.width() / qreal(kImageWidth));
    return image;
}

void GuideBrowser::changeEvent(QEvent *event) {
    QTextBrowser::changeEvent(event);
    if (event->type() != QEvent::PaletteChange || document()->isEmpty()) return;
    // Колір посилань записано в сам текст, тому після зміни теми його потрібно створити знову.
    const int position = verticalScrollBar()->value();
    load();
    verticalScrollBar()->setValue(position);
}

UserGuideWindow::UserGuideWindow(QWidget *parent) : QDialog(parent) {
    setWindowTitle(Lang::tr("Інструкція"));
    setAttribute(Qt::WA_DeleteOnClose);
    resize(820, 720);

    auto *browser = new GuideBrowser(this);
    auto *topBtn = new QPushButton(Lang::tr("До змісту"), this);
    topBtn->setAutoDefault(false);
    auto *closeBtn = new QPushButton(Lang::tr("Закрити"), this);
    closeBtn->setAutoDefault(false);

    auto *buttonLayout = new QHBoxLayout();
    buttonLayout->addWidget(topBtn);
    buttonLayout->addStretch(1);
    buttonLayout->addWidget(closeBtn);
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(browser, 1);
    layout->addLayout(buttonLayout);

    connect(topBtn, &QPushButton::clicked, browser, [browser] { browser->verticalScrollBar()->setValue(0); });
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::close);
    browser->setFocus();
}
