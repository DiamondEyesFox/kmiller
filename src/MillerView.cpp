#include "MillerView.h"
#include "FileOpsService.h"
#include "SymlinkItemDelegate.h"
#include <memory>
#include <QFileSystemModel>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPointer>
#include <QAbstractItemDelegate>
#include <QLineEdit>
#include <QTimer>
#include <QListView>
#include <QScrollArea>
#include <QScrollBar>
#include <QHelpEvent>
#include <QToolTip>

MillerView::MillerView(QWidget *parent) : QWidget(parent) {
    auto *outer = new QHBoxLayout(this);
    outer->setContentsMargins(0,0,0,0);
    m_scrollArea = new QScrollArea(this);
    m_scrollArea->setObjectName(QStringLiteral("millerColumnScrollArea"));
    m_scrollArea->setWidgetResizable(true);
    m_scrollArea->setFrameShape(QFrame::NoFrame);
    m_scrollArea->horizontalScrollBar()->setStyleSheet(
        "QScrollBar:horizontal { background: transparent; height: 10px; margin: 0; }"
        "QScrollBar::handle:horizontal { background: palette(shadow); min-width: 24px; border-radius: 3px; margin: 2px; }"
        "QScrollBar::handle:horizontal:hover { background: palette(mid); }"
        "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0; }"
        "QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal { background: transparent; }");
    m_scrollArea->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scrollArea->viewport()->installEventFilter(this);
    m_strip = new QWidget;
    layout = new QHBoxLayout(m_strip);
    layout->setContentsMargins(0,0,0,0);
    layout->setSpacing(0);
    layout->setSizeConstraint(QLayout::SetMinimumSize);
    m_scrollArea->setWidget(m_strip);
    // setWidget enables background filling on the content widget. Leave
    // unused column space transparent so the pane's native theme shows
    // through rather than painting the scroll area's default base color.
    m_strip->setAutoFillBackground(false);
    m_scrollArea->viewport()->setAutoFillBackground(false);
    m_scrollArea->setAutoFillBackground(false);
    outer->addWidget(m_scrollArea);
    connect(m_scrollArea->horizontalScrollBar(), &QScrollBar::rangeChanged,
            this, [this] { revealActiveColumn(); });
}

void MillerView::setRootUrl(const QUrl &url) {
    // Search/Trash belong to Pane's KIO views. Do not replace a valid chain
    // with an empty, missing or unreadable filesystem path.
    if (!url.isLocalFile()) return;
    const QString path = QDir::cleanPath(url.toLocalFile());
    if (!QDir::isAbsolutePath(path) || !QFileInfo(path).isDir()
        || !QFileInfo(path).isReadable()) return;

    // Lexical ancestry deliberately retains symlinks and mount branches.
    // Explicit path navigation retains its existing policy; interactive
    // symlink entry remains guarded by enterDirectory().
    QStringList paths{QStringLiteral("/")};
    QString prefix;
    for (const QString &part : path.split('/', Qt::SkipEmptyParts)) {
        prefix += '/' + part;
        paths.append(prefix);
    }
    int common = 0;
    while (common < columns.size() && common < paths.size()
           && columns.at(common)->property("millerPath").toString() == paths.at(common)) ++common;
    if (common > 0) pruneColumnsAfter(columns.at(common - 1));
    for (int i = common; i < paths.size(); ++i) addColumn(QUrl::fromLocalFile(paths.at(i)));
    for (int i = 0; i + 1 < paths.size(); ++i) selectBranch(columns.at(i), paths.at(i + 1));
    root = QUrl::fromLocalFile(path);
    m_activeColumn = columns.last();
    m_activeColumn->setFocus(Qt::OtherFocusReason);
    revealActiveColumn();
}

void MillerView::selectBranch(QListView *view, const QString &path) {
    // Consume after asynchronous loading if the child index is not ready yet.
    view->setProperty("millerPendingSelection", path);
    auto *model = qobject_cast<QFileSystemModel *>(view->model());
    const QModelIndex index = model->index(path);
    if (index.isValid() && index.parent() == view->rootIndex()) {
        view->setCurrentIndex(index);
        view->scrollTo(index);
        view->setProperty("millerPendingSelection", QString());
    }
}

void MillerView::revealActiveColumn() {
    // Geometry/ranges update after append/prune. Follow the current active
    // pointer rather than capturing a former tail that might be deleted.
    QTimer::singleShot(0, this, [this] {
        if (m_activeColumn && columns.contains(m_activeColumn)) {
            // Use half-open bounds: ensureWidgetVisible can leave the last
            // pixel clipped when the preview splitter changes viewport width.
            auto *bar = m_scrollArea->horizontalScrollBar();
            const int left = m_activeColumn->mapTo(m_strip, QPoint(0, 0)).x();
            const int width = m_scrollArea->viewport()->width();
            const int right = left + m_activeColumn->width();
            if (left < bar->value()) bar->setValue(left);
            else if (right > bar->value() + width)
                bar->setValue(right - width);
        }
    });
}

void MillerView::pruneColumnsAfter(QListView *view) {
    const int pos = columns.indexOf(view);
    if (pos < 0) return;
    while (columns.size() > pos + 1) {
        QListView *last = columns.takeLast();
        if (m_activeColumn == last) m_activeColumn = view;
        layout->removeWidget(last);
        last->hide();
        last->removeEventFilter(this);
        last->viewport()->removeEventFilter(this);
        if (m_renameClickView == last) m_renameClickTimer.invalidate();
        if (!last->findChildren<QLineEdit *>().isEmpty()) m_isEditing = false;
        last->deleteLater();
    }
}

bool MillerView::enterDirectory(QListView *view, const QString &path) {
    const QFileInfo fi(path);
    if (!fi.isDir() || (fi.isSymLink() && !m_followSymlinks)) return false;
    pruneColumnsAfter(view);
    const QUrl url = QUrl::fromLocalFile(path);
    selectBranch(view, path);
    addColumn(url);
    root = url;
    // Only user navigation records history; setRootUrl is replay/refresh.
    emit navigatedTo(url);
    return true;
}

void MillerView::addColumn(const QUrl &url) {
    auto *view = new QListView(m_strip);
    auto *model = new QFileSystemModel(view);
    const QString rootPath = url.toLocalFile();
    view->setProperty("millerPath", rootPath);
    model->setResolveSymlinks(false);
    model->setRootPath(rootPath);
    model->setReadOnly(false);  // Enable drag & drop modifications

    // QDir::System is required for dangling symlinks. Without it, broken
    // links disappear entirely and the delegate cannot label them.
    QDir::Filters filters = QDir::AllEntries | QDir::System | QDir::NoDotAndDotDot;
    if (m_showHiddenFiles) {
        filters |= QDir::Hidden;
    }
    model->setFilter(filters);

    view->setModel(model);
    view->setItemDelegate(new SymlinkItemDelegate(
        [model](const QModelIndex &index) {
            if (!index.isValid() || index.column() != 0) {
                return SymlinkItemDelegate::LinkState::None;
            }
            const QFileInfo fi = model->fileInfo(index);
            if (!fi.isSymLink()) {
                return SymlinkItemDelegate::LinkState::None;
            }
            return QFileInfo::exists(fi.symLinkTarget())
                ? SymlinkItemDelegate::LinkState::Link
                : SymlinkItemDelegate::LinkState::BrokenLink;
        },
        view));
    view->setRootIndex(model->index(rootPath));
    view->setSelectionMode(QAbstractItemView::ExtendedSelection); // allow multi
    view->setSelectionBehavior(QAbstractItemView::SelectRows);
    view->setEditTriggers(QAbstractItemView::NoEditTriggers);     // no rename on dblclick
    view->setMinimumWidth(m_columnWidth);
    view->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    view->setTextElideMode(Qt::ElideMiddle);

    // Enable drag and drop between columns
    view->setDragEnabled(true);
    view->setAcceptDrops(true);
    view->setDropIndicatorShown(true);
    view->setDragDropMode(QAbstractItemView::DragDrop);
    view->setDefaultDropAction(Qt::MoveAction);  // Default to move (like Finder)

    // Minimal styling - let theme handle colors, just add selection behavior
    view->setStyleSheet(
        "QListView { "
        "  border: none; "
        "  border-right: 1px solid palette(mid); "
        "}"
        "QListView::item { "
        "  padding: 2px 4px; "
        "  border-radius: 4px; "
        "  margin: 1px 2px; "
        "}"
        "QListView::item:selected { "
        "  background-color: palette(highlight); "
        "  color: palette(highlighted-text); "
        "}"
        "QListView::item:selected:!active { "
        "  background-color: #505050; "
        "  color: palette(highlighted-text); "
        "}"
        "QScrollBar:vertical { background: transparent; width: 10px; margin: 0; }"
        "QScrollBar::handle:vertical { background: palette(shadow); min-height: 24px; border-radius: 3px; margin: 2px; }"
        "QScrollBar::handle:vertical:hover { background: palette(mid); }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }"
        "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }"
        "QScrollBar:horizontal { "
        "  background-color: transparent; height: 12px; border-radius: 6px; "
        "}"
        "QScrollBar::handle:horizontal { "
        "  background-color: palette(mid); border-radius: 6px; min-width: 20px; margin: 2px; "
        "}"
        "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0px; }"
    );

    // Context menu
    view->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(view, &QWidget::customContextMenuRequested, this,
            [this, view, model](const QPoint &pos){
        // Keep the operation target when the menu takes keyboard focus.
        m_activeColumn = view;
        view->setFocus();

        QModelIndex idx = view->indexAt(pos);
        if (idx.isValid()) {
            // Finder-like behavior: right-clicking an unselected item switches selection to it.
            if (QItemSelectionModel *sel = view->selectionModel();
                sel && !sel->isSelected(idx)) {
                sel->select(idx, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
                view->setCurrentIndex(idx);
            }

            // Collect all selected URLs from this column
            QList<QUrl> selectedUrls;
            QItemSelectionModel *sel = view->selectionModel();
            if (sel) {
                const auto indexes = sel->selectedIndexes();
                for (const QModelIndex &i : indexes) {
                    // Only count column 0 to avoid duplicates (model has Name, Size, Type, Date columns)
                    if (i.column() != 0) continue;
                    QString path = model->filePath(i);
                    if (!path.isEmpty()) {
                        selectedUrls.append(QUrl::fromLocalFile(path));
                    }
                }
            }
            // If nothing selected, use the clicked item
            if (selectedUrls.isEmpty()) {
                selectedUrls.append(QUrl::fromLocalFile(model->filePath(idx)));
            }
            emit contextMenuRequested(selectedUrls, view->mapToGlobal(pos));
        } else {
            // Empty space context menu - pass this column's folder URL
            QUrl folderUrl = QUrl::fromLocalFile(model->rootPath());
            emit emptySpaceContextMenuRequested(folderUrl, view->mapToGlobal(pos));
        }
    });

    // ---- Open helper (used by double-click and Right/Enter) ----
    auto openIndex = [this, model, view](const QModelIndex &idx){
        if (!idx.isValid()) return;
        const QString p = model->filePath(idx);
        if (p.isEmpty()) return;

        if (m_clickModifiers != Qt::NoModifier) return;
        QFileInfo fi(p);
        if (fi.isDir()) {
            enterDirectory(view, p);
        } else {
            FileOpsService::openUrl(QUrl::fromLocalFile(p), this);
        }
    };

    // Selection changes for preview pane only
    connect(view->selectionModel(), &QItemSelectionModel::currentChanged, this,
            [this, model, view](const QModelIndex &current, const QModelIndex &) {
        if (current.isValid() && columns.contains(view) && m_activeColumn == view) {
            emit selectionChanged(QUrl::fromLocalFile(model->filePath(current)));
        }
    });

    // Single-click: set focus to this column, and navigate into folders
    connect(view, &QListView::clicked, this, [this, model, view](const QModelIndex &idx) {
        // Modified clicks extend selection without entering or renaming.
        m_activeColumn = view;
        view->setFocus();
        if (m_clickModifiers != Qt::NoModifier) {
            m_renameClickTimer.invalidate();
            return;
        }

        if (!idx.isValid()) return;

        if (QItemSelectionModel *sel = view->selectionModel(); sel && sel->isSelected(idx)) {
            const bool sameTarget = (m_renameClickView == view && m_renameClickIndex == idx);
            const qint64 elapsedMs = m_renameClickTimer.isValid() ? m_renameClickTimer.elapsed() : -1;
            // Finder-style slow second click on selected item enters rename mode.
            if (sameTarget && elapsedMs >= 500 && elapsedMs <= 2000) {
                beginInlineRename(view, idx);
                m_renameClickTimer.invalidate();
                m_renameClickIndex = QPersistentModelIndex();
                return;
            }
            m_renameClickView = view;
            m_renameClickIndex = idx;
            m_renameClickTimer.restart();
        }

        const QString path = model->filePath(idx);
        if (path.isEmpty()) return;

        enterDirectory(view, path);
    });

    // Right-click should also set focus before showing context menu
    connect(view, &QWidget::customContextMenuRequested, this, [view](const QPoint &) {
        view->setFocus();
    }, Qt::DirectConnection);  // Direct so focus is set before menu

    // Double-click: open files with default app
    connect(view, &QListView::doubleClicked, this, openIndex);

    // Keyboard handling for open/back/quicklook
    view->installEventFilter(this);
    view->viewport()->installEventFilter(this);

    layout->addWidget(view);
    columns.push_back(view);
    m_activeColumn = view;
    view->setFocus(Qt::OtherFocusReason);

    revealActiveColumn();

    // Select first item after model is loaded AND sorted
    QPointer<QListView> vptr(view);
    QPointer<QFileSystemModel> mptr(model);

    // Track if we've already selected (to avoid re-selecting on every layoutChanged)
    auto selected = std::make_shared<bool>(false);

    // When directory loads, trigger sort
    connect(model, &QFileSystemModel::directoryLoaded, this,
        [this, mptr, rootPath](const QString &loaded){
            if (!mptr) return;
            if (loaded == rootPath) {
                mptr->sort(m_sortColumn, m_sortOrder);
            }
        }
    );

    // Restore the requested branch first; preserve existing selection. Only
    // a new, unselected leaf gets row zero. Small/empty directories may not
    // emit layoutChanged after sort, so also handle directoryLoaded.
    auto selectReady = [this, vptr, mptr, selected](){
        if (!vptr || !mptr || !columns.contains(vptr)) return;
        const QString pending = vptr->property("millerPendingSelection").toString();
        if (!pending.isEmpty()) {
            selectBranch(vptr, pending);
            return;
        }
        if (*selected || vptr->currentIndex().isValid()) return;
        const QModelIndex r = vptr->rootIndex();
        if (mptr->rowCount(r) > 0) {
            const QModelIndex first = mptr->index(0, 0, r);
            vptr->setCurrentIndex(first);
            vptr->scrollTo(first, QAbstractItemView::PositionAtTop);
            *selected = true;
        }
    };
    connect(model, &QAbstractItemModel::layoutChanged, this, selectReady);
    connect(model, &QFileSystemModel::directoryLoaded, this,
            [selectReady, rootPath](const QString &loaded) { if (loaded == rootPath) selectReady(); });
}

bool MillerView::eventFilter(QObject *obj, QEvent *event) {
    if (obj == m_scrollArea->viewport() && event->type() == QEvent::Resize)
        revealActiveColumn();
    auto *view = qobject_cast<QListView*>(obj);
    if (!view) {
        for (QListView *column : columns) {
            if (column->viewport() == obj) { view = column; break; }
        }
    }
    if (!view || !columns.contains(view)) return QWidget::eventFilter(obj, event);
    if (obj == view->viewport() && event->type() == QEvent::ToolTip) {
        auto *help = static_cast<QHelpEvent *>(event);
        const QModelIndex index = view->indexAt(help->pos());
        auto *model = qobject_cast<QFileSystemModel *>(view->model());
        if (model && index.isValid())
            QToolTip::showText(help->globalPos(),
                QStringLiteral("<qt>%1</qt>").arg(model->fileName(index).toHtmlEscaped()),
                view->viewport(), view->visualRect(index));
        else QToolTip::hideText();
        return true;
    }
    if (event->type() == QEvent::FocusIn) {
        m_activeColumn = view;
        revealActiveColumn();
    }
    if (event->type() == QEvent::MouseButtonPress
        || event->type() == QEvent::MouseButtonRelease
        || event->type() == QEvent::MouseButtonDblClick) {
        m_activeColumn = view;
        m_clickModifiers = static_cast<QMouseEvent *>(event)->modifiers();
    }
    if (event->type() != QEvent::KeyPress) return QWidget::eventFilter(obj, event);
    m_activeColumn = view;

    auto *ke = static_cast<QKeyEvent*>(event);

    // When a rename editor is open, let all keys go to the editor
    // except Escape (cancel) and Enter (commit), which we handle below.
    if (m_isEditing
        && ke->key() != Qt::Key_Return && ke->key() != Qt::Key_Enter
        && ke->key() != Qt::Key_Escape) {
        return false;
    }

    auto *model = qobject_cast<QFileSystemModel*>(view->model());
    if (!model) return QWidget::eventFilter(obj, event);

    if (ke->key() == Qt::Key_Space) {
        QModelIndex idx = view->currentIndex();
        if (idx.isValid()) {
            const QString p = model->filePath(idx);
            if (!p.isEmpty()) emit quickLookRequested(p); // Pane toggles it
        }
        return true;
    }

    if (ke->key() == Qt::Key_Right) {
        // Right arrow: only enter directories, do nothing on files (Finder behavior)
        QModelIndex idx = view->currentIndex();
        if (!idx.isValid()) return true;
        const QString p = model->filePath(idx);
        if (p.isEmpty()) return true;

        if (ke->modifiers() == Qt::NoModifier) enterDirectory(view, p);
        // On files: do nothing (classic Finder behavior)
        return true;
    }

    if (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) {
        // If a rename editor is open, let it handle Enter (commit the edit).
        if (m_isEditing) {
            return false;  // Pass through to the editor
        }

        if (ke->modifiers().testFlag(Qt::ControlModifier)) {
            // Ctrl+Enter: open/enter selection.
            QModelIndex idx = view->currentIndex();
            if (!idx.isValid()) return true;
            const QString p = model->filePath(idx);
            if (p.isEmpty()) return true;

            QFileInfo fi(p);
            if (fi.isDir()) {
                enterDirectory(view, p);
            } else {
                FileOpsService::openUrl(QUrl::fromLocalFile(p), this);
            }
            return true;
        }

        // Return: rename selected item (Finder behavior).
        renameSelected();
        return true;
    }

    if (ke->key() == Qt::Key_F2) {
        renameSelected();
        return true;
    }

    if (ke->key() == Qt::Key_Escape) {
        // If a rename editor is open, cancel it.
        if (m_isEditing) {
            view->closePersistentEditor(view->currentIndex());
            view->setEditTriggers(QAbstractItemView::NoEditTriggers);
            m_isEditing = false;
            return true;
        }
    }

    if (ke->key() == Qt::Key_Left) {
        const int position = columns.indexOf(view);
        if (position > 0 && ke->modifiers() == Qt::NoModifier) {
            QListView *prev = columns.at(position - 1);
            pruneColumnsAfter(prev);
            m_activeColumn = prev;
            prev->setFocus(Qt::OtherFocusReason);
            // ensure something is highlighted
            if (!prev->currentIndex().isValid()) {
                QModelIndex r = prev->rootIndex();
                auto *m = qobject_cast<QFileSystemModel*>(prev->model());
                if (m && m->rowCount(r) > 0)
                    prev->setCurrentIndex(m->index(0, 0, r));
            }
            // Emit URL of current (previous) column
            if (auto *m = qobject_cast<QFileSystemModel*>(prev->model())) {
                emit navigatedTo(QUrl::fromLocalFile(m->rootPath()));
            }
        }
        return true;
    }

    // Type-to-select: handle printable characters (Finder behavior)
    // Also cancel any pending slow-click rename, consistent with classic views.
    QString text = ke->text();
    if (!text.isEmpty() && text.at(0).isPrint() && !ke->modifiers().testFlag(Qt::ControlModifier)) {
        m_renameClickTimer.invalidate();
        // Reset search string if more than 1 second since last keystroke
        if (!m_searchTimer.isValid() || m_searchTimer.elapsed() > 1000) {
            m_searchString.clear();
        }
        m_searchTimer.restart();
        m_searchString += text;
        typeToSelect(view, m_searchString);
        return true;
    }

    return QWidget::eventFilter(obj, event);
}

void MillerView::beginInlineRename(QListView *view, const QModelIndex &idx) {
    if (!view || !idx.isValid()) return;
    view->setCurrentIndex(idx);
    view->setEditTriggers(QAbstractItemView::AllEditTriggers);
    view->edit(idx);
    m_isEditing = true;

    QAbstractItemDelegate *delegate = view->itemDelegate();
    if (delegate) {
        if (m_closeEditorConnection) {
            disconnect(m_closeEditorConnection);
        }
        m_closeEditorConnection = connect(delegate, &QAbstractItemDelegate::closeEditor, this, [this, view]() {
            view->setEditTriggers(QAbstractItemView::NoEditTriggers);
            m_isEditing = false;
            disconnect(m_closeEditorConnection);
            m_closeEditorConnection = {};
        }, Qt::QueuedConnection);
    }
}

void MillerView::renameSelected() {
    if (columns.isEmpty()) return;

    QListView *focusedView = m_activeColumn.data();
    if (!focusedView || !columns.contains(focusedView)) return;

    const QModelIndex current = focusedView->currentIndex();
    if (!current.isValid()) return;
    beginInlineRename(focusedView, current);
}

void MillerView::typeToSelect(QListView *view, const QString &text) {
    auto *model = qobject_cast<QFileSystemModel*>(view->model());
    if (!model) return;

    QModelIndex root = view->rootIndex();
    int rowCount = model->rowCount(root);

    // Find first item that starts with the search string (case-insensitive)
    for (int i = 0; i < rowCount; ++i) {
        QModelIndex idx = model->index(i, 0, root);
        QString fileName = model->fileName(idx);
        if (fileName.startsWith(text, Qt::CaseInsensitive)) {
            view->setCurrentIndex(idx);
            view->scrollTo(idx);
            return;
        }
    }

    // If no prefix match, try contains match
    for (int i = 0; i < rowCount; ++i) {
        QModelIndex idx = model->index(i, 0, root);
        QString fileName = model->fileName(idx);
        if (fileName.contains(text, Qt::CaseInsensitive)) {
            view->setCurrentIndex(idx);
            view->scrollTo(idx);
            return;
        }
    }
}

void MillerView::focusLastColumn() {
    if (columns.isEmpty()) return;

    // Restore the active column, including after a menu/path-bar focus detour.
    QListView *last = m_activeColumn.data();
    if (!last || !columns.contains(last)) return;

    last->setFocus(Qt::OtherFocusReason);
    revealActiveColumn();

    auto *model = qobject_cast<QFileSystemModel*>(last->model());
    if (!model) return;

    QModelIndex current = last->currentIndex();
    if (!current.isValid()) {
        QModelIndex root = last->rootIndex();
        if (model->rowCount(root) > 0) {
            current = model->index(0, 0, root);
            last->setCurrentIndex(current);
            last->scrollTo(current, QAbstractItemView::PositionAtTop);
        }
    }

    if (current.isValid()) {
        if (QItemSelectionModel *sel = last->selectionModel(); sel && !sel->hasSelection()) {
            sel->select(current, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        }
    }
}

QList<QUrl> MillerView::getSelectedUrls() const {
    QList<QUrl> urls;
    if (columns.isEmpty()) return urls;

    QListView *focusedView = m_activeColumn.data();
    if (!focusedView || !columns.contains(focusedView)) return urls;

    auto *model = qobject_cast<QFileSystemModel*>(focusedView->model());
    if (!model) return urls;

    QItemSelectionModel *sel = focusedView->selectionModel();
    if (!sel) return urls;

    const auto indexes = sel->selectedIndexes();
    for (const QModelIndex &idx : indexes) {
        if (idx.column() != 0) continue;  // Only count column 0
        QString path = model->filePath(idx);
        if (!path.isEmpty()) {
            urls.append(QUrl::fromLocalFile(path));
        }
    }

    // If nothing selected, try current index
    if (urls.isEmpty()) {
        QModelIndex current = focusedView->currentIndex();
        if (current.isValid()) {
            QString path = model->filePath(current);
            if (!path.isEmpty()) {
                urls.append(QUrl::fromLocalFile(path));
            }
        }
    }

    return urls;
}

void MillerView::setShowHiddenFiles(bool show) {
    m_showHiddenFiles = show;
    
    // Update all existing columns
    for (QListView *view : columns) {
        if (auto *model = qobject_cast<QFileSystemModel*>(view->model())) {
            QDir::Filters filters = QDir::AllEntries | QDir::System | QDir::NoDotAndDotDot;
            if (show) {
                filters |= QDir::Hidden;
            }
            model->setFilter(filters);
        }
    }
}

void MillerView::setColumnWidth(int width) {
    m_columnWidth = width;
    for (QListView *view : columns) {
        view->setMinimumWidth(m_columnWidth);
    }
}

void MillerView::setFollowSymlinks(bool follow) {
    m_followSymlinks = follow;
}

void MillerView::setSort(int column, Qt::SortOrder order) {
    m_sortColumn = column;
    m_sortOrder = order;

    for (QListView *view : columns) {
        if (auto *model = qobject_cast<QFileSystemModel*>(view->model())) {
            model->sort(m_sortColumn, m_sortOrder);
        }
    }
}
