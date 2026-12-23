#ifndef USERGUIDE_H
#define USERGUIDE_H

#include <QDialog>
#include <QTextBrowser>

// Інструкція docs/user-guide.md, вкладена в програму: працює без інтернету й відповідає саме цій версії.
class GuideBrowser : public QTextBrowser {
    Q_OBJECT

public:
    explicit GuideBrowser(QWidget *parent = nullptr);
    bool showSection(const QString &anchor);  // прокручує до заголовка; false, якщо такого немає
    static QString anchorOf(const QString &heading);  // якір, який для заголовка створює GitHub

protected:
    QVariant loadResource(int type, const QUrl &name) override;
    void changeEvent(QEvent *event) override;

private:
    void load();
    void openLink(const QUrl &link);
};

class UserGuideWindow : public QDialog {
    Q_OBJECT

public:
    explicit UserGuideWindow(QWidget *parent = nullptr);
};

#endif // USERGUIDE_H
