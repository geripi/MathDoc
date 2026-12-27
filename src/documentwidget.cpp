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

// documentwidget.cpp
#include "documentwidget.h"
#include "mainwindow.h"

#include <QVBoxLayout> // For arranging widgets vertically
#include <QDebug>
#include <QJsonParseError> // For JSON parsing errors
#include <QTextStream> // For writing text to file
#include <QFile>       // For file operations
#include <QPdfWriter>
#include <QPainter>
#include <QPageSize>
#include <QPageLayout>
#include <QFileInfo>
#include <QSaveFile>
#include <QDateTime>
#include <QStatusBar>
#include <QTimer>
#include <QApplication>
#include <QDir>
#include <QLocale>
#include <QPushButton>
#include <QRegularExpression>

// Constructor for DocumentWidget.
DocumentWidget::DocumentWidget(MainWindow *mainWindow, QWidget *parent, const QString &filePath)
    : QWidget(parent), m_MainWindow(mainWindow), m_filePath(filePath), m_isModified(false) { // Initialize m_isModified
    // Create a new PageGraphicsScene and PageGraphicsView.
    m_data = new Data(this);
    m_graphicsScene = new PageGraphicsScene(m_MainWindow, m_data, this); // Scene is created here
    m_graphicsView = new PageGraphicsView(m_graphicsScene, m_data, this); // View is created here

    // Set the layout for the widget. QVBoxLayout arranges widgets in a column.
    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->addWidget(m_graphicsView); // Add the graphics view to the layout
    layout->setContentsMargins(0, 0, 0, 0); // Remove margins around the view

    // If a file path is provided, try to load the document.
    if (!m_filePath.isEmpty()) {
        load();
    } else {
        // For a new, unsaved document, clear content (which adds one page) and set modified to false.
        m_graphicsScene->clearContent(); // Now calls the implemented clearContent
        setModified(false); // Explicitly set modified to false
    }
    // Connect to the specific signal from PageGraphicsScene when its content items change
    connect(m_graphicsScene, &PageGraphicsScene::documentContentItemsChanged,
        this, &DocumentWidget::onDocumentContentItemsChanged); // Rename onSceneChanged to something more specific
    // Connect the cursorMoved signal from the scene to a slot in DocumentWidget
    connect(m_graphicsScene, &PageGraphicsScene::cursorMoved,
        this, &DocumentWidget::onCursorMoved);
    
    m_autosavePool.setMaxThreadCount(1);
    QTimer *autosaveTimer = new QTimer(this);
    connect(autosaveTimer, &QTimer::timeout, this, &DocumentWidget::autosave);
    autosaveTimer->start(AUTOSAVE_INTERVAL_MS);
    qDebug() << "DocumentWidget constructor:" << this << "Path:" << m_filePath << "Modified:" << isModified();
}

DocumentWidget::~DocumentWidget() {
    m_autosavePool.waitForDone();
    for (const QString &file : std::as_const(m_autosaveFiles)) {
        QFile::remove(file);
    }
}

// Returns true if the document has been modified since the last save.
bool DocumentWidget::isModified() const {
    return m_isModified; // Return the internal flag
}

// Sets the file path for the document.
void DocumentWidget::setFilePath(const QString &path) {
    if (m_filePath != path) { // Only update if path is different
        m_filePath = path;
        // After setting a new path, the document is considered "saved" to that path
        // until further modifications.
        //setModified(false); // Clear the modified flag
        qDebug() << "DocumentWidget setFilePath:" << this << "New Path:" << m_filePath << "Modified:" << isModified();
    }
}

// Clears the modified flag of the document.
void DocumentWidget::setModified(bool modified) {
    if (modified) m_changedSinceAutosave = true;
    if (m_isModified != modified) { // Only emit if state actually changes
        m_isModified = modified; // Set the internal flag
        // Emit the contentModified signal to notify parent widgets (e.g., MdiTabbedDocumentArea)
        // so they can update the tab title (add/remove '*').
        emit contentModified();
        qDebug() << "DocumentWidget setModified:" << this << "to" << modified;
    }
}

// Saves the document to its current file path.
bool DocumentWidget::save() {
    if (m_filePath.isEmpty()) {
        qDebug() << "DocumentWidget save: No file path set for" << this;
        return false; // This case should be handled by a "Save As" dialog in the main window.
    }
    
    QSaveFile file(m_filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
        QMessageBox::warning(this, "MathDoc",
                             QString("Could not write to file %1:\n%2")
                                 .arg(m_filePath, file.errorString()));
        qDebug() << "DocumentWidget save: Failed to open file" << m_filePath << ":" << file.errorString();
        return false;
    }
    
    // Set the guard flag BEFORE starting the save logic
    m_isSaving = true;
    qDebug() << "DocumentWidget save: Setting m_isSaving to true.";
    
    // Serialize document content to JSON
    QJsonObject docObject;
    docObject["frames"] = framesToJson(true);
    
    QJsonDocument jsonDoc(docObject);
    QByteArray jsonData = jsonDoc.toJson(QJsonDocument::Indented);
    // Write serialized data
    if (file.write(jsonData) != jsonData.size()) {
        QMessageBox::warning(this, "MathDoc", QString("Could not write to file %1:\n%2").arg(m_filePath, file.errorString()));
        qDebug() << "DocumentWidget save: Failed to write" << m_filePath << ":" << file.errorString();
        file.cancelWriting();
        m_isSaving = false;
        return false;
    }
    
    // Commit the temporary file, replacing the original file
    if (!file.commit()) {
        QMessageBox::warning(this, "MathDoc", QString("Could not save file %1:\n%2").arg(m_filePath, file.errorString()));
        qDebug() << "DocumentWidget save: Failed to commit"
        << m_filePath << ":" << file.errorString();
        m_isSaving = false;
        return false;
    }
    
    setModified(false); // Clear the modified flag after saving
    m_isSaving = false; // Reset the guard flag AFTER marking as unmodified
    qDebug() << "DocumentWidget save: Setting m_isSaving to false.";
    qDebug() << "DocumentWidget save: Successfully saved" << m_filePath << "Modified:" << isModified();
    return true;
}

QJsonArray DocumentWidget::framesToJson(bool withImages) const {
    QJsonArray framesArray;
    // Iterate through all PageTextItems in the scene and serialize their properties
    for (PageTextItem* frame : m_graphicsScene->textFrames()) {
        framesArray.append(frame->toJson());
    }
    for (PageMathItem* frame : m_graphicsScene->mathFrames()) {
        if (!frame->getIsInDiagramTitle()) {
            framesArray.append(frame->toJson());
        }
    }
    for (PageDiagramItem* frame : m_graphicsScene->diagramFrames()) {
        framesArray.append(frame->toJson());
    }
    for (PageTocItem* frame : m_graphicsScene->tocFrames()) {
        framesArray.append(frame->toJson());
    }
    for (PageImageItem* frame : m_graphicsScene->imageFrames()) {
        framesArray.append(frame->toJson(withImages));
    }
    return framesArray;
}

void DocumentWidget::autosave() {
    // A document without a file has no place for the copies yet. If the last autosave
    // is still being written (e.g. on a slow network drive), try again next time.
    if (!m_changedSinceAutosave || m_filePath.isEmpty() || m_autosavePool.activeThreadCount() > 0) return;
    m_changedSinceAutosave = false;
    
    const QFileInfo info(m_filePath);
    const QString copyPath = info.absolutePath() + "/" + info.completeBaseName() + ".autosave-"
        + QDateTime::currentDateTime().toString("yyyy-MM-dd_HH-mm-ss") + ".mad";
    
    // The items may only be read here in the GUI thread. This takes less than a millisecond,
    // everything slow (encoding images, writing) is done in the background.
    const QJsonArray frames = framesToJson(false);
    QList<QImage> images;
    for (PageImageItem *item : m_graphicsScene->imageFrames()) {
        images.append(item->image());
    }
    
    m_autosavePool.start([this, copyPath, frames, images]() {
        QJsonArray framesArray = frames;
        QHash<qint64, QString> encodedImages;
        const qsizetype firstImage = framesArray.size() - images.size();
        for (qsizetype i = 0; i < images.size(); ++i) {
            const QImage &image = images.at(i);
            if (image.isNull()) continue;
            QString encoded = m_autosaveImages.value(image.cacheKey());
            if (encoded.isEmpty()) encoded = PageImageItem::encodeImage(image);
            encodedImages.insert(image.cacheKey(), encoded);
            
            QJsonObject frame = framesArray.at(firstImage + i).toObject();
            frame["image"] = encoded;
            framesArray.replace(firstImage + i, frame);
        }
        m_autosaveImages = encodedImages;
        
        QJsonObject docObject;
        docObject["frames"] = framesArray;
        const QByteArray jsonData = QJsonDocument(docObject).toJson(QJsonDocument::Indented);
        
        QSaveFile file(copyPath);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Text)
            || file.write(jsonData) != jsonData.size() || !file.commit()) {
            const QString error = file.errorString();
            QMetaObject::invokeMethod(this, [this, error]() { onAutosaveFailed(error); }, Qt::QueuedConnection);
            return;
        }
        
        // Old copies are only removed after the new one has been written successfully
        m_autosaveFiles.append(copyPath);
        while (m_autosaveFiles.size() > AUTOSAVE_MAX_COPIES) {
            QFile::remove(m_autosaveFiles.takeFirst());
        }
    });
}

void DocumentWidget::onAutosaveFailed(const QString &error) {
    m_changedSinceAutosave = true; // Try again next time
    m_MainWindow->statusBar()->showMessage(tr("Autosave failed: %1").arg(error), 10000);
}

QHash<PageMathItem*, QString> DocumentWidget::formulaResults() const {
    QHash<PageMathItem*, QString> results;
    for (PageMathItem *item : m_graphicsScene->mathFrames()) {
        const MathVariable value = item->rootMathLeaf()->getValue();
        QString text = item->rootMathLeaf()->getResult() + value.unitString();
        for (qreal number : value.values()) {
            text += " " + QString::number(number, 'g', 12);
        }
        results.insert(item, text);
    }
    return results;
}

qsizetype DocumentWidget::alignToGrid() {
    const bool wasModified = isModified();
    m_graphicsScene->compute();
    const QHash<PageMathItem*, QString> oldResults = formulaResults();
    
    const QHash<QGraphicsItem*, QPointF> oldPositions = m_graphicsScene->alignToGrid();
    if (oldPositions.isEmpty()) return 0;
    
    // Formulas are computed from top to bottom and from left to right,
    // so moving them can change the results.
    m_graphicsScene->compute();
    const QHash<PageMathItem*, QString> newResults = formulaResults();
    int changedResults = 0;
    for (auto it = newResults.constBegin(); it != newResults.constEnd(); ++it) {
        if (oldResults.value(it.key()) != it.value()) ++changedResults;
    }
    if (changedResults == 0) return oldPositions.size();
    
    QMessageBox box(QMessageBox::Warning, "MathDoc",
                    tr("Aligning the items changed the results of %1 formulas.").arg(changedResults),
                    QMessageBox::NoButton, this);
    box.setInformativeText(tr("Formulas are computed from top to bottom and from left to right. "
                              "Some of them are now computed in a different order."));
    QPushButton *undoButton = box.addButton(tr("Undo"), QMessageBox::RejectRole);
    box.addButton(tr("Keep"), QMessageBox::AcceptRole);
    box.setDefaultButton(undoButton);
    box.setEscapeButton(undoButton);
    box.exec();
    if (box.clickedButton() != undoButton) return oldPositions.size();
    
    m_graphicsScene->restorePositions(oldPositions);
    m_graphicsScene->compute();
    setModified(wasModified);
    return 0;
}

QStringList DocumentWidget::leftoverCopies() const {
    // The copies of a document that is open in another partition are still in use
    const QWidgetList widgets = QApplication::allWidgets();
    for (QWidget *widget : widgets) {
        DocumentWidget *other = qobject_cast<DocumentWidget*>(widget);
        if (other && other != this && !other->filePath().isEmpty()
            && QFileInfo(other->filePath()) == QFileInfo(m_filePath)) return {};
    }
    
    const QFileInfo info(m_filePath);
    const QRegularExpression pattern(QRegularExpression::anchoredPattern(
        QRegularExpression::escape(info.completeBaseName())
        + "\\.autosave-\\d{4}-\\d{2}-\\d{2}_\\d{2}-\\d{2}-\\d{2}\\.mad"));
    
    const QDir dir = info.absoluteDir();
    QStringList copies;
    for (const QString &name : dir.entryList(QDir::Files, QDir::Name)) {
        if (pattern.match(name).hasMatch()) copies.append(dir.absoluteFilePath(name));
    }
    return copies;
}

void DocumentWidget::checkForLeftoverCopies() {
    const QStringList copies = leftoverCopies();
    if (copies.isEmpty()) return;
    
    const QFileInfo file(m_filePath);
    const QFileInfo newest(copies.last());
    const bool copyIsNewer = newest.lastModified() > file.lastModified();
    auto timeText = [](const QFileInfo &info) {
        return QLocale().toString(info.lastModified(), QLocale::ShortFormat);
    };
    
    QMessageBox box(QMessageBox::Question, "MathDoc",
                    tr("There are autosaved copies of \"%1\". MathDoc was probably not closed normally.")
                        .arg(file.fileName()),
                    QMessageBox::NoButton, this);
    box.setInformativeText(tr("Newest copy: %1\nFile last saved: %2\n\n%3")
        .arg(timeText(newest), timeText(file),
             copyIsNewer ? tr("Do you want to restore the newest copy? The file itself only changes when you save.")
                         : tr("The file is newer than the copies, so you probably do not need them.")));
    QPushButton *restoreButton = box.addButton(tr("Restore"), QMessageBox::AcceptRole);
    QPushButton *deleteButton = box.addButton(tr("Delete copies"), QMessageBox::DestructiveRole);
    QPushButton *laterButton = box.addButton(tr("Not now"), QMessageBox::RejectRole);
    box.setDefaultButton(copyIsNewer ? restoreButton : laterButton);
    box.setEscapeButton(laterButton);
    box.exec();
    
    if (box.clickedButton() == deleteButton) {
        for (const QString &copy : copies) {
            QFile::remove(copy);
        }
    } else if (box.clickedButton() == restoreButton && load(copies.last())) {
        setModified(true); // The restored content is not in the file yet
        // From now on the copies are treated like those of this session
        m_autosavePool.waitForDone();
        m_autosaveFiles = copies + m_autosaveFiles;
    }
}

// Exports the document as PDF.
bool DocumentWidget::exportPDF(const QString &filePath) {
    if (filePath.isEmpty()) {
        qDebug() << "DocumentWidget exportPDF: No file path specified.";
        return false;
    }
    
    QPdfWriter pdf(filePath);
    
    // A4 page, portrait orientation.
    pdf.setPageSize(QPageSize(QPageSize::A4));
    pdf.setPageOrientation(QPageLayout::Portrait);
    
    // Use a reasonable PDF resolution.
    pdf.setResolution(96);
    
    QPainter painter(&pdf);
    
    if (!painter.isActive()) {
        qDebug() << "DocumentWidget exportPDF: Could not start PDF painter.";
        return false;
    }
    
    // Without focus, neither the cursor of the scene nor the cursor and the highlighting
    // of an edited item are drawn. This is the same as switching to another window.
    const bool hadFocus = m_graphicsScene->hasFocus();
    QFocusEvent focusOut(QEvent::FocusOut);
    QCoreApplication::sendEvent(m_graphicsScene, &focusOut);
    
    /*
     * Save the current selection because exporting should not change
     * the user's selection state.
     */
    QList<QGraphicsItem *> selectedItems = m_graphicsScene->selectedItems();
    
    m_graphicsScene->clearSelection();
    const QSizeF pageSize = m_graphicsScene->pageSizePx();
    const int pageCount = m_graphicsScene->pageCount();
    
    for (PageA4Item *page : m_graphicsScene->getPages())
        page->hide();
    
    for (int page = 0; page < pageCount; ++page)
    {
        if (page > 0)
            pdf.newPage();
        
        // Scene rectangle corresponding to this A4 page.
        const QRectF sourceRect(0.0, page * pageSize.height(), pageSize.width(), pageSize.height());
        
        // Render the scene page into the entire PDF page.
        const QRectF targetRect = painter.viewport();
        
        m_graphicsScene->render(&painter, targetRect, sourceRect, Qt::KeepAspectRatio);
        
        // The pages with their numbers are hidden, so the number is drawn with the scaling of render()
        const qreal scale = qMin(targetRect.width() / pageSize.width(), targetRect.height() / pageSize.height());
        painter.save();
        painter.translate(targetRect.topLeft());
        painter.scale(scale, scale);
        PageA4Item::paintPageNumber(&painter, QRectF(QPointF(0.0, 0.0), pageSize),
                                    QString("%1/%2").arg(page + 1).arg(pageCount));
        painter.restore();
    }
    
    painter.end();
    
    for (PageA4Item *page : m_graphicsScene->getPages())
        page->show();
    
    // Restore the selection.
    for (QGraphicsItem *item : selectedItems) {
        if (item)
            item->setSelected(true);
    }
    
    if (hadFocus) {
        QFocusEvent focusIn(QEvent::FocusIn);
        QCoreApplication::sendEvent(m_graphicsScene, &focusIn);
    }
    
    qDebug() << "DocumentWidget exportPDF: Successfully exported" << filePath;
    
    return true;
}
// Loads the document from its current file path.
bool DocumentWidget::load(const QString &sourcePath) {
    if (m_filePath.isEmpty()) {
        qDebug() << "DocumentWidget load: No file path set for" << this;
        return false;
    }

    const QString path = sourcePath.isEmpty() ? m_filePath : sourcePath;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QMessageBox::warning(this, "MathDoc",
                             QString("Could not read file %1:\n%2")
                                 .arg(path, file.errorString()));
        qDebug() << "DocumentWidget load: Failed to open file" << path << ":" << file.errorString();
        return false;
    }

    QByteArray jsonData = file.readAll();
    file.close();

    QJsonParseError parseError;
    QJsonDocument jsonDoc = QJsonDocument::fromJson(jsonData, &parseError);

    if (parseError.error != QJsonParseError::NoError) {
        QMessageBox::warning(this, "MathDoc",
                             QString("Error parsing document %1:\n%2")
                                 .arg(path, parseError.errorString()));
        qDebug() << "DocumentWidget load: JSON parse error for" << path << ":" << parseError.errorString();
        return false;
    }

    if (!jsonDoc.isObject()) {
        QMessageBox::warning(this, "MathDoc",
                             QString("Invalid document format for %1: Expected JSON object.")
                                 .arg(path));
        qDebug() << "DocumentWidget load: Invalid JSON format for" << path;
        return false;
    }

    QJsonArray itemsArray = jsonDoc.array();
    /*
    m_graphicsScene->clearContent(); // Clear existing content before loading new
    
    for (const QJsonValue &itemValue : itemsArray) {
        QJsonObject itemObject = itemValue.toObject();
        int type = itemObject["type"].toInt();
        
        if (type == PageTextItem::Type) {
            PageTextItem* textItem = PageTextItem::fromJson(itemObject);
            m_graphicsScene->addItem(textItem);
        } else if (type == PageMathItem::Type) { //
            PageMathItem* mathItem = PageMathItem::fromJson(itemObject, m_data); //
            m_graphicsScene->addItem(mathItem); //
        } else if (type == PageA4Item::Type) {
            // A4 Pages are created automatically, so we skip these
        }
    }*/
    
    m_graphicsScene->clearContent(); // Clear existing content before loading new

    QJsonObject docObject = jsonDoc.object();
    if (docObject.contains("frames") && docObject["frames"].isArray()) {
        QJsonArray framesArray = docObject["frames"].toArray();
        for (const QJsonValue &value : framesArray) {
            QJsonObject frameObject = value.toObject();
            int type = frameObject["type"].toInt();
            
            if (type == PageTextItem::Type) {
                PageTextItem* textItem = PageTextItem::fromJson(frameObject);
                m_graphicsScene->addItem(textItem);
            } else if (type == PageMathItem::Type) { //
                bool isInDiagramTitle = frameObject["isInDiagramTitle"].toBool();
                if (!isInDiagramTitle) {
                    PageMathItem* mathItem = PageMathItem::fromJson(frameObject, m_data); //
                    m_graphicsScene->addItem(mathItem); //
                    mathItem->updateLayout();
                }
            } else if (type == PageDiagramItem::Type) { //
                PageDiagramItem* diagramItem = PageDiagramItem::fromJson(frameObject, m_data); //
                m_graphicsScene->addItem(diagramItem); //
            } else if (type == PageTocItem::Type) {
                m_graphicsScene->addItem(PageTocItem::fromJson(frameObject));
            } else if (type == PageImageItem::Type) { //
                PageImageItem *imageItem = new PageImageItem();
                if (imageItem->fromJson(frameObject)) {
                    m_graphicsScene->addItem(imageItem);
                } else {
                    delete imageItem;
                }
            }
        }
    }
    
    // lowestY based on the bottom of the current item
    // Use sceneBoundingRect().bottom() for the actual bottom edge
    qreal lowestY = -1.0; // Track the lowest Y coordinate of any loaded item
    for (auto item: m_graphicsScene->textFrames()) {
        if (item->sceneBoundingRect().bottom() > lowestY) {
            lowestY = item->sceneBoundingRect().bottom();
        }
    }
    for (auto item: m_graphicsScene->mathFrames()) {
        if (item->sceneBoundingRect().bottom() > lowestY) {
            lowestY = item->sceneBoundingRect().bottom();
        }
    }
    for (auto item: m_graphicsScene->tocFrames()) {
        if (item->sceneBoundingRect().bottom() > lowestY) {
            lowestY = item->sceneBoundingRect().bottom();
        }
    }
    
    // --- Page Creation (Bottom) - After loading all items ---
    // Calculate how many pages are required to contain the lowest item.
    QSizeF pageSizePx = m_graphicsScene->pageSizePx();
    int requiredPages = std::clamp(qCeil(lowestY / pageSizePx.height()), 1, 2000);
    
    // Ensure at least one page is present if content exists but doesn't fill a full page
    if (requiredPages == 0 && lowestY > 0) {
        requiredPages = 1;
    } else if (lowestY <= 0) { // If no items loaded or lowestY is zero/negative, ensure at least one page is there.
        requiredPages = 1; // Always have at least one page
    }
    
    // Add new pages until the scene has enough pages to contain all loaded items.
    while (m_graphicsScene->pageCount() < requiredPages) {
        m_graphicsScene->addA4Page(); // Call your scene's method to add a new A4 page.
        qDebug() << "DocumentWidget load: Added new page. Total pages:" << m_graphicsScene->pageCount();
    }
    
    m_graphicsScene->compute();
    
    setModified(false); // Clear the modified flag after loading
    m_changedSinceAutosave = false;
    qDebug() << "DocumentWidget load: Successfully loaded" << m_filePath << "Modified:" << isModified();
    
    m_graphicsScene->clearSelection();
    
    return true;
}

// Slot called when the content of the graphics scene changes.
void DocumentWidget::onSceneChanged(const QList<QRectF> &region) {
    Q_UNUSED(region);

    // If we are currently in the process of saving, do NOT mark as modified.
    // This prevents the infinite loop.
    if (m_isSaving) {
        qDebug() << "DocumentWidget onSceneChanged: Ignoring scene change during save operation.";
        return;
    }

    setModified(true); // Mark the document as modified
    // The setModified method already emits contentModified(), so no need to emit here again.
    // emit contentModified(); // REMOVED: Redundant, setModified already does this.
    qDebug() << "DocumentWidget onSceneChanged:" << this << "Modified:" << isModified();
}

// Slot called when the content of the graphics scene (items) changes.
void DocumentWidget::onDocumentContentItemsChanged() {
    // If we are currently in the process of saving, do NOT mark as modified.
    if (m_isSaving) {
        qDebug() << "DocumentWidget onDocumentContentItemsChanged: Ignoring content change during save operation.";
        return;
    }

    setModified(true); // Mark the document as modified
    qDebug() << "DocumentWidget onDocumentContentItemsChanged:" << this << "Modified:" << isModified();
}

void DocumentWidget::onCursorMoved(const QPointF &newCursorPos, qreal cursorHeight) {
    if (m_graphicsView) {
        // Create a QRectF for the cursor's bounding box
        QRectF cursorRect(newCursorPos, QSizeF(1, cursorHeight)); // Assuming cursor is 1px wide
        m_graphicsView->ensureVisible(cursorRect, 20, 20); // Add 20px margins for padding
    }
}
