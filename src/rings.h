// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "usage.h"

#include <QColor>
#include <QQuickPaintedItem>

// The folders inside of a folder, as rings: each piece is as long as what it takes. Files that are directly in a folder
// leave its place in the next ring empty.
class Rings : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(Usage *usage READ usage WRITE setUsage NOTIFY changed)
    Q_PROPERTY(bool dark MEMBER m_dark NOTIFY changed)
    Q_PROPERTY(QColor quiet MEMBER m_quiet NOTIFY changed) // for what has no color of its own
    Q_PROPERTY(qreal shown MEMBER m_shown NOTIFY changed) // 0 to 1, while it opens
    Q_PROPERTY(int hovered READ hovered WRITE setHovered NOTIFY hoveredChanged) // node, -1
    Q_PROPERTY(QStringList colors READ colors NOTIFY changed)
    Q_PROPERTY(qreal hole READ hole CONSTANT)

public:
    static constexpr int Depth = 4;
    explicit Rings(QQuickItem *parent = nullptr);
    void paint(QPainter *painter) override;
    Usage *usage() const { return m_usage; }
    void setUsage(Usage *usage);
    int hovered() const { return m_hovered; }
    void setHovered(int node);
    QStringList colors() const;
    qreal hole() const { return 0.36; } // the middle, of the radius
    Q_INVOKABLE int at(qreal x, qreal y) const; // the node there, -1
    Q_INVOKABLE bool middle(qreal x, qreal y) const;

Q_SIGNALS:
    void changed();
    void hoveredChanged();

private:
    struct Piece { double from, span; int ring, node, color; };
    void lay();
    void inside(uint32_t node, double from, double span, int ring, int color);

    QPointer<Usage> m_usage;
    QList<Piece> m_pieces;
    bool m_dark = true;
    QColor m_quiet = Qt::gray;
    qreal m_shown = 1;
    int m_hovered = -1;
};
