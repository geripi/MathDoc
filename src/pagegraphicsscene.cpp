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

// pagegraphicsscene.cpp
#include "pagegraphicsscene.h"
#include "mainwindow.h"

#include <QPen>
#include <QGraphicsTextItem>
#include <QTimer>
#include <cmath>
#include <QApplication> // For QApplication::keyboardModifiers()
#include <QFont>
#include <algorithm>

// Initialize the static const member for line height
const qreal PageGraphicsScene::LINE_HEIGHT = 20.0; //QFontMetricsF(QFont("Arial", 12)).lineSpacing();

PageGraphicsScene::PageGraphicsScene(MainWindow *mainWindow, Data *d, QObject *parent)
    : QGraphicsScene(parent), m_MainWindow(mainWindow), m_data(d)
{
    addA4Page(); // Add the first page
    
    m_cursorItem = addLine(0, 0, 0, 20, QPen(Qt::blue, 2, Qt::SolidLine));
    m_cursorItem->setZValue(1000); // Ensure it's on top of all items
    m_cursorItem->setVisible(false);
    m_sceneCursorShouldBeVisible = false; // Initialize the flag as false
    m_cursorHeight = m_cursorItem->line().p2().y() - m_cursorItem->line().p1().y(); // Get the cursor line's height (should be 20.0)
    
    // Connect to focus changes to manage scene cursor visibility
    connect(this, &QGraphicsScene::focusItemChanged, this, &PageGraphicsScene::handleFocusChange);
    
    // Add blinking behavior using QTimer
    QTimer *blinkTimer = new QTimer(this);
    connect(blinkTimer, &QTimer::timeout, this, [=]() {
        // Only blink if the cursor is *intended* to be visible
        if (m_sceneCursorShouldBeVisible) {
            m_cursorItem->setVisible(!m_cursorItem->isVisible()); // Toggle visibility
        } else {
            // Ensure the cursor is hidden if it's not supposed to be visible
            m_cursorItem->setVisible(false);
        }
    });
    blinkTimer->start(500); // Blink every 500ms
}

QSizeF PageGraphicsScene::pageSizePx() const
{
    return QSizeF(
        m_pageSizeMM.width() * m_dpi / 25.4,
        m_pageSizeMM.height() * m_dpi / 25.4
    );
}

void PageGraphicsScene::addA4Page()
{
    QSizeF size = pageSizePx();
    qreal yOffset = m_pages.isEmpty() ? 0 : m_pages.last()->rect().bottom() + 0; // 0px gap between pages

    auto *rect = new PageA4Item(0, yOffset, size.width(), size.height());
    rect->setPen(QPen(Qt::black));
    rect->setBrush(Qt::white);
    rect->setZValue(-1); // Draw pages behind other content
    rect->setGridSize(snapsToGrid() ? gridSizePx() : 0.0);
    addItem(rect);
    m_pages.append(rect);

    for (int i = 0; i < pageCount(); ++i) {
        m_pages.at(i)->setPageNumber(QString("%1/%2").arg(i + 1).arg(pageCount()));
    }

    updateSceneRect(); // Update scene rect after adding a page
    //qDebug() << "PageGraphicsScene: Added new page at y =" << yOffset;
}

void PageGraphicsScene::updateNumbering()
{
    QList<PageTextItem*> headings;
    for (PageTextItem *item : textFrames()) {
        // Headings without text are invisible, so they do not get a number
        if (item->headingLevel() > 0 && !item->toPlainText().trimmed().isEmpty()) headings.append(item);
        else item->setNumber(QString());
    }
    std::sort(headings.begin(), headings.end(), [](const PageTextItem *a, const PageTextItem *b) {
        if (a->pos().y() != b->pos().y()) return a->pos().y() < b->pos().y();
        return a->pos().x() < b->pos().x();
    });
    
    const QSizeF pageSize = pageSizePx();
    QList<int> counters(5, 0);
    QList<PageTocItem::Entry> entries;
    for (PageTextItem *item : std::as_const(headings)) {
        const int level = item->headingLevel();
        ++counters[level - 1];
        for (int i = level; i < counters.size(); ++i) counters[i] = 0;
        
        QStringList numbers;
        for (int i = 0; i < level; ++i) numbers.append(QString::number(counters.at(i)));
        item->setNumber(numbers.join('.'));
        
        const qreal writingLine = item->pos().y() + gridAnchor(item).y();
        const int page = qBound(1, static_cast<int>(std::floor(writingLine / pageSize.height())) + 1, qMax(1, pageCount()));
        entries.append({level, item->number(), item->toPlainText().simplified(), page});
    }
    
    // A table of contents always reaches to the right margin of the page
    const qreal rightMargin = 20.0 * m_dpi / 25.4;
    const qreal minimumWidth = 60.0 * m_dpi / 25.4;
    for (PageTocItem *item : tocFrames()) {
        item->setContent(entries, qMax(minimumWidth, pageSize.width() - rightMargin - item->pos().x()));
    }
}

bool PageGraphicsScene::snapsToGrid() const
{
    return m_MainWindow->snapToGrid() && !m_snappingSuspended;
}

void PageGraphicsScene::updateGrid()
{
    for (PageA4Item *page : std::as_const(m_pages)) {
        page->setGridSize(snapsToGrid() ? gridSizePx() : 0.0);
    }
}

QPointF PageGraphicsScene::gridPosition(const QPointF &pos) const
{
    const qreal grid = gridSizePx();
    const qreal pageHeight = pageSizePx().height(); // Not a multiple of the grid size
    // The small offset keeps a point on the top edge on its page despite rounding errors
    const qreal pageTop = qMax(0.0, std::floor(pos.y() / pageHeight + 1e-9)) * pageHeight;
    return QPointF(std::round(pos.x() / grid) * grid,
                   pageTop + std::round((pos.y() - pageTop) / grid) * grid);
}

QPointF PageGraphicsScene::snappedPosition(const QGraphicsItem *item, const QPointF &newPos)
{
    // Child items (e.g. units of a diagram) are positioned by their parent
    const PageGraphicsScene *pageScene = qobject_cast<PageGraphicsScene*>(item->scene());
    if (!pageScene || item->parentItem() || !pageScene->snapsToGrid()) return newPos;
    const QPointF anchor = gridAnchor(item);
    return pageScene->gridPosition(newPos + anchor) - anchor;
}

QPointF PageGraphicsScene::gridAnchor(const QGraphicsItem *item)
{
    if (const auto *textItem = qgraphicsitem_cast<const PageTextItem*>(item)) {
        const qreal margin = textItem->document()->documentMargin();
        return QPointF(margin, margin + QFontMetricsF(textItem->font()).ascent());
    }
    if (const auto *mathItem = qgraphicsitem_cast<const PageMathItem*>(item)) {
        // Formulas are centered vertically around their position, see MathEdit::paint()
        const QFontMetricsF fm(mathItem->rootMathLeaf()->getFont());
        return QPointF(0.0, fm.ascent() - fm.height() * 0.5);
    }
    if (item->type() == PageTocItem::Type) {
        return QPointF(0.0, PageTocItem::firstBaseline());
    }
    return QPointF(0.0, 0.0);
}

QPointF PageGraphicsScene::insertPosition(const QGraphicsItem *item) const
{
    const QPointF cursorPos = m_cursorItem->pos();
    if (!snapsToGrid()) return cursorPos;
    
    const QPointF anchor = gridAnchor(item);
    // Texts and formulas are written on the line at the bottom end of the cursor
    const bool hasWritingLine = !anchor.isNull();
    return gridPosition(hasWritingLine ? cursorPos + QPointF(0.0, LINE_HEIGHT) : cursorPos) - anchor;
}

QHash<QGraphicsItem*, QPointF> PageGraphicsScene::alignToGrid()
{
    struct Frame {
        QGraphicsItem *item;
        QPointF anchor;     // Relative to the item
        QPointF oldPoint;   // Anchor point on the page
        QPointF newPoint;
        QRectF content;     // Relative to the anchor, without the border for dragging
        
        QRectF oldRect() const { return content.translated(oldPoint); }
        QRectF newRect() const { return content.translated(newPoint); }
    };
    auto createFrames = [](const QList<QGraphicsItem*> &candidates) {
        QList<Frame> frames;
        for (QGraphicsItem *item : candidates) {
            const int type = item->type();
            if (item->parentItem() || (type != PageTextItem::Type && type != PageMathItem::Type
                && type != PageDiagramItem::Type && type != PageImageItem::Type
                && type != PageTocItem::Type)) continue;
            const QPointF anchor = gridAnchor(item);
            const qreal border = (type == PageTextItem::Type) ? PageTextItem::BORDER_SIZE
                               : (type == PageMathItem::Type) ? PageMathItem::BORDER_SIZE : 0.0;
            const QRectF content = item->boundingRect().adjusted(border, border, -border, -border);
            frames.append({item, anchor, item->pos() + anchor, QPointF(), content.translated(-anchor)});
        }
        return frames;
    };
    QList<Frame> frames = createFrames(selectedItems());
    if (frames.isEmpty()) frames = createFrames(items());
    
    const qreal grid = gridSizePx();
    const qreal pageHeight = pageSizePx().height();
    
    QList<Frame*> lineFrames; // Texts and formulas
    for (Frame &frame : frames) {
        frame.newPoint = gridPosition(frame.oldPoint);
        if (!frame.anchor.isNull()) lineFrames.append(&frame);
    }
    
    // Calls function(first, last, mean) for groups of frames that are at most half a grid size apart.
    // Frames that are very close to each other are never separated.
    auto forEachGroup = [&lineFrames, grid](auto coordinate, auto function) {
        std::sort(lineFrames.begin(), lineFrames.end(), [&coordinate](const Frame *a, const Frame *b) {
            return coordinate(a) < coordinate(b);
        });
        for (qsizetype first = 0; first < lineFrames.size();) {
            qsizetype last = first;
            qreal sum = 0.0;
            while (last < lineFrames.size()) {
                const qreal value = coordinate(lineFrames.at(last));
                const qreal groupSize = value - coordinate(lineFrames.at(first));
                const bool isClose = last > first
                    && value - coordinate(lineFrames.at(last - 1)) < grid * 0.25 && groupSize < grid;
                if (groupSize >= grid * 0.5 && !isClose) break;
                sum += coordinate(lineFrames.at(last));
                ++last;
            }
            function(first, last, sum / static_cast<qreal>(last - first));
            first = last;
        }
    };
    
    // Columns
    forEachGroup([](const Frame *frame) { return frame->oldPoint.x(); },
                 [&](qsizetype first, qsizetype last, qreal mean) {
        for (qsizetype i = first; i < last; ++i) {
            lineFrames.at(i)->newPoint.setX(std::round(mean / grid) * grid);
        }
    });
    
    // Lines
    const qreal lastLineOfPage = std::floor(pageHeight / grid);
    qreal previousPage = -1.0, previousLine = -1.0;
    QList<const Frame*> placedFrames; // On the current page
    forEachGroup([](const Frame *frame) { return frame->oldPoint.y(); },
                 [&](qsizetype first, qsizetype last, qreal mean) {
        const qreal page = qMax(0.0, std::floor(mean / pageHeight));
        qreal line = std::round((mean - page * pageHeight) / grid);
        if (page == previousPage) line = qMax(line, qMin(previousLine + 1.0, lastLineOfPage));
        else placedFrames.clear();
        
        // Keep the items clear of their left neighbors, unless they already overlapped before
        QList<Frame*> lineItems = lineFrames.mid(first, last - first);
        std::sort(lineItems.begin(), lineItems.end(), [](const Frame *a, const Frame *b) {
            return a->oldPoint.x() < b->oldPoint.x();
        });
        for (qsizetype i = 1; i < lineItems.size(); ++i) {
            const Frame *left = lineItems.at(i - 1);
            Frame *frame = lineItems.at(i);
            if (frame->oldRect().left() < left->oldRect().right()) continue;
            const qreal clearColumn = std::ceil(left->newRect().right() / grid - 0.001);
            if (frame->newPoint.x() < clearColumn * grid) frame->newPoint.setX(clearColumn * grid);
        }
        
        // Move the whole line down until it is clear of the lines above in the same way
        auto collides = [&placedFrames, &lineItems]() {
            for (const Frame *frame : std::as_const(lineItems)) {
                for (const Frame *above : std::as_const(placedFrames)) {
                    if (frame->newRect().intersects(above->newRect())
                        && !frame->oldRect().intersects(above->oldRect())) return true;
                }
            }
            return false;
        };
        auto placeOnLine = [&lineItems, page, pageHeight, grid](qreal number) {
            for (Frame *frame : std::as_const(lineItems)) {
                frame->newPoint.setY(page * pageHeight + number * grid);
            }
        };
        placeOnLine(line);
        while (line < lastLineOfPage && collides()) placeOnLine(++line);
        
        previousPage = page;
        previousLine = line;
        for (const Frame *frame : std::as_const(lineItems)) {
            placedFrames.append(frame);
        }
    });
    
    QHash<QGraphicsItem*, QPointF> previousPositions;
    for (const Frame &frame : std::as_const(frames)) {
        const QPointF oldPos = frame.item->pos();
        const QPointF newPos = frame.newPoint - frame.anchor;
        if ((newPos - oldPos).manhattanLength() > 0.01) {
            previousPositions.insert(frame.item, oldPos);
            frame.item->setPos(newPos);
        }
    }
    return previousPositions;
}

void PageGraphicsScene::restorePositions(const QHash<QGraphicsItem*, QPointF> &positions)
{
    m_snappingSuspended = true;
    for (auto it = positions.constBegin(); it != positions.constEnd(); ++it) {
        it.key()->setPos(it.value());
    }
    m_snappingSuspended = false;
}

int PageGraphicsScene::pageCount() const
{
    return static_cast<int>(m_pages.count());
}

void PageGraphicsScene::setCursorPosition(const QPointF &pos)
{
    bool cursorOnPage = false; // Flag to track if cursor is on any page
    for (auto *page : m_pages) {
        // Check if the position is within this page's boundaries
        // We adjust pos by page->pos() because page->contains expects coordinates relative to the item itself.
        if (page->contains(pos - page->pos())) {
            // Adjust cursor position to be within the page boundaries if it's too close to the edge
            QPointF adjustedPos = pos;
            if (adjustedPos.x() < page->rect().left() + 5) adjustedPos.setX(page->rect().left() + 5);
            if (adjustedPos.x() > page->rect().right() - 5) adjustedPos.setX(page->rect().right() - 5);
            if (adjustedPos.y() < page->rect().top() + 5) adjustedPos.setY(page->rect().top() + 5);
            if (adjustedPos.y() > page->rect().bottom() - 5) adjustedPos.setY(page->rect().bottom() - 5);
            
            // Constrain cursor height visually
            const qreal cursorHeight = 20.0; // Height of the blinking cursor line
            m_cursorItem->setLine(0.0, 0.0,
                                  0.0, cursorHeight);
            m_cursorItem->setPos(adjustedPos.x(), adjustedPos.y());
            
            m_cursorItem->setZValue(1000); // Draw on top
            // m_sceneCursorShouldBeVisible = true; // Handled by focusInEvent/focusOutEvent
            // m_cursorItem->setVisible(true);      // Handled by focusInEvent/focusOutEvent
            //qDebug() << "PageGraphicsScene: Cursor set to" << adjustedPos;
            cursorOnPage = true;
            break; // Found the page, no need to check others
        }
    }
    
    if (!cursorOnPage) {
        m_sceneCursorShouldBeVisible = false; // Intend to hide
        m_cursorItem->setVisible(false);     // Hide immediately
        //qDebug() << "PageGraphicsScene: Cursor hidden (outside any page bounds)";
    } else {
        // If cursor is on page, and scene has focus, it should be visible
        if (this->focusItem() == nullptr) { // If no item has focus, but scene can receive input
            m_sceneCursorShouldBeVisible = true;
            m_cursorItem->setVisible(true); // Show immediately when position is set
        }
    }
}

// Override addItem to connect to new PageTextItem's signals
void PageGraphicsScene::addItem(QGraphicsItem *item) {
    QGraphicsScene::addItem(item); // Call base class implementation first
    if (PageTextItem *textItem = qgraphicsitem_cast<PageTextItem*>(item)) {
        connect(textItem, &PageTextItem::itemDataChanged,
                this, &PageGraphicsScene::documentContentItemsChanged);
        // Connect the new item's editing signals to scene slots
        connect(textItem, &PageTextItem::editingStarted, this, &PageGraphicsScene::onItemEditingStarted);
        connect(textItem, &PageTextItem::editingFinished, this, &PageGraphicsScene::onItemEditingFinished);
        connect(textItem, &PageTextItem::itemSelected, m_MainWindow, &MainWindow::updateUi);
    }
    if (PageMathItem *mathItem = qgraphicsitem_cast<PageMathItem*>(item)) {
        connect(mathItem, &PageMathItem::itemDataChanged,
                this, &PageGraphicsScene::documentContentItemsChanged);
        // Connect the new item's editing signals to scene slots
        connect(mathItem, &PageMathItem::editingStarted, this, &PageGraphicsScene::onItemEditingStarted);
        connect(mathItem, &PageMathItem::editingFinished, this, &PageGraphicsScene::onItemEditingFinished);
        connect(mathItem, &PageMathItem::itemSelected, m_MainWindow, &MainWindow::updateUi);
        connect(mathItem, &PageMathItem::computeWholeDocument, this, &PageGraphicsScene::compute);
    }
    if (PageDiagramItem *diagramItem = qgraphicsitem_cast<PageDiagramItem*>(item)) {
        connect(diagramItem, &PageDiagramItem::itemDataChanged,
                this, &PageGraphicsScene::documentContentItemsChanged);
        // Connect the new item's editing signals to scene slots
        connect(diagramItem, &PageDiagramItem::itemSelected, m_MainWindow, &MainWindow::updateUi);
    }
    if (PageImageItem *imageItem = qgraphicsitem_cast<PageImageItem*>(item)) {
        connect(imageItem, &PageImageItem::itemDataChanged,
                this, &PageGraphicsScene::documentContentItemsChanged);
        // Connect the new item's editing signals to scene slots
        connect(imageItem, &PageImageItem::itemSelected, m_MainWindow, &MainWindow::updateUi);
    }
    if (PageTocItem *tocItem = qgraphicsitem_cast<PageTocItem*>(item)) {
        connect(tocItem, &PageTocItem::itemDataChanged,
                this, &PageGraphicsScene::documentContentItemsChanged);
        connect(tocItem, &PageTocItem::itemSelected, m_MainWindow, &MainWindow::updateUi);
    }
    emit documentContentItemsChanged(); // A new item was added, so content changed
}

// Override removeItem to disconnect from removed PageTextItem's signals
void PageGraphicsScene::removeItem(QGraphicsItem *item) {
    // Once we delete something, the objects may no longer be accessible for inserting.
    m_MainWindow->clearCopiedItemsList();
    
    if (PageTextItem *textItem = qgraphicsitem_cast<PageTextItem*>(item)) {
        disconnect(textItem, &PageTextItem::itemDataChanged,
                   this, &PageGraphicsScene::documentContentItemsChanged);
        disconnect(textItem, &PageTextItem::editingStarted, this, &PageGraphicsScene::onItemEditingStarted);
        disconnect(textItem, &PageTextItem::editingFinished, this, &PageGraphicsScene::onItemEditingFinished);
        disconnect(textItem, &PageTextItem::itemSelected, m_MainWindow, &MainWindow::updateUi);
        emit documentContentItemsChanged(); // Item removed, so content changed
    }
    if (PageMathItem *mathItem = qgraphicsitem_cast<PageMathItem*>(item)) {
        disconnect(mathItem, &PageMathItem::itemDataChanged,
                   this, &PageGraphicsScene::documentContentItemsChanged);
        disconnect(mathItem, &PageMathItem::editingStarted, this, &PageGraphicsScene::onItemEditingStarted);
        disconnect(mathItem, &PageMathItem::editingFinished, this, &PageGraphicsScene::onItemEditingFinished);
        disconnect(mathItem, &PageMathItem::itemSelected, m_MainWindow, &MainWindow::updateUi);
        disconnect(mathItem, &PageMathItem::computeWholeDocument, this, &PageGraphicsScene::compute);
        emit documentContentItemsChanged(); // Item removed, so content changed
    }
    if (PageDiagramItem *DiagramItem = qgraphicsitem_cast<PageDiagramItem*>(item)) {
        disconnect(DiagramItem, &PageDiagramItem::itemDataChanged,
                   this, &PageGraphicsScene::documentContentItemsChanged);
        disconnect(DiagramItem, &PageDiagramItem::itemSelected, m_MainWindow, &MainWindow::updateUi);
        emit documentContentItemsChanged(); // Item removed, so content changed
    }
    QGraphicsScene::removeItem(item); // Call base class implementation last
}


void PageGraphicsScene::insertTextFrame()
{
    // Check if cursor is on a page AND the scene currently has focus
    if (!m_cursorItem || !m_sceneCursorShouldBeVisible) {
        //qDebug() << "PageGraphicsScene: Cannot insert text frame, scene cursor not active.";
        return;
    }
    PageTextItem *item = new PageTextItem(); // Calls PageTextItem(QGraphicsItem *parent = nullptr)
    
    item->setPos(insertPosition(item));
    addItem(item);
    item->setTextInteractionFlags(Qt::TextEditorInteraction); // Make it immediately editable
    item->setFocus(); // Give focus to allow immediate typing
    emit item->itemSelected(); // Tell everybody that the item is now selected
    // When a new text frame is inserted and gains focus, the scene cursor should hide.
    m_sceneCursorShouldBeVisible = false; // Scene cursor hides when item gets focus
    m_cursorItem->setVisible(false);
    //qDebug() << "PageGraphicsScene::insertTextFrame: Inserted new text frame at" << m_cursorItem->pos();
}

void PageGraphicsScene::insertMathFrame()
{
    // Check if cursor is on a page AND the scene currently has focus
    if (!m_cursorItem || !m_sceneCursorShouldBeVisible) {
        qDebug() << "PageGraphicsScene: Cannot insert math frame, scene cursor not active.";
        return;
    }
    PageMathItem *item = new PageMathItem(m_data); // Calls PageMathItem(QGraphicsItem *parent = nullptr)
    
    item->setPos(insertPosition(item));
    addItem(item);
    m_sceneCursorShouldBeVisible = false; // Scene cursor hides when item gets focus
    m_cursorItem->setVisible(false);
    emit item->itemSelected(); // Tell everybody that the item is now selected
    // When a new math frame is inserted and gains focus, the scene cursor should hide.
    qDebug() << "PageGraphicsScene::insertMathFrame: Inserted new math frame at" << m_cursorItem->pos();
}

void PageGraphicsScene::insertDiagramFrame()
{
    // Check if cursor is on a page AND the scene currently has focus
    if (!m_cursorItem || !m_sceneCursorShouldBeVisible) {
        qDebug() << "PageGraphicsScene: Cannot insert diagram frame, scene cursor not active.";
        return;
    }
    PageDiagramItem *item = new PageDiagramItem(m_data); // Calls PageDiagramItem(QGraphicsItem *parent = nullptr)
    item->initTitles();
    item->setPos(insertPosition(item));
    
    addItem(item);
    m_sceneCursorShouldBeVisible = false; // Scene cursor hides when item gets focus
    m_cursorItem->setVisible(false);
    emit item->itemSelected(); // Tell everybody that the item is now selected
    // When a new text frame is inserted and gains focus, the scene cursor should hide.
    qDebug() << "PageGraphicsScene::insertdiagramFrame: Inserted new diagram frame at" << m_cursorItem->pos();
}

void PageGraphicsScene::insertImageFrame()
{
    // Check if cursor is on a page AND the scene currently has focus
    if (!m_cursorItem || !m_sceneCursorShouldBeVisible) {
        qDebug() << "PageGraphicsScene: Cannot insert diagram frame, scene cursor not active.";
        return;
    }
    PageImageItem *item = PageImageItem::createFromFileDialog(nullptr);
    if (!item) return; // abgebrochen oder Bild nicht lesbar
    
    item->setPos(insertPosition(item));
    
    addItem(item);
    m_sceneCursorShouldBeVisible = false; // Scene cursor hides when item gets focus
    m_cursorItem->setVisible(false);
    // When a new text frame is inserted and gains focus, the scene cursor should hide.
    qDebug() << "PageGraphicsScene::insertdiagramFrame: Inserted new diagram frame at" << m_cursorItem->pos();
}

void PageGraphicsScene::insertTableOfContents()
{
    PageTocItem *item = new PageTocItem();
    item->setPos(insertPosition(item));
    addItem(item);
    updateNumbering();
}

// Clears all content and adds one initial page.
void PageGraphicsScene::clearContent() {
    // Remove all items from the scene except the cursor. Only the top level items are
    // deleted here, because they delete their children themselves.
    QList<QGraphicsItem*> topLevelItems;
    for (QGraphicsItem *item : items()) {
        if (item != m_cursorItem && !item->parentItem()) {
            topLevelItems.append(item);
        }
    }
    for (QGraphicsItem *item : topLevelItems) {
        removeItem(item);
        delete item;
    }
    m_pages.clear(); // Clear the list of page rectangles
    addA4Page(); // Add one initial page
    updateSceneRect(); // Reset scene rect
    m_sceneCursorShouldBeVisible = false; // On clear, hide cursor
    m_cursorItem->setVisible(false);
    //qDebug() << "PageGraphicsScene: Cleared content and added initial page.";
}

// Returns a list of all PageTextItem objects in the scene.
QList<PageTextItem*> PageGraphicsScene::textFrames() const {
    QList<PageTextItem*> frames;
    for (QGraphicsItem *item : items()) {
        if (PageTextItem *textItem = qgraphicsitem_cast<PageTextItem*>(item)) {
            frames.append(textItem);
        }
    }
    return frames;
}

// Returns a sorted list of all PageMathItem objects in the scene.
QList<PageMathItem*> PageGraphicsScene::mathFrames() const {
    QList<PageMathItem*> frames;
    for (QGraphicsItem *item : items()) {
        if (PageMathItem *mathItem = qgraphicsitem_cast<PageMathItem*>(item)) {
            frames.append(mathItem);
        }
    }
    // sort by position
    std::sort(frames.begin(), frames.end(),
              [](QGraphicsObject *a, QGraphicsObject *b) {
                  QPointF pa = a->pos();
                  QPointF pb = b->pos();
                  if (pa.y() < pb.y()) return true;
                  if (pa.y() > pb.y()) return false;
                  return pa.x() < pb.x();  // tie-breaker on x
              });
    
    return frames;
}

// Returns a list of all PageDiagtramItem objects in the scene.
QList<PageDiagramItem*> PageGraphicsScene::diagramFrames() const {
    QList<PageDiagramItem*> frames;
    for (QGraphicsItem *item : items()) {
        if (PageDiagramItem *diagramItem = qgraphicsitem_cast<PageDiagramItem*>(item)) {
            frames.append(diagramItem);
        }
    }
    return frames;
}

// Returns a list of all PageImageItem objects in the scene.
QList<PageImageItem*> PageGraphicsScene::imageFrames() const {
    QList<PageImageItem*> frames;
    for (QGraphicsItem *item : items()) {
        if (PageImageItem *imageItem = qgraphicsitem_cast<PageImageItem*>(item)) {
            frames.append(imageItem);
        }
    }
    return frames;
}

QList<PageTocItem*> PageGraphicsScene::tocFrames() const {
    QList<PageTocItem*> frames;
    for (QGraphicsItem *item : items()) {
        if (PageTocItem *tocItem = qgraphicsitem_cast<PageTocItem*>(item)) {
            frames.append(tocItem);
        }
    }
    return frames;
}

// Implementation of addTextFrame for external use (e.g., loading from file)
PageTextItem* PageGraphicsScene::addTextFrame(const QString &text, const QPointF &pos) {
    PageTextItem *textItem = new PageTextItem();
    textItem->setPlainText(text);
    textItem->setPos(pos);
    addItem(textItem);
    qDebug() << "PageGraphicsScene: Added text frame via public method at" << pos;
    // The connections for editing signals are now handled by the overridden addItem
    clearSelection();
    return textItem;
}

// Implementation of addMathFrame for external use (e.g., loading from file)
PageMathItem* PageGraphicsScene::addMathFrame(const QPointF &pos) {
    PageMathItem *mathItem = new PageMathItem(m_data);
    mathItem->setPos(pos);
    addItem(mathItem);
    qDebug() << "PageGraphicsScene::addMathFrame: Added math frame via public method at" << pos;
    // The connections for editing signals are now handled by the overridden addItem
    clearSelection();
    return mathItem;
}

// Implementation of addDiagramFrame for external use (e.g., loading from file)
PageDiagramItem* PageGraphicsScene::addDiagramFrame(const QPointF &pos) {
    PageDiagramItem *diagramItem = new PageDiagramItem(m_data);
    diagramItem->setPos(pos);
    addItem(diagramItem);
    qDebug() << "PageGraphicsScene::addDiagramFrame: Added diagram frame via public method at" << pos;
    // The connections for editing signals are now handled by the overridden addItem
    clearSelection();
    return diagramItem;
}

// Implementation of addImageFrame for external use (e.g., loading from file)
PageImageItem* PageGraphicsScene::addImageFrame(const QPointF &pos) {
    PageImageItem *imageItem = new PageImageItem(nullptr);
    imageItem->setPos(pos);
    addItem(imageItem);
    qDebug() << "PageGraphicsScene::addImageFrame: Added image frame via public method at" << pos;
    // The connections for editing signals are now handled by the overridden addItem
    clearSelection();
    return imageItem;
}

// Helper for setting/unsetting document modification status
void PageGraphicsScene::setModified(bool modified) {
    // This function will be called by DocumentWidget once it connects to
    // PageGraphicsScene::documentContentItemsChanged.
    // So, this empty implementation is fine for now as it's a private helper.
    // The main connection that updates the document's modified state is in DocumentWidget.
    emit modifiedChanged(modified);
}

// Helper to calculate the scene rectangle based on pages.
void PageGraphicsScene::updateSceneRect() {
    if (m_pages.isEmpty()) {
        // If no pages, set a default scene rect based on the initial page size
        setSceneRect(0, 0, pageSizePx().width(), pageSizePx().height());
        //qDebug() << "PageGraphicsScene::updateSceneRect: Updated scene rect to default (no pages).";
        return;
    }

    // Calculate the bounding rectangle that encompasses all pages
    QRectF bounds = m_pages.first()->sceneBoundingRect();
    for (int i = 1; i < m_pages.size(); ++i) {
        bounds = bounds.united(m_pages.at(i)->sceneBoundingRect());
    }

    // Add some padding around the entire document area
    qreal padding = 50;
    setSceneRect(bounds.adjusted(-padding, -padding, padding, padding));
    //qDebug() << "PageGraphicsScene: Updated scene rect to" << sceneRect();
}

// Override mousePressEvent to handle clicks for adding new text frames.
void PageGraphicsScene::mousePressEvent(QGraphicsSceneMouseEvent *mouseEvent) {
    QGraphicsScene::mousePressEvent(mouseEvent); // Pass to base class for other interactions (e.g., item selection)
}

void PageGraphicsScene::mouseReleaseEvent(QGraphicsSceneMouseEvent *mouseEvent) {
    QGraphicsScene::mouseReleaseEvent(mouseEvent);
    updateNumbering(); // Headings may have been moved
}

// Override keyPressEvent to handle key presses for adding new text frames.
void PageGraphicsScene::keyPressEvent(QKeyEvent *keyEvent) {
    
    const bool altPressed = keyEvent->modifiers() & Qt::AltModifier;
    const bool shiftPressed = keyEvent->modifiers() & Qt::ShiftModifier;
    const bool ctrlPressed = keyEvent->modifiers() & Qt::ControlModifier;
    Q_UNUSED(altPressed); Q_UNUSED(ctrlPressed);
    
    
    // If 'T' key is pressed and no item has focus, add a new text frame
    if (keyEvent->key() == Qt::Key_T && (keyEvent->modifiers() & Qt::ControlModifier) && !focusItem()) {
        insertTextFrame(); // The scene cursor hiding is handled by insertTextFrame
        keyEvent->accept();
        return;
    }
    if (keyEvent->key() == Qt::Key_M && (keyEvent->modifiers() & Qt::ControlModifier) && !focusItem()) {
        insertMathFrame(); // The scene cursor hiding is handled by insertMathFrame now
        keyEvent->accept();
        return;
    }
    if (keyEvent->key() == Qt::Key_D && (keyEvent->modifiers() & Qt::ControlModifier) && !focusItem()) {
        insertDiagramFrame(); // The scene cursor hiding is handled by insertMathFrame now
        keyEvent->accept();
        return;
    }
    if (keyEvent->key() == Qt::Key_I && (keyEvent->modifiers() & Qt::ControlModifier) && !focusItem()) {
        insertImageFrame(); // The scene cursor hiding is handled by insertMathFrame now
        keyEvent->accept();
        return;
    }
    
    if (keyEvent->key() == Qt::Key_L && (keyEvent->modifiers() & Qt::ControlModifier) && !focusItem()) {
        insertTableOfContents();
        keyEvent->accept();
        return;
    }
    
    // A clicked diagram has the focus itself, but does not edit any text, so it can be deleted
    if (keyEvent->key() == Qt::Key_Delete && (!focusItem() || dynamic_cast<PageDiagramItem*>(focusItem()))) {
        if (shiftPressed) {
            keyEvent->accept();
        } else {
            QList<QGraphicsItem*> selected = selectedItems();
            for (QGraphicsItem* item : selected) {
                // Safely cast to PageTextItem or other deletable types
                if (PageTextItem* textItem = dynamic_cast<PageTextItem*>(item)) {
                    removeItem(textItem); // Remove from scene
                    delete textItem;       // Delete the item object
                    emit documentContentItemsChanged(); // to notify DocumentWidget that content has changed.
                }
                else if (PageMathItem* mathItem = dynamic_cast<PageMathItem*>(item)) {
                    removeItem(mathItem); // Remove from scene
                    delete mathItem;       // Delete the item object
                    emit documentContentItemsChanged(); // to notify DocumentWidget that content has changed.
                }
                else if (PageDiagramItem* diagramItem = dynamic_cast<PageDiagramItem*>(item)) {
                    removeItem(diagramItem); // Remove from scene
                    delete diagramItem;      // Delete the item object
                    emit documentContentItemsChanged(); // to notify DocumentWidget that content has changed.
                }
                else if (PageImageItem* imageItem = dynamic_cast<PageImageItem*>(item)) {
                    removeItem(imageItem); // Remove from scene
                    delete imageItem;      // Delete the item object
                    emit documentContentItemsChanged(); // to notify DocumentWidget that content has changed.
                }
                else if (PageTocItem* tocItem = dynamic_cast<PageTocItem*>(item)) {
                    removeItem(tocItem); // Remove from scene
                    delete tocItem;      // Delete the item object
                    emit documentContentItemsChanged(); // to notify DocumentWidget that content has changed.
                }
                // Add similar checks for other custom item types you might want to delete
            }
            updateNumbering();
            keyEvent->accept(); // Mark the event as handled
        }
    }
    
    // Only handle key events if the scene cursor is intended to be visible
    // (i.e., scene has focus and no text item is being edited).
    if (m_cursorItem && m_sceneCursorShouldBeVisible) {
        QPointF currentCursorPos = m_cursorItem->pos();
        QPointF newCursorPos = currentCursorPos;
        QSizeF pageSize = pageSizePx(); // Get page size in pixels
        qDebug() << "PageGraphicsScene::keyPressEvent: currentCursorPos = " << currentCursorPos;
        // Calculate current scene boundaries based on existing pages
        qreal sceneTop = 0; // Top of the first page
        qreal sceneBottom = pageCount() * pageSize.height(); // Bottom of the last page
        qreal pageLeft = 0; // Left edge of the page (assuming content starts at X=0)
        qreal pageRight = pageSize.width(); // Right edge of the page
        
        if (keyEvent->key() == Qt::Key_Up) {
                newCursorPos.setY(currentCursorPos.y() - lineStep());
                // Clamp to top of first page (Y=0)
                newCursorPos.setY(qMax(sceneTop, newCursorPos.y()));
                setCursorPosition(newCursorPos);
                emit cursorMoved(newCursorPos, m_cursorHeight);
                keyEvent->accept(); // Mark event as handled.
                return; // Return after base call
        }
        else if (keyEvent->key() == Qt::Key_Down) {
                newCursorPos.setY(currentCursorPos.y() + lineStep());
                // Clamp to bottom of last page (accounting for cursor height)
                newCursorPos.setY(qMin(sceneBottom - m_cursorHeight, newCursorPos.y()));
                setCursorPosition(newCursorPos);
                emit cursorMoved(newCursorPos, m_cursorHeight);
                keyEvent->accept(); // Mark event as handled.
                return; // Return after base call
        }
        else if (keyEvent->key() == Qt::Key_Left) {
                newCursorPos.setX(currentCursorPos.x() - lineStep()); // Move horizontally by line height
                // Clamp to left edge of current page
                newCursorPos.setX(qMax(pageLeft, newCursorPos.x()));
                setCursorPosition(newCursorPos);
                emit cursorMoved(newCursorPos, m_cursorHeight);
                keyEvent->accept(); // Mark event as handled.
                return; // Return after base call
        }
        else if (keyEvent->key() == Qt::Key_Right) {
                newCursorPos.setX(currentCursorPos.x() + lineStep()); // Move horizontally by line height
                // Clamp to right edge of current page
                newCursorPos.setX(qMin(pageRight, newCursorPos.x()));
                setCursorPosition(newCursorPos);
                emit cursorMoved(newCursorPos, m_cursorHeight);
                keyEvent->accept(); // Mark event as handled.
                return; // Return after base call
        }
        else if (keyEvent->key() == Qt::Key_Return || keyEvent->key() == Qt::Key_Enter) {  // Handles Numpad Enter key and normal Return key
            // Move cursor down by LINE_HEIGHT
            newCursorPos.setY(currentCursorPos.y() + lineStep());
            
            qreal lowestItemBottom = 0; // Track the lowest point of any item after potential moves
            // Iterate through all text items and shift those below the cursor
            for (QGraphicsItem* item : items()) { // Assuming you have or will add textFrames() helper
                // Check if the item's top is below or at the original cursor Y position.
                // A small tolerance (e.g., -1) might be needed for floating point precision.
                // Child items (e.g. the titles of a diagram) move together with their parent.
                if(!itemIsPageA4Item(item) && !item->parentItem()) {
                    qDebug() << "PageGraphicsScene::keyPressEvent: downshifting item " << item;
                    if (item->sceneBoundingRect().top() >= currentCursorPos.y() - 1) {
                        item->setPos(item->pos().x(), item->pos().y() + lineStep());
                    }
                    // Update the lowest item's bottom after its potential move
                    if (item->sceneBoundingRect().bottom() > lowestItemBottom && !itemIsPageA4Item(item)) {
                        lowestItemBottom = item->sceneBoundingRect().bottom();
                    }
                }
            }
            
            // Determine the effective lowest point that needs to be contained within pages.
            // This is the maximum of the lowest shifted item's bottom or the new cursor position's bottom.
            qreal effectiveLowestY = qMax(lowestItemBottom, m_cursorItem->pos().y() + m_cursorHeight);
            
            // Add new pages if required to accommodate the new lowest position
            int currentPageCount = pageCount();
            int requiredPages = qCeil(effectiveLowestY / pageSize.height());
            
            // Ensure at least one page is present if content exists but doesn't fill a full page
            if (requiredPages == 0 && effectiveLowestY > 0) {
                requiredPages = 1;
            } else if (effectiveLowestY <= 0) { // No items, or all moved up out of view
                requiredPages = currentPageCount; // Don't reduce page count
            }
            
            while (currentPageCount < requiredPages) {
                addA4Page(); // Call your scene's method to add a new page.
                currentPageCount++; // Increment count to reflect the new page.
                qDebug() << "PageGraphicsScene: Added new page due to RETURN key. Total pages:" << currentPageCount;
            }
            setCursorPosition(newCursorPos);
            updateNumbering();
            // Update the scene's bounding rectangle to reflect moved items and new pages.
            updateSceneRect();
            // Emit signal to notify MainWindow that document content has changed (for modified flag).
            emit documentContentItemsChanged();
            emit cursorMoved(newCursorPos, m_cursorHeight);
            keyEvent->accept(); // Mark event as handled.
            return;
        }
        else {
            // For other keys, pass to the base class's keyPressEvent for default behavior.
            QGraphicsScene::keyPressEvent(keyEvent);
            return; // Return after base call
        }
        // Apply new cursor position for arrow keys if the event was an arrow key
//        keyEvent->accept(); // Mark arrow key event as handled
//        return;
    }
    
    
    QGraphicsScene::keyPressEvent(keyEvent); // Pass to base class for other interactions
}

void PageGraphicsScene::insertFrames(const QList<QGraphicsItem*> &copiedItems) {
    QList<QGraphicsItem*> newItems;
    
    qreal minX = std::numeric_limits<qreal>::max(),
          minY = std::numeric_limits<qreal>::max();
          
    for (QGraphicsItem *item : copiedItems) {
        if (!item) continue;
        if (item->pos().x()<minX) minX = item->pos().x();
        if (item->pos().y()<minY) minY = item->pos().y();
    }
    
    qreal xShift = m_cursorItem->pos().x() - minX;
    qreal yShift = m_cursorItem->pos().y() - minY;
    
    for (QGraphicsItem *item : copiedItems) {
        if (!item) continue;
        
        const int type = item->type();
        
        if (type == PageTextItem::Type) {
            PageTextItem *original = qgraphicsitem_cast<PageTextItem *>(item);
            if (!original) continue;
            QJsonObject object = original->toJson();
            PageTextItem *copy = PageTextItem::fromJson(object);
            if (!copy) continue;
            addItem(copy);
            copy->setPos(copy->pos().x() + xShift, copy->pos().y() + yShift);
            newItems.append(copy);
        } else if (type == PageMathItem::Type) {
            PageMathItem *original = qgraphicsitem_cast<PageMathItem *>(item);
            if (!original) continue;
            if (original->getIsInDiagramTitle()) continue; // units in diagram titles are taken care of from within json
            QJsonObject object = original->toJson();
            PageMathItem *copy = PageMathItem::fromJson(object, m_data);
            if (!copy) continue;
            addItem(copy);
            copy->setPos(copy->pos().x() + xShift, copy->pos().y() + yShift);
            copy->updateLayout();
            newItems.append(copy);
        } else if (type == PageDiagramItem::Type) {
            PageDiagramItem *original = qgraphicsitem_cast<PageDiagramItem *>(item);
            if (!original) continue;
            QJsonObject object = original->toJson();
            PageDiagramItem *copy = PageDiagramItem::fromJson(object, m_data);
            if (!copy) continue;
            addItem(copy);
            copy->setPos(copy->pos().x() + xShift, copy->pos().y() + yShift);
            newItems.append(copy);
        }
        else if (type == PageImageItem::Type)
        {
            PageImageItem *original = qgraphicsitem_cast<PageImageItem *>(item);
            if (!original) continue;
            QJsonObject object = original->toJson();
            PageImageItem *copy = new PageImageItem();
            if (!copy->fromJson(object)) {
                delete copy;
                continue;
            }
            addItem(copy);
            copy->setPos(copy->pos().x() + xShift, copy->pos().y() + yShift);
            newItems.append(copy);
        } else if (type == PageTocItem::Type) {
            PageTocItem *copy = PageTocItem::fromJson(static_cast<PageTocItem*>(item)->toJson());
            addItem(copy);
            copy->setPos(copy->pos().x() + xShift, copy->pos().y() + yShift);
            newItems.append(copy);
        }
    }
    
    // Replace selection with the newly created copies.
    clearSelection();
    /*
    for (QGraphicsItem *item : newItems) {
        item->setSelected(true);
    }
    */
}

// Handle scene gaining focus
void PageGraphicsScene::focusInEvent(QFocusEvent *event) {
    QGraphicsScene::focusInEvent(event); // Call base class
    // If no item specifically has focus, then the scene itself has focus for input
    if (this->focusItem() == nullptr) {
        m_sceneCursorShouldBeVisible = true;
        m_cursorItem->setVisible(true); // Make it immediately visible
        //qDebug() << "PageGraphicsScene::focusInEvent: Scene gained focus, cursor set to be visible.";
        //compute();
    }
}

// Handle scene losing focus
void PageGraphicsScene::focusOutEvent(QFocusEvent *event) {
    QGraphicsScene::focusOutEvent(event); // Call base class
    m_sceneCursorShouldBeVisible = false;
    m_cursorItem->setVisible(false); // Hide immediately
    //qDebug() << "PageGraphicsScene::focusOutEvent: Scene lost focus, cursor hidden.";
}

// Slot to hide the scene cursor when a text item starts editing
void PageGraphicsScene::onItemEditingStarted() {
    if (m_cursorItem) {
        m_sceneCursorShouldBeVisible = false; // Intend to hide
        m_cursorItem->setVisible(false);      // Hide immediately
        qDebug() << "PageGraphicsScene::onItemEditingStarted: Hidden scene cursor (text editing started).";
    }
}

// Slot to show the scene cursor when a text item finishes editing
void PageGraphicsScene::onItemEditingFinished() {
    if (m_cursorItem) {
        // Only show if no other item is currently editing.
        bool anotherItemIsEditing = false;
        for (QGraphicsItem* item : items()) {
            if (PageTextItem* textItem = dynamic_cast<PageTextItem*>(item)) {
                if (textItem->textInteractionFlags() == Qt::TextEditorInteraction) {
                    anotherItemIsEditing = true;
                    break;
                }
            }
            if (PageMathItem* mathItem = dynamic_cast<PageMathItem*>(item)) {
                if (mathItem->isEditing()) {
                    anotherItemIsEditing = true;
                    break;
                }
            }
        }

        // Only make the scene cursor visible if no other item is editing AND the scene still has focus
        if (!anotherItemIsEditing && this->focusItem() == nullptr) {
            m_sceneCursorShouldBeVisible = true; // Intend to show
            m_cursorItem->setVisible(true); // Make it immediately visible
            // The timer will handle blinking it on/off.
            qDebug() << "PageGraphicsScene::onItemEditingFinished: Scene cursor set to be visible (text editing finished, scene focus).";
        } else {
            // If another item is editing OR scene lost focus, ensure the scene cursor remains hidden
            m_sceneCursorShouldBeVisible = false;
            m_cursorItem->setVisible(false);
            qDebug() << "PageGraphicsScene::onItemEditingFinished: Another item is editing OR scene lost focus, scene cursor remains hidden.";
        }
    }
}

void PageGraphicsScene::handleFocusChange(QGraphicsItem* newFocus, QGraphicsItem* oldFocus, Qt::FocusReason reason) {
    Q_UNUSED(oldFocus);
    Q_UNUSED(reason);
    
    if (newFocus) {
        // An item has gained focus, so hide the scene cursor
        m_sceneCursorShouldBeVisible = false;
        m_cursorItem->setVisible(false);
    } else {
        // No item has focus, so show the scene cursor
        m_sceneCursorShouldBeVisible = true;
        m_cursorItem->setVisible(true);
        // Compute the document
        compute();
    }
}

void PageGraphicsScene::compute() {
qDebug() << "PageGraphicsScene::compute: Starting computation of whole document.";
    m_data->clear(); // delete all previous calculations
    QList<PageMathItem*> temporaryNotComputed;
    for (PageMathItem* item: mathFrames()) {
        // Before computing a new item, try all the previos items that had an error if they compute now:
        for(int64_t i = temporaryNotComputed.length()-1; i >=0; i--) {
            PageMathItem* retryItem = temporaryNotComputed.at(i);
            Data *tmpData = new Data();
            tmpData->deepCopy(m_data); // cash the m_data if the item computation fails
            
            retryItem->compute();
            if (!retryItem->hasErrorMessages()) {
                temporaryNotComputed.removeAt(i);
            } else {
                m_data->deepCopy(tmpData); // reset the m_data to the cashed state
            }
            delete tmpData;
        }
        
        // Compute new item:
        Data *tmpData = new Data();
        tmpData->deepCopy(m_data); // cash the m_data if the item computation fails
        
        item->compute();
        
        // if the new item had an error when computing, add it to the list of items to try again:
        if (item->hasErrorMessages()) {
            temporaryNotComputed.append(item);
            m_data->deepCopy(tmpData); // reset the m_data to the cashed state
        }
        delete tmpData;
    }
    
    // After all items have been computed once, there may be items left
    // that had errors which might be able to compute now:
    bool numberOfTemporaryNotComputedItemsIsDropping = true;
    while(numberOfTemporaryNotComputedItemsIsDropping) {
        int64_t numberOfTemporaryNotComputedItems = temporaryNotComputed.length();
        for(int64_t i = temporaryNotComputed.length()-1; i >=0; i--) {
            PageMathItem* retryItem = temporaryNotComputed.at(i);
            retryItem->compute();
            if (!retryItem->hasErrorMessages()) {
                temporaryNotComputed.removeAt(i);
            }
        }
        if ( numberOfTemporaryNotComputedItems <= temporaryNotComputed.length() )
            numberOfTemporaryNotComputedItemsIsDropping = false;
    }
    
    for (PageDiagramItem* item: diagramFrames()) {
        item->refresh();
    }
    
    updateNumbering();
}
