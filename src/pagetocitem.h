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

#ifndef PAGETOCITEM_H
#define PAGETOCITEM_H

#include <QGraphicsObject>
#include <QJsonObject>
#include <QList>
#include <QString>

// PageTocItem is the table of contents of the document. It has no content of its own,
// PageGraphicsScene::updateNumbering() fills it with the headings of the document.
class PageTocItem : public QGraphicsObject {
    Q_OBJECT
    
public:
    enum { Type = UserType + 6 }; // unique per subclass
    int type() const override { return Type; }
    
    struct Entry {
        int level;          // 1 to 5
        QString number;
        QString text;
        int page;
        
        bool operator==(const Entry &other) const {
            return level == other.level && number == other.number && text == other.text && page == other.page;
        }
    };
    
    explicit PageTocItem(QGraphicsItem *parent = nullptr);
    
    // Does nothing if neither the entries nor the width have changed
    void setContent(const QList<Entry> &entries, qreal width);
    const QList<Entry> &entries() const { return m_entries; }
    
    // Distance from the top to the writing line of the first entry
    static qreal firstBaseline();
    
    QJsonObject toJson() const;
    static PageTocItem *fromJson(const QJsonObject &object, QGraphicsItem *parent = nullptr);
    
    QRectF boundingRect() const override;
    
signals:
    void itemDataChanged();
    void itemSelected();
    
protected:
    void paint(QPainter *painter, const QStyleOptionGraphicsItem *option, QWidget *widget = nullptr) override;
    void mousePressEvent(QGraphicsSceneMouseEvent *event) override;
    QVariant itemChange(GraphicsItemChange change, const QVariant &value) override;
    
private:
    static constexpr qreal LINE_DISTANCE = 5.0 * 96.0 / 25.4; // 5 mm, the size of the grid
    static constexpr qreal INDENT = 20.0;                     // Per heading level
    static constexpr qreal PAGE_NUMBER_WIDTH = 30.0;
    
    static QFont fontForLevel(int level);
    
    QList<Entry> m_entries;
    qreal m_width = 400.0;
};

#endif // PAGETOCITEM_H
