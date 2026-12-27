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

// pagea4item.h
#ifndef PAGEA4ITEM_H
#define PAGEA4ITEM_H

#include <QGraphicsRectItem> // Required for QGraphicsRectItem
#include <QPainter>
#include <QPen>
#include <QFont>
#include <QFontMetricsF>

/**
 * @brief The PageA4Item class represents a single A4 page within the QGraphicsScene.
    // This is a branch class to distinguish between different types of
    // QGraphicsRectItem (page background, image, ...). It can also show a grid.
    // As the pages are hidden when exporting a PDF, the grid is never exported.
    // The page number is drawn separately there, using paintPageNumber().
 */
class PageA4Item : public QGraphicsRectItem
{
public:
    /**
     * @brief Constructor for PageA4Item.
     * @param rect The rectangle defining the page's geometry.
     * @param parent The parent QGraphicsItem, if any.
     */
    explicit PageA4Item(QGraphicsItem *parent = nullptr)
        :QGraphicsRectItem(parent) { setPen(Qt::NoPen); }
    explicit PageA4Item(const QRectF &rect, QGraphicsItem *parent = nullptr)
        : QGraphicsRectItem(rect, parent) { setPen(Qt::NoPen); }
    explicit PageA4Item(qreal x, qreal y, qreal width, qreal height, QGraphicsItem *parent = nullptr)
        :QGraphicsRectItem(x, y, width, height, parent) { setPen(Qt::NoPen); }
        
    enum { Type = UserType + 1 }; // unique per subclass
    int type() const override { return Type; }
    
    // Distance of the grid lines, 0 hides the grid
    void setGridSize(qreal size) { m_gridSize = size; update(); }
    
    // For example "1/3"
    void setPageNumber(const QString &pageNumber) { m_pageNumber = pageNumber; update(); }
    
    // Draws the page number at the bottom right of the page
    static void paintPageNumber(QPainter *painter, const QRectF &page, const QString &pageNumber) {
        const QFont font("Arial", 10);
        const qreal mm = 96.0 / 25.4;
        painter->setFont(font);
        painter->setPen(Qt::black);
        painter->drawText(QPointF(page.right() - 15.0 * mm - QFontMetricsF(font).horizontalAdvance(pageNumber),
                                  page.bottom() - 10.0 * mm), pageNumber);
    }
    
    void paint(QPainter *painter, const QStyleOptionGraphicsItem *option, QWidget *widget = nullptr) override {
        QGraphicsRectItem::paint(painter, option, widget);
        if (m_gridSize > 0.0) paintGrid(painter);
        paintPageNumber(painter, rect(), m_pageNumber);
    }
    
private:
    qreal m_gridSize = 0.0;
    QString m_pageNumber;
    
    void paintGrid(QPainter *painter) const {
        const QRectF page = rect();
        painter->setPen(QPen(QColor(215, 222, 230), 0)); // Width 0 is one pixel at every zoom level
        for (int i = 1; i * m_gridSize < page.width(); ++i) {
            const qreal x = page.left() + i * m_gridSize;
            painter->drawLine(QPointF(x, page.top()), QPointF(x, page.bottom()));
        }
        for (int i = 1; i * m_gridSize < page.height(); ++i) {
            const qreal y = page.top() + i * m_gridSize;
            painter->drawLine(QPointF(page.left(), y), QPointF(page.right(), y));
        }
    }
};

#endif // PAGEA4ITEM_H

