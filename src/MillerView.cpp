#include "MillerView.h"
#include "FileOpsService.h"
#include "LocalFilePolicy.h"
#include "SymlinkItemDelegate.h"

#include <algorithm>
#include <functional>
#include <memory>

#include <QAbstractItemDelegate>
#include <QApplication>
#include <QDir>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListView>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPen>
#include <QPointer>
#include <QScrollArea>
#include <QScrollBar>
#include <QStyle>
#include <QTimer>
#include <QToolTip>

namespace {

constexpr int kMinColumnWidth = 120;
constexpr int kMaxColumnWidth = 800;
constexpr int kAutoFitMinWidth = 140;
constexpr int kAutoFitMaxWidth = 520;
constexpr int kAutoFitScanCap = 500;
constexpr int kChevronReservedWidth = 18;

QString columnStyleSheet(bool darkTheme) {
    const QString inactiveSelection = darkTheme
        ? QStringLiteral("  background-color: #505050; color: palette(highlighted-text); ")
        : QStringLiteral("  background-color: #dcdcdc; color: #111111; ");
    return QStringLiteral(
        "QListView { "
        "  border: none; "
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
        "%1"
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
        "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0px; }")
        .arg(inactiveSelection);
}

class MillerItemDelegate final : public SymlinkItemDelegate {
public:
    using DirResolver = std::function<bool(const QModelIndex &)>;

    MillerItemDelegate(LinkStateResolver linkResolver, DirResolver dirResolver, QObject *parent = nullptr)
        : SymlinkItemDelegate(std::move(linkResolver), parent),
          m_dirResolver(std::move(dirResolver)) {}

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override {
        QSize hint = SymlinkItemDelegate::sizeHint(option, index);
        if (index.column() == 0 && m_dirResolver && m_dirResolver(index)) {
            hint.setWidth(hint.width() + kChevronReservedWidth);
        }
        return hint;
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override {
        const bool isDir = index.column() == 0 && m_dirResolver && m_dirResolver(index);
        if (!isDir) {
            SymlinkItemDelegate::paint(painter, option, index);
            return;
        }

        QStyleOptionViewItem opt(option);
        initStyleOption(&opt, index);

        const QWidget *widget = opt.widget;
        QStyle *style = widget ? widget->style() : QApplication::style();

        // Reserve space on the right so elided folder names never collide with the chevron.
        const int iconExtent = (opt.features & QStyleOptionViewItem::HasDecoration)
            ? (opt.decorationSize.width() + 10)
            : 0;
        const int availableTextWidth = std::max(24, opt.rect.width() - iconExtent - kChevronReservedWidth - 10);
        opt.text = opt.fontMetrics.elidedText(opt.text, Qt::ElideMiddle, availableTextWidth);

        style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, widget);

        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);
        QColor chevronColor = (opt.state & QStyle::State_Selected)
            ? opt.palette.color(QPalette::HighlightedText)
            : opt.palette.color(QPalette::Text);
        if (!(opt.state & QStyle::State_Selected)) {
            chevronColor.setAlpha(145);
        }
        painter->setPen(QPen(chevronColor, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        const qreal cx = opt.rect.right() - 9.0;
        const qreal cy = opt.rect.center().y() + 0.5;
        painter->drawLine(QPointF(cx - 2.5, cy - 3.5), QPointF(cx + 1.5, cy));
        painter->drawLine(QPointF(cx + 1.5, cy), QPointF(cx - 2.5, cy + 3.5));
        painter->restore();
    }

private:
    DirResolver m_dirResolver;
};

class MillerColumnListView final : public QListView {
public:
    using FollowSymlinksFn = std::function<bool()>;
    using DropHandler = std::function<void(const QList<QUrl> &, const QUrl &, bool)>;

    MillerColumnListView(QString columnPath,
                         FollowSymlinksFn followSymlinksFn,
                         DropHandler dropHandler,
                         QWidget *parent = nullptr)
        : QListView(parent),
          m_columnPath(std::move(columnPath)),
          m_followSymlinksFn(std::move(followSymlinksFn)),
          m_dropHandler(std::move(dropHandler)) {}

protected:
    void dragEnterEvent(QDragEnterEvent *event) override {
        handleDrag(event);
    }

    void dragMoveEvent(QDragMoveEvent *event) override {
        handleDrag(event);
    }

    void dragLeaveEvent(QDragLeaveEvent *event) override {
        clearDropHover();
        QListView::dragLeaveEvent(event);
    }

    void dropEvent(QDropEvent *event) override {
        clearDropHover();
        if (!event || !event->mimeData() || !event->mimeData()->hasUrls()) {
            if (event) event->ignore();
            return;
        }
        const QList<QUrl> urls = event->mimeData()->urls();
        const bool copy = event->modifiers().testFlag(Qt::ControlModifier);
        const QModelIndex hovered = indexAt(event->position().toPoint());
        const QString hoveredPath = hoveredFilePath(hovered);
        const bool followSymlinks = m_followSymlinksFn ? m_followSymlinksFn() : false;

        QUrl destination;
        if (!MillerView::resolveDropTarget(urls, m_columnPath, hoveredPath, copy, followSymlinks, &destination)) {
            event->ignore();
            return;
        }

        event->setDropAction(copy ? Qt::CopyAction : Qt::MoveAction);
        event->accept();
        if (m_dropHandler) {
            m_dropHandler(urls, destination, copy);
        }
    }

    void paintEvent(QPaintEvent *event) override {
        QListView::paintEvent(event);
        if (!m_dropActive) {
            return;
        }
        QPainter painter(viewport());
        painter.setRenderHint(QPainter::Antialiasing, true);
        QColor highlight = palette().color(QPalette::Highlight);
        painter.setPen(QPen(highlight, 2));
        if (m_dropTargetIndex.isValid()) {
            const QRect targetRect = visualRect(m_dropTargetIndex).adjusted(1, 1, -1, -1);
            if (targetRect.isValid()) {
                painter.drawRoundedRect(targetRect, 4, 4);
                return;
            }
        }
        painter.drawRect(viewport()->rect().adjusted(1, 1, -2, -2));
    }

private:
    QString hoveredFilePath(const QModelIndex &idx) const {
        if (!idx.isValid()) return {};
        auto *fsModel = qobject_cast<QFileSystemModel *>(model());
        return fsModel ? fsModel->filePath(idx) : QString();
    }

    void clearDropHover() {
        if (m_dropActive || m_dropTargetIndex.isValid()) {
            m_dropActive = false;
            m_dropTargetIndex = QPersistentModelIndex();
            viewport()->update();
        }
    }

    void handleDrag(QDragMoveEvent *event) {
        if (!event || !event->mimeData() || !event->mimeData()->hasUrls()) {
            clearDropHover();
            if (event) event->ignore();
            return;
        }

        const QList<QUrl> urls = event->mimeData()->urls();
        const bool copy = event->modifiers().testFlag(Qt::ControlModifier);
        const QModelIndex hovered = indexAt(event->position().toPoint());
        const QString hoveredPath = hoveredFilePath(hovered);
        const bool followSymlinks = m_followSymlinksFn ? m_followSymlinksFn() : false;

        QUrl destination;
        if (!MillerView::resolveDropTarget(urls, m_columnPath, hoveredPath, copy, followSymlinks, &destination)) {
            clearDropHover();
            event->ignore();
            return;
        }

        m_dropActive = true;
        const bool hoveringSubdir = !hoveredPath.isEmpty()
            && QDir::cleanPath(hoveredPath) == QDir::cleanPath(destination.toLocalFile());
        m_dropTargetIndex = hoveringSubdir ? QPersistentModelIndex(hovered) : QPersistentModelIndex();
        viewport()->update();

        event->setDropAction(copy ? Qt::CopyAction : Qt::MoveAction);
        event->accept();
    }

    QString m_columnPath;
    FollowSymlinksFn m_followSymlinksFn;
    DropHandler m_dropHandler;
    bool m_dropActive = false;
    QPersistentModelIndex m_dropTargetIndex;
};

class MillerColumnResizeHandle final : public QWidget {
public:
    MillerColumnResizeHandle(MillerView *miller, QListView *column, QWidget *parent = nullptr)
        : QWidget(parent),
          m_miller(miller),
          m_column(column) {
        setObjectName(QStringLiteral("millerColumnResizeHandle"));
        setFixedWidth(5);
        setCursor(Qt::SplitHCursor);
        setAttribute(Qt::WA_Hover, true);
        setToolTip(tr("Drag to resize column; double-click to auto-fit"));
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        QColor lineColor = (m_dragging || m_hovered)
            ? palette().color(QPalette::Highlight)
            : palette().color(QPalette::Mid);
        if (!m_dragging && !m_hovered) {
            lineColor.setAlpha(150);
        }
        painter.setPen(lineColor);
        const int x = width() / 2;
        painter.drawLine(x, 0, x, height());
    }

    void enterEvent(QEnterEvent *event) override {
        m_hovered = true;
        update();
        QWidget::enterEvent(event);
    }

    void leaveEvent(QEvent *event) override {
        m_hovered = false;
        update();
        QWidget::leaveEvent(event);
    }

    void mousePressEvent(QMouseEvent *event) override {
        if (event->button() == Qt::LeftButton && m_column) {
            m_dragging = true;
            m_dragStartGlobalX = event->globalPosition().toPoint().x();
            m_dragStartWidth = m_column->width();
            update();
            event->accept();
            return;
        }
        QWidget::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent *event) override {
        if (m_dragging && m_miller && m_column) {
            const int delta = event->globalPosition().toPoint().x() - m_dragStartGlobalX;
            m_miller->resizeColumn(m_column, m_dragStartWidth + delta);
            event->accept();
            return;
        }
        QWidget::mouseMoveEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent *event) override {
        if (event->button() == Qt::LeftButton && m_dragging) {
            m_dragging = false;
            update();
            event->accept();
            return;
        }
        QWidget::mouseReleaseEvent(event);
    }

    void mouseDoubleClickEvent(QMouseEvent *event) override {
        if (event->button() == Qt::LeftButton && m_miller && m_column) {
            m_dragging = false;
            m_miller->autoFitColumn(m_column);
            update();
            event->accept();
            return;
        }
        QWidget::mouseDoubleClickEvent(event);
    }

private:
    QPointer<MillerView> m_miller;
    QPointer<QListView> m_column;
    bool m_hovered = false;
    bool m_dragging = false;
    int m_dragStartGlobalX = 0;
    int m_dragStartWidth = 0;
};

} // namespace

MillerView::MillerView(QWidget *parent) : QWidget(parent) {
    // One shared QFileSystemModel across all columns avoids spawning N models
    // and filesystem watchers as the user navigates deep directory trees.
    m_model = new QFileSystemModel(this);
    m_model->setResolveSymlinks(false);
    m_model->setReadOnly(false);
    // QDir::System is required for dangling symlinks. Without it, broken
    // links disappear entirely and the delegate cannot label them.
    m_model->setFilter(QDir::AllEntries | QDir::System | QDir::NoDotAndDotDot);
    m_model->setRootPath(QStringLiteral("/"));

    connect(m_model, &QFileSystemModel::directoryLoaded, this, [this](const QString &loaded) {
        m_model->sort(m_sortColumn, m_sortOrder);
        const QString cleanLoaded = QDir::cleanPath(loaded);
        for (QListView *view : std::as_const(columns)) {
            if (QDir::cleanPath(view->property("millerPath").toString()) == cleanLoaded) {
                syncColumnSelectionReady(view);
            }
        }
    });
    connect(m_model, &QAbstractItemModel::layoutChanged, this, [this]() {
        for (QListView *view : std::as_const(columns)) {
            syncColumnSelectionReady(view);
        }
    });

    auto *outer = new QHBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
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
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->setSizeConstraint(QLayout::SetMinimumSize);
    // Stretch 0 keeps flexible columns filling 100% of the viewport by default,
    // while keeping columns flush-left if every column is manually pinned.
    layout->addSpacerItem(new QSpacerItem(0, 0, QSizePolicy::Expanding, QSizePolicy::Minimum));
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

bool MillerView::resolveDropTarget(const QList<QUrl> &sourceUrls,
                                   const QString &columnDirPath,
                                   const QString &hoveredItemPath,
                                   bool copy,
                                   bool followSymlinks,
                                   QUrl *outDestination) {
    if (sourceUrls.isEmpty() || !LocalFilePolicy::allKioFileOpsSupported(sourceUrls)) {
        return false;
    }

    QString destPath = columnDirPath;
    if (!hoveredItemPath.isEmpty()) {
        const QFileInfo hoveredInfo(hoveredItemPath);
        if (hoveredInfo.isDir() && (!hoveredInfo.isSymLink() || followSymlinks)) {
            destPath = hoveredItemPath;
        }
    }

    destPath = QDir::cleanPath(destPath);
    if (destPath.isEmpty()) {
        return false;
    }
    const QFileInfo destInfo(destPath);
    if (!destInfo.exists() || !destInfo.isDir()) {
        return false;
    }

    bool allSameParent = true;
    for (const QUrl &srcUrl : sourceUrls) {
        if (!srcUrl.isLocalFile()) {
            allSameParent = false;
            continue;
        }
        const QString srcPath = QDir::cleanPath(srcUrl.toLocalFile());
        if (srcPath.isEmpty()) {
            return false;
        }
        // Reject dropping an item onto itself or into its own descendant.
        if (srcPath == destPath) {
            return false;
        }
        const QString srcPrefix = srcPath.endsWith(QLatin1Char('/'))
            ? srcPath
            : srcPath + QLatin1Char('/');
        if (destPath.startsWith(srcPrefix)) {
            return false;
        }
        const QString srcParent = QDir::cleanPath(QFileInfo(srcPath).absolutePath());
        if (srcParent != destPath) {
            allSameParent = false;
        }
    }

    // Moving items onto the exact directory they already live in is a no-op.
    if (!copy && allSameParent) {
        return false;
    }

    if (outDestination) {
        *outDestination = QUrl::fromLocalFile(destPath);
    }
    return true;
}

QListView *MillerView::columnAt(int index) const {
    return (index >= 0 && index < columns.size()) ? columns.at(index) : nullptr;
}

QWidget *MillerView::resizeHandleForColumn(QListView *column) const {
    const int pos = columns.indexOf(column);
    return (pos >= 0 && pos < m_resizeHandles.size()) ? m_resizeHandles.at(pos) : nullptr;
}

void MillerView::resizeColumn(QListView *column, int width) {
    if (!column || !columns.contains(column)) return;
    const int clamped = std::clamp(width, kMinColumnWidth, kMaxColumnWidth);
    column->setFixedWidth(clamped);
    column->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    column->setProperty("millerPinnedWidth", true);
    if (layout) {
        layout->setStretchFactor(column, 0);
    }
    revealActiveColumn();
}

void MillerView::autoFitColumn(QListView *column) {
    if (!column || !columns.contains(column) || !m_model) return;
    const QModelIndex rootIdx = column->rootIndex();
    if (!rootIdx.isValid()) return;

    const int rows = std::min(m_model->rowCount(rootIdx), kAutoFitScanCap);
    const QFontMetrics fm(column->font());
    QFont italicFont = column->font();
    italicFont.setItalic(true);
    const QFontMetrics italicFm(italicFont);
    int maxTextWidth = 0;
    for (int i = 0; i < rows; ++i) {
        const QModelIndex idx = m_model->index(i, 0, rootIdx);
        QString label = m_model->fileName(idx);
        const QFileInfo fi = m_model->fileInfo(idx);
        const bool isLink = fi.isSymLink();
        if (isLink) {
            const auto state = QFileInfo::exists(fi.symLinkTarget())
                ? SymlinkItemDelegate::LinkState::Link
                : SymlinkItemDelegate::LinkState::BrokenLink;
            label = SymlinkItemDelegate::decoratedText(label, state, 0);
        }
        maxTextWidth = std::max(maxTextWidth, (isLink ? italicFm : fm).horizontalAdvance(label));
    }

    const int iconWidth = column->iconSize().isValid() ? column->iconSize().width() : 20;
    const int scrollbarWidth = 14;
    const int padding = 26 + kChevronReservedWidth;
    const int fitted = std::clamp(maxTextWidth + iconWidth + scrollbarWidth + padding,
                                  kAutoFitMinWidth,
                                  kAutoFitMaxWidth);
    resizeColumn(column, fitted);
}

void MillerView::syncColumnSelectionReady(QListView *view) {
    if (!view || !m_model || !columns.contains(view)) return;
    const QString pending = view->property("millerPendingSelection").toString();
    if (!pending.isEmpty()) {
        selectBranch(view, pending);
        return;
    }
    if (view->property("millerInitialSelected").toBool() || view->currentIndex().isValid()) return;
    const QModelIndex r = view->rootIndex();
    if (m_model->rowCount(r) > 0) {
        const QModelIndex first = m_model->index(0, 0, r);
        view->setCurrentIndex(first);
        view->scrollTo(first, QAbstractItemView::PositionAtTop);
        view->setProperty("millerInitialSelected", true);
    }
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
    const QModelIndex index = m_model->index(path);
    if (index.isValid() && index.parent() == view->rootIndex()) {
        view->setCurrentIndex(index);
        view->scrollTo(index);
        view->setProperty("millerPendingSelection", QString());
        view->setProperty("millerInitialSelected", true);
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

        if (m_resizeHandles.size() > columns.size()) {
            QWidget *handle = m_resizeHandles.takeLast();
            layout->removeWidget(handle);
            handle->hide();
            handle->deleteLater();
        }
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
    const QString rootPath = QDir::cleanPath(url.toLocalFile());
    auto *view = new MillerColumnListView(
        rootPath,
        [this]() { return m_followSymlinks; },
        [this](const QList<QUrl> &urls, const QUrl &destination, bool copy) {
            emit filesDropped(urls, destination, copy);
        },
        m_strip);
    view->setProperty("millerPath", rootPath);
    view->setProperty("millerInitialSelected", false);

    view->setModel(m_model);
    view->setItemDelegate(new MillerItemDelegate(
        [this](const QModelIndex &index) {
            if (!m_model || !index.isValid() || index.column() != 0) {
                return SymlinkItemDelegate::LinkState::None;
            }
            const QFileInfo fi = m_model->fileInfo(index);
            if (!fi.isSymLink()) {
                return SymlinkItemDelegate::LinkState::None;
            }
            return QFileInfo::exists(fi.symLinkTarget())
                ? SymlinkItemDelegate::LinkState::Link
                : SymlinkItemDelegate::LinkState::BrokenLink;
        },
        [this](const QModelIndex &index) {
            if (!m_model || !index.isValid() || index.column() != 0) {
                return false;
            }
            return m_model->isDir(index);
        },
        view));

    const QModelIndex rootIdx = m_model->index(rootPath);
    view->setRootIndex(rootIdx);
    if (m_model->canFetchMore(rootIdx)) {
        m_model->fetchMore(rootIdx);
    }

    view->setSelectionMode(QAbstractItemView::ExtendedSelection); // allow multi
    view->setSelectionBehavior(QAbstractItemView::SelectRows);
    view->setEditTriggers(QAbstractItemView::NoEditTriggers);     // no rename on dblclick
    view->setMinimumWidth(std::clamp(m_columnWidth, kMinColumnWidth, kMaxColumnWidth));
    view->setMaximumWidth(QWIDGETSIZE_MAX);
    view->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    view->setProperty("millerPinnedWidth", false);
    view->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    view->setTextElideMode(Qt::ElideMiddle);

    // Enable drag and drop between columns (handled safely by MillerColumnListView::dropEvent -> FileOpsService).
    view->setDragEnabled(true);
    view->setAcceptDrops(true);
    view->setDropIndicatorShown(false);
    view->setDragDropMode(QAbstractItemView::DragDrop);
    view->setDefaultDropAction(Qt::MoveAction);

    // Minimal styling - let theme handle colors; divider line is painted by MillerColumnResizeHandle.
    view->setStyleSheet(columnStyleSheet(m_darkTheme));

    // Context menu
    view->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(view, &QWidget::customContextMenuRequested, this,
            [this, view](const QPoint &pos) {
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
                    if (i.column() != 0) continue;
                    QString path = m_model->filePath(i);
                    if (!path.isEmpty()) {
                        selectedUrls.append(QUrl::fromLocalFile(path));
                    }
                }
            }
            if (selectedUrls.isEmpty()) {
                selectedUrls.append(QUrl::fromLocalFile(m_model->filePath(idx)));
            }
            emit contextMenuRequested(selectedUrls, view->mapToGlobal(pos));
        } else {
            // Empty space context menu - pass this column's folder URL
            QUrl folderUrl = QUrl::fromLocalFile(view->property("millerPath").toString());
            emit emptySpaceContextMenuRequested(folderUrl, view->mapToGlobal(pos));
        }
    });

    // ---- Open helper (used by double-click and Right/Enter) ----
    auto openIndex = [this, view](const QModelIndex &idx) {
        if (!idx.isValid()) return;
        const QString p = m_model->filePath(idx);
        if (p.isEmpty()) return;

        if (m_clickModifiers != Qt::NoModifier) return;
        QFileInfo fi(p);
        if (fi.isDir()) {
            enterDirectory(view, p);
        } else {
            FileOpsService::openUrl(QUrl::fromLocalFile(p), this);
        }
    };

    // Selection changes for preview pane and status bar
    connect(view->selectionModel(), &QItemSelectionModel::currentChanged, this,
            [this, view](const QModelIndex &current, const QModelIndex &) {
        if (current.isValid() && columns.contains(view) && m_activeColumn == view) {
            emit selectionChanged(QUrl::fromLocalFile(m_model->filePath(current)));
            emit selectionStatsChanged();
        }
    });
    connect(view->selectionModel(), &QItemSelectionModel::selectionChanged, this,
            [this, view](const QItemSelection &, const QItemSelection &) {
        if (columns.contains(view) && m_activeColumn == view) {
            emit selectionStatsChanged();
        }
    });

    // Single-click: set focus to this column, and navigate into folders
    connect(view, &QListView::clicked, this, [this, view](const QModelIndex &idx) {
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

        const QString path = m_model->filePath(idx);
        if (path.isEmpty()) return;

        enterDirectory(view, path);
    });

    // Right-click should also set focus before showing context menu
    connect(view, &QWidget::customContextMenuRequested, this, [view](const QPoint &) {
        view->setFocus();
    }, Qt::DirectConnection);

    // Double-click: open files with default app
    connect(view, &QListView::doubleClicked, this, openIndex);

    // Keyboard handling for open/back/quicklook/select-all
    view->installEventFilter(this);
    view->viewport()->installEventFilter(this);

    auto *handle = new MillerColumnResizeHandle(this, view, m_strip);
    const int insertPos = std::max(0, layout->count() - 1); // keep trailing spacer last
    layout->insertWidget(insertPos, view, 1);
    layout->insertWidget(insertPos + 1, handle, 0);
    columns.push_back(view);
    m_resizeHandles.push_back(handle);
    m_activeColumn = view;
    view->setFocus(Qt::OtherFocusReason);

    revealActiveColumn();
    syncColumnSelectionReady(view);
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
        if (m_model && index.isValid())
            QToolTip::showText(help->globalPos(),
                QStringLiteral("<qt>%1</qt>").arg(m_model->fileName(index).toHtmlEscaped()),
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

    if (!m_model) return QWidget::eventFilter(obj, event);

    if (ke->matches(QKeySequence::SelectAll)) {
        view->selectAll();
        return true;
    }

    if (ke->key() == Qt::Key_Space) {
        QModelIndex idx = view->currentIndex();
        if (idx.isValid()) {
            const QString p = m_model->filePath(idx);
            if (!p.isEmpty()) emit quickLookRequested(p); // Pane toggles it
        }
        return true;
    }

    if (ke->key() == Qt::Key_Right) {
        // Right arrow: only enter directories, do nothing on files (Finder behavior)
        QModelIndex idx = view->currentIndex();
        if (!idx.isValid()) return true;
        const QString p = m_model->filePath(idx);
        if (p.isEmpty()) return true;

        if (ke->modifiers() == Qt::NoModifier) enterDirectory(view, p);
        return true;
    }

    if (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) {
        if (m_isEditing) {
            return false;
        }

        if (ke->modifiers().testFlag(Qt::ControlModifier)) {
            QModelIndex idx = view->currentIndex();
            if (!idx.isValid()) return true;
            const QString p = m_model->filePath(idx);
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
            if (!prev->currentIndex().isValid()) {
                QModelIndex r = prev->rootIndex();
                if (m_model->rowCount(r) > 0)
                    prev->setCurrentIndex(m_model->index(0, 0, r));
            }
            const QString prevPath = prev->property("millerPath").toString();
            if (!prevPath.isEmpty()) {
                emit navigatedTo(QUrl::fromLocalFile(prevPath));
            }
        }
        return true;
    }

    // Type-to-select: handle printable characters (Finder behavior)
    QString text = ke->text();
    if (!text.isEmpty() && text.at(0).isPrint() && !ke->modifiers().testFlag(Qt::ControlModifier)) {
        m_renameClickTimer.invalidate();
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
    if (!m_model) return;

    QModelIndex rootIdx = view->rootIndex();
    int rowCount = m_model->rowCount(rootIdx);

    for (int i = 0; i < rowCount; ++i) {
        QModelIndex idx = m_model->index(i, 0, rootIdx);
        QString fileName = m_model->fileName(idx);
        if (fileName.startsWith(text, Qt::CaseInsensitive)) {
            view->setCurrentIndex(idx);
            view->scrollTo(idx);
            return;
        }
    }

    for (int i = 0; i < rowCount; ++i) {
        QModelIndex idx = m_model->index(i, 0, rootIdx);
        QString fileName = m_model->fileName(idx);
        if (fileName.contains(text, Qt::CaseInsensitive)) {
            view->setCurrentIndex(idx);
            view->scrollTo(idx);
            return;
        }
    }
}

void MillerView::focusLastColumn() {
    if (columns.isEmpty()) return;

    QListView *last = m_activeColumn.data();
    if (!last || !columns.contains(last)) return;

    last->setFocus(Qt::OtherFocusReason);
    revealActiveColumn();

    if (!m_model) return;

    QModelIndex current = last->currentIndex();
    if (!current.isValid()) {
        QModelIndex rootIdx = last->rootIndex();
        if (m_model->rowCount(rootIdx) > 0) {
            current = m_model->index(0, 0, rootIdx);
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
    if (columns.isEmpty() || !m_model) return urls;

    QListView *focusedView = m_activeColumn.data();
    if (!focusedView || !columns.contains(focusedView)) return urls;

    QItemSelectionModel *sel = focusedView->selectionModel();
    if (!sel) return urls;

    const auto indexes = sel->selectedIndexes();
    for (const QModelIndex &idx : indexes) {
        if (idx.column() != 0) continue;
        QString path = m_model->filePath(idx);
        if (!path.isEmpty()) {
            urls.append(QUrl::fromLocalFile(path));
        }
    }

    if (urls.isEmpty()) {
        QModelIndex current = focusedView->currentIndex();
        if (current.isValid()) {
            QString path = m_model->filePath(current);
            if (!path.isEmpty()) {
                urls.append(QUrl::fromLocalFile(path));
            }
        }
    }

    return urls;
}

void MillerView::setShowHiddenFiles(bool show) {
    m_showHiddenFiles = show;
    if (!m_model) return;
    QDir::Filters filters = QDir::AllEntries | QDir::System | QDir::NoDotAndDotDot;
    if (show) {
        filters |= QDir::Hidden;
    }
    if (m_model->filter() != filters) {
        m_model->setFilter(filters);
    }
}

void MillerView::setColumnWidth(int width) {
    m_columnWidth = std::clamp(width, kMinColumnWidth, kMaxColumnWidth);
    for (QListView *view : columns) {
        view->setMinimumWidth(m_columnWidth);
        view->setMaximumWidth(QWIDGETSIZE_MAX);
        view->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        view->setProperty("millerPinnedWidth", false);
        if (layout) {
            layout->setStretchFactor(view, 1);
        }
    }
}

void MillerView::setFollowSymlinks(bool follow) {
    m_followSymlinks = follow;
}

void MillerView::setDarkTheme(bool dark) {
    m_darkTheme = dark;
    const QString sheet = columnStyleSheet(m_darkTheme);
    for (QListView *view : columns) {
        view->setStyleSheet(sheet);
    }
}

void MillerView::setSort(int column, Qt::SortOrder order) {
    m_sortColumn = column;
    m_sortOrder = order;
    if (m_model) {
        m_model->sort(m_sortColumn, m_sortOrder);
    }
}
