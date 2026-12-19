#include "lineicon.h"
#include <QApplication>
#include <QFile>
#include <QIconEngine>
#include <QPainter>
#include <QSvgRenderer>

namespace {
class LineIconEngine : public QIconEngine {
public:
    LineIconEngine(const QByteArray &svg, QPalette::ColorRole role, const QColor &color)
        : m_svg(svg), m_role(role), m_color(color) {}

    void paint(QPainter *painter, const QRect &rect, QIcon::Mode mode, QIcon::State) override {
        const QPalette palette = QApplication::palette();
        const QColor color = mode == QIcon::Disabled ? palette.color(QPalette::PlaceholderText)
                             : m_color.isValid() ? m_color : palette.color(m_role);
        QByteArray svg = m_svg;
        const int side = qMin(rect.width(), rect.height());
        QSvgRenderer(svg.replace("currentColor", color.name().toLatin1())).render(painter, QRectF(rect.left(), rect.top() + (rect.height() - side) / 2.0, side, side));
    }

    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override {
        QPixmap pixmap(size);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        paint(&painter, QRect(QPoint(), size), mode, state);
        return pixmap;
    }

    // За масштабу Windows понад 100% значок малюється одразу в потрібній кількості пікселів.
    QPixmap scaledPixmap(const QSize &size, QIcon::Mode mode, QIcon::State state, qreal scale) override {
        QPixmap result = pixmap((QSizeF(size) * scale).toSize(), mode, state);
        result.setDevicePixelRatio(scale);
        return result;
    }

    QIconEngine *clone() const override { return new LineIconEngine(*this); }

private:
    QByteArray m_svg;
    QPalette::ColorRole m_role;
    QColor m_color;
};

QIcon make(const QString &name, QPalette::ColorRole role, const QColor &color) {
    QFile file(":/icons/" + name + ".svg");
    if (!file.open(QIODevice::ReadOnly)) return QIcon();
    return QIcon(new LineIconEngine(file.readAll(), role, color));
}
}

QIcon LineIcon::get(const QString &name, QPalette::ColorRole role) {
    return make(name, role, QColor());
}

QIcon LineIcon::colored(const QString &name, const QColor &color) {
    return make(name, QPalette::ButtonText, color);
}
