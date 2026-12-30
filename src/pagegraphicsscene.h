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

// pagegraphicsscene.h
#ifndef PAGEGRAPHICSSCENE_H
#define PAGEGRAPHICSSCENE_H

#include <QGraphicsScene>
#include <QGraphicsRectItem>
#include <QGraphicsLineItem>
#include <QHash>
#include <QList>
#include <QGraphicsSceneMouseEvent>
#include <QKeyEvent>
#include <QPainter>
#include <QDebug>
#include <QFocusEvent>

#include "pagetextitem.h"
#include "pagemathitem.h"
#include "pagediagramitem.h"
#include "pageimageitem.h"
#include "pagetocitem.h"
#include "pageA4item.h"
#include "data.h"

// Forward declaration of MainWindow
class MainWindow;

class PageGraphicsScene : public QGraphicsScene
{
    Q_OBJECT

public:
    static const qreal LINE_HEIGHT; // Declare the static const for line height
    static constexpr int MAX_PAGES = 2000;
    explicit PageGraphicsScene(MainWindow *mainWindow, Data *d, QObject *parent = nullptr);

    void addA4Page();
    int pageCount() const;
    QList<PageA4Item*> getPages() { return m_pages; }
    QPointF cursorPosition() { return m_cursorItem->pos(); }
    void setCursorPosition(const QPointF &pos);
    void insertTextFrame();
    void insertMathFrame();
    void insertDiagramFrame();
    void insertImageFrame();
    void insertTableOfContents();
    QList<QJsonObject> selectedFramesToJson() const;
    void insertFrames(const QList<QJsonObject> &copiedItems);
    // Number of pages needed to contain the y coordinate, limited to MAX_PAGES
    int requiredPageCount(qreal lowestY) const;
    void clearContent();
    QList<PageTextItem*> textFrames() const;
    QList<PageMathItem*> mathFrames() const;
    QList<PageDiagramItem*> diagramFrames() const;
    QList<PageImageItem*> imageFrames() const;
    QList<PageTocItem*> tocFrames() const;
    PageTextItem* addTextFrame(const QString &text = QString(), const QPointF &pos = QPointF());
    PageMathItem* addMathFrame(const QPointF &pos = QPointF());
    PageDiagramItem* addDiagramFrame(const QPointF &pos = QPointF());
    PageImageItem* addImageFrame(const QPointF &pos = QPointF());
    QSizeF pageSizePx() const;
    void removeItem(QGraphicsItem *item);
    void addItem(QGraphicsItem *item);
    MainWindow *getMainWindow() { return m_MainWindow; }
    
    // Updates the numbers of the headings, all tables of contents and the page numbers
    void updateNumbering();
    
    // Shows or hides the grid, depending on whether items snap to it
    void updateGrid();
    // The grid point next to pos. The grid starts at the top left corner of every page.
    QPointF gridPosition(const QPointF &pos) const;
    // For itemChange(): the position an item gets when it is moved to newPos
    static QPointF snappedPosition(const QGraphicsItem *item, const QPointF &newPos);
    // Aligns the selected items, or all items if none is selected. Texts and formulas that
    // are roughly on one line or below each other stay together, different lines stay separate.
    // Returns the previous positions of all items that were moved.
    QHash<QGraphicsItem*, QPointF> alignToGrid();
    void restorePositions(const QHash<QGraphicsItem*, QPointF> &positions);

signals:
    void documentContentItemsChanged();
    void modifiedChanged(bool modified);
    void cursorMoved(const QPointF &newCursorPos, qreal cursorHeight);
    
public slots:
    void compute();
    void onItemEditingStarted();
    void onItemEditingFinished();
    
protected:
    void mousePressEvent(QGraphicsSceneMouseEvent *mouseEvent) override;
    void mouseReleaseEvent(QGraphicsSceneMouseEvent *mouseEvent) override;
    void keyPressEvent(QKeyEvent *keyEvent) override;
    // Override focus event handlers for the scene
    void focusInEvent(QFocusEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;
    
private:
    MainWindow *m_MainWindow;
    QList<PageA4Item*> m_pages;
    QGraphicsLineItem *m_cursorItem = nullptr;
    bool m_sceneCursorShouldBeVisible = false; // Flag to track intended visibility

    const QSizeF m_pageSizeMM = QSizeF(210.0, 297.0); // DIN A4 in mm
    const qreal m_dpi = 96.0;
    const qreal m_gridSizeMM = 5.0;
    bool m_snappingSuspended = false;
    
    bool snapsToGrid() const;
    // The point of an item that is placed on the grid, relative to its position: the left end
    // of the (first) writing line for texts and formulas, otherwise the top left corner
    static QPointF gridAnchor(const QGraphicsItem *item);
    QPointF insertPosition(const QGraphicsItem *item) const;
    qreal gridSizePx() const { return m_gridSizeMM * m_dpi / 25.4; }
    // Distance the cursor moves with the arrow keys and the return key
    qreal lineStep() const { return snapsToGrid() ? gridSizePx() : LINE_HEIGHT; }

    void updateSceneRect();
    void setModified(bool modified); // Helper function for modifiedChanged signal
    qreal m_cursorHeight; // Store the actual height of your cursor item
    bool itemIsPageTextItem(QGraphicsItem *item) { return dynamic_cast<PageTextItem*>(item) != nullptr; }
    bool itemIsPageMathItem(QGraphicsItem *item) { return dynamic_cast<PageMathItem*>(item) != nullptr; }
//    bool itemIsMathLeafItem(QGraphicsItem *item) { if(MathLeafEdit* leafItem = dynamic_cast<MathLeafEdit*>(item)) return true; return false; }
    bool itemIsMathLeafItem(QGraphicsItem *item) { return dynamic_cast<MathEdit*>(item) != nullptr; }
    bool itemIsQGraphicsRectItem(QGraphicsItem *item) { return dynamic_cast<QGraphicsRectItem*>(item) != nullptr; }
    bool itemIsPageA4Item(QGraphicsItem *item) { return dynamic_cast<PageA4Item*>(item) != nullptr; }
    Data *m_data;

private slots:
    void handleFocusChange(QGraphicsItem* newFocus, QGraphicsItem* oldFocus, Qt::FocusReason reason);
};

#endif // PAGEGRAPHICSSCENE_H
