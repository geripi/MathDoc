/* Copyright (C) 2025, 2026 Gerald Pichler (gerald.pichler@chello.at)
 * 
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 * 
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 * 
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "pagetocitem.h"
#include "pagegraphicsscene.h"

#include <QFontMetricsF>
#include <QGraphicsSceneMouseEvent>
#include <QPainter>
#include <QStyleOptionGraphicsItem>

PageTocItem::PageTocItem(QGraphicsItem *parent)
: QGraphicsObject(parent) {
    setFlags(ItemIsMovable | ItemIsSelectable | ItemSendsGeometryChanges);
    setZValue(1);
}

QFont PageTocItem::fontForLevel(int level) {
    return QFont("Arial", 12, level == 1 ? QFont::Bold : QFont::Normal);
}

qreal PageTocItem::firstBaseline() {
    return QFontMetricsF(fontForLevel(1)).ascent();
}

void PageTocItem::setContent(const QList<Entry> &entries, qreal width) {
    if (entries == m_entries && qFuzzyCompare(width, m_width)) return;
    prepareGeometryChange();
    m_entries = entries;
    m_width = width;
    update();
}

QRectF PageTocItem::boundingRect() const {
    const qreal lines = static_cast<qreal>(qMax(qsizetype(1), m_entries.size()));
    return QRectF(0.0, 0.0, m_width, lines * LINE_DISTANCE);
}

void PageTocItem::paint(QPainter *painter, const QStyleOptionGraphicsItem *option, QWidget *widget) {
    Q_UNUSED(widget);
    
    if (m_entries.isEmpty()) {
        painter->setFont(fontForLevel(2));
        painter->setPen(Qt::gray);
        painter->drawText(QPointF(0.0, firstBaseline()), tr("Table of contents (no headings yet)"));
    }
    
    // All texts of one level start at the same position, behind the longest number
    QMap<int, qreal> numberWidths;
    for (const Entry &entry : std::as_const(m_entries)) {
        const QFontMetricsF fm(fontForLevel(entry.level));
        numberWidths[entry.level] = qMax(numberWidths.value(entry.level), fm.horizontalAdvance(entry.number + "  "));
    }
    
    qreal baseline = firstBaseline();
    for (const Entry &entry : std::as_const(m_entries)) {
        const QFont font = fontForLevel(entry.level);
        const QFontMetricsF fm(font);
        painter->setFont(font);
        painter->setPen(Qt::black);
        
        const qreal numberX = (entry.level - 1) * INDENT;
        const qreal textX = numberX + numberWidths.value(entry.level);
        const qreal leaderEnd = m_width - PAGE_NUMBER_WIDTH;
        const QString text = fm.elidedText(entry.text, Qt::ElideRight, qMax(0.0, leaderEnd - textX));
        const QString page = QString::number(entry.page);
        
        painter->drawText(QPointF(numberX, baseline), entry.number);
        painter->drawText(QPointF(textX, baseline), text);
        painter->drawText(QPointF(m_width - fm.horizontalAdvance(page), baseline), page);
        
        // The dots are placed at fixed positions, so that they are below each other
        painter->setFont(fontForLevel(2));
        const qreal dotDistance = 6.0;
        const qreal textEnd = textX + fm.horizontalAdvance(text) + dotDistance;
        for (qreal x = leaderEnd; x > textEnd; x -= dotDistance) {
            painter->drawText(QPointF(x, baseline), ".");
        }
        baseline += LINE_DISTANCE;
    }
    
    if (option->state & QStyle::State_Selected) {
        painter->setPen(QPen(Qt::blue, 1, Qt::DashLine));
        painter->setBrush(Qt::NoBrush);
        painter->drawRect(boundingRect());
    }
}

void PageTocItem::mousePressEvent(QGraphicsSceneMouseEvent *event) {
    QGraphicsObject::mousePressEvent(event);
    emit itemSelected();
}

QVariant PageTocItem::itemChange(GraphicsItemChange change, const QVariant &value) {
    if (change == ItemPositionChange) {
        return PageGraphicsScene::snappedPosition(this, value.toPointF());
    }
    if (change == ItemPositionHasChanged) {
        emit itemDataChanged();
    }
    return QGraphicsObject::itemChange(change, value);
}

QJsonObject PageTocItem::toJson() const {
    QJsonObject object;
    object["type"] = static_cast<int>(type());
    object["x"] = pos().x();
    object["y"] = pos().y();
    return object;
}

PageTocItem *PageTocItem::fromJson(const QJsonObject &object, QGraphicsItem *parent) {
    PageTocItem *item = new PageTocItem(parent);
    item->setPos(object["x"].toDouble(), object["y"].toDouble());
    return item;
}
