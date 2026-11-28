#pragma once
#include <QWidget>
#include <QUrl>
#include <QVector>
#include <QElapsedTimer>
#include <QMetaObject>
#include <QPersistentModelIndex>
#include <QPointer>

class QHBoxLayout;
class QFileSystemModel;
class QListView;
class QScrollArea;

class MillerView : public QWidget {
    Q_OBJECT
public:
    explicit MillerView(QWidget *parent = nullptr);
    void setRootUrl(const QUrl &url);
    void setShowHiddenFiles(bool show);
    void setFollowSymlinks(bool follow);
    void setSort(int column, Qt::SortOrder order);
    void setColumnWidth(int width);
    void setDarkTheme(bool dark);
    void focusLastColumn();
    QList<QUrl> getSelectedUrls() const;
    void renameSelected();

    QFileSystemModel *sharedModel() const { return m_model; }
    int columnCount() const { return columns.size(); }
    QListView *columnAt(int index) const;
    QWidget *resizeHandleForColumn(QListView *column) const;
    void resizeColumn(QListView *column, int width);
    void autoFitColumn(QListView *column);

    static bool resolveDropTarget(const QList<QUrl> &sourceUrls,
                                  const QString &columnDirPath,
                                  const QString &hoveredItemPath,
                                  bool copy,
                                  bool followSymlinks,
                                  QUrl *outDestination);

signals:
    void quickLookRequested(const QString &path);
    void contextMenuRequested(const QList<QUrl> &urls, const QPoint &globalPos);
    void emptySpaceContextMenuRequested(const QUrl &folderUrl, const QPoint &globalPos);
    void selectionChanged(const QUrl &url);
    void selectionStatsChanged();
    void navigatedTo(const QUrl &url);
    void filesDropped(const QList<QUrl> &urls, const QUrl &destination, bool copy);

protected:
    bool eventFilter(QObject *obj, QEvent *event) override;

private:
    friend bool runUiRegressionQa(const QString &fixturePath);
    void addColumn(const QUrl &url);
    bool enterDirectory(QListView *view, const QString &path);
    void pruneColumnsAfter(QListView *view);
    void typeToSelect(QListView *view, const QString &text);
    void beginInlineRename(QListView *view, const QModelIndex &idx);
    void syncColumnSelectionReady(QListView *view);

    void revealActiveColumn();
    void selectBranch(QListView *view, const QString &path);
    QFileSystemModel *m_model = nullptr;
    QScrollArea *m_scrollArea = nullptr;
    QWidget *m_strip = nullptr;

    QHBoxLayout *layout = nullptr;
    QVector<QListView*> columns;
    QVector<QWidget*> m_resizeHandles;
    QPointer<QListView> m_activeColumn;
    Qt::KeyboardModifiers m_clickModifiers = Qt::NoModifier;
    QUrl root;
    bool m_showHiddenFiles = false;
    bool m_followSymlinks = false;
    bool m_darkTheme = true;
    int m_columnWidth = 200;

    // Type-to-select state
    QString m_searchString;
    QElapsedTimer m_searchTimer;

    // Finder-like slow second-click rename state
    QPointer<QListView> m_renameClickView;
    QPersistentModelIndex m_renameClickIndex;
    QElapsedTimer m_renameClickTimer;

    // Inline rename state
    bool m_isEditing = false;
    QMetaObject::Connection m_closeEditorConnection;

    // Sort state kept in sync with Pane sort actions.
    int m_sortColumn = 0;
    Qt::SortOrder m_sortOrder = Qt::AscendingOrder;
};
