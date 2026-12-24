// SPDX-License-Identifier: GPL-3.0-or-later
#include "rings.h"

#include <QPainter>
#include <QPainterPath>
#include <cmath>
#include <numbers>

namespace
{
// Eight that can be told apart, also with a color blindness, in this order
constexpr QRgb Dark[] = {0xff338ced, 0xffe76624, 0xff00a888, 0xffd28e05, 0xffe24d8b, 0xff0aac23, 0xff9887ef, 0xffeb6263};
constexpr QRgb Light[] = {0xff257de0, 0xfff47230, 0xff00b894, 0xfff2a600, 0xffee7fac, 0xff008a17, 0xff6a4ce2, 0xffec4647};
constexpr double Turn = 360, Least = 0.9; // degrees: what is smaller goes together
}

Rings::Rings(QQuickItem *parent)
    : QQuickPaintedItem(parent)
{
    setAntialiasing(true);
    connect(this, &Rings::changed, this, [this] { update(); });
}

void Rings::setUsage(Usage *usage)
{
    m_usage = usage;
    if (usage)
        connect(usage, &Usage::folderChanged, this, &Rings::lay);
    lay();
    Q_EMIT changed();
}

void Rings::setHovered(int node)
{
    if (node == m_hovered)
        return;
    m_hovered = node;
    Q_EMIT hoveredChanged();
    update();
}

QStringList Rings::colors() const
{
    QStringList out;
    for (const QRgb c : m_dark ? Dark : Light)
        out << QColor(c).name();
    return out;
}

void Rings::lay()
{
    m_pieces.clear();
    m_hovered = -1;
    if (m_usage && m_usage->scan())
        inside(uint32_t(m_usage->node()), 0, Turn, 0, -2);
    Q_EMIT hoveredChanged();
    update();
}

void Rings::inside(uint32_t node, double from, double span, int ring, int color)
{
    const Scan &scan = *m_usage->scan();
    const double all = double(scan.node(node).bytes);
    if (all <= 0 || ring >= Depth)
        return;
    double small = 0;
    for (const uint32_t child : m_usage->ranked(node)) {
        const double part = double(scan.node(child).bytes) / all * span;
        if (part < Least) {
            small += part;
            continue;
        }
        const int own = color == -2 ? m_usage->color(child) : color;
        m_pieces.append({from, part, ring, int(child), own});
        inside(child, from, part, ring + 1, own);
        from += part;
    }
    if (small >= Least)
        m_pieces.append({from, small, ring, -1, color == -2 ? -1 : color});
}

void Rings::paint(QPainter *painter)
{
    painter->setRenderHint(QPainter::Antialiasing);
    const double radius = std::min(width(), height()) / 2 - 2, core = radius * hole(), wide = (radius - core) / Depth;
    const QPointF center(width() / 2, height() / 2);
    painter->translate(center);
    painter->setPen(Qt::NoPen);
    for (const Piece &piece : std::as_const(m_pieces)) {
        const double late = std::clamp(m_shown * 1.6 - piece.ring * 0.2, 0.0, 1.0); // each ring a little after the one before it
        if (late <= 0)
            continue;
        const double in = core + wide * piece.ring + 1, out = in + (wide - 2) * late;
        QColor color = piece.color < 0 ? m_quiet : QColor(m_dark ? Dark[piece.color] : Light[piece.color]);
        color.setAlphaF(float((piece.color < 0 ? 0.55 : 1.0) * (1 - 0.19 * piece.ring) * (piece.node < 0 ? 0.45 : 1) * (m_hovered >= 0 && piece.node != m_hovered ? 0.5 : 1) * late));
        // a gap of two pixels between neighbors, at both edges
        const auto gap = [&](double r) { return std::min(piece.span * 0.4, 2 / r * 180 / std::numbers::pi); };
        const double a = gap(in), b = gap(out);
        const QRectF big(-out, -out, 2 * out, 2 * out), little(-in, -in, 2 * in, 2 * in);
        const double start = 90 - piece.from; // from the top, clockwise
        QPainterPath path;
        if (piece.span >= Turn - 0.01) {
            path.addEllipse(big);
            path.addEllipse(little);
        } else {
            path.arcMoveTo(big, start - b / 2);
            path.arcTo(big, start - b / 2, -(piece.span - b));
            path.arcTo(little, start - piece.span + a / 2, piece.span - a);
            path.closeSubpath();
        }
        painter->fillPath(path, color);
    }
}

int Rings::at(qreal x, qreal y) const
{
    const double radius = std::min(width(), height()) / 2 - 2, core = radius * hole(), wide = (radius - core) / Depth;
    const double dx = x - width() / 2, dy = y - height() / 2, far = std::hypot(dx, dy);
    if (far < core || far >= radius)
        return -1;
    double angle = std::atan2(dx, -dy) * 180 / std::numbers::pi;
    if (angle < 0)
        angle += Turn;
    const int ring = int((far - core) / wide);
    for (const Piece &piece : m_pieces)
        if (piece.ring == ring && angle >= piece.from && angle < piece.from + piece.span)
            return piece.node;
    return -1;
}

bool Rings::middle(qreal x, qreal y) const
{
    return std::hypot(x - width() / 2, y - height() / 2) < (std::min(width(), height()) / 2 - 2) * hole();
}
