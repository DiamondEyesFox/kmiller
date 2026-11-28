#include "UiRegressionQa.h"
#include "MainWindow.h"
#include "MillerView.h"
#include "Pane.h"
#include "PaneSearchPolicy.h"
#include <KCoreDirLister>
#include <KFilePreviewGenerator>
#include <KUrlNavigator>
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDebug>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileSystemModel>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QSettings>
#include <QScrollArea>
#include <QScrollBar>
#include <QSlider>
#include <QStackedWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QLabel>
#include <QFileInfo>
#include <QThread>
#include <QTextEdit>
#include <QPdfWriter>
#include <QPainter>
#include <QProgressDialog>
#include <QPushButton>
#include <QHelpEvent>
#include <QToolTip>
#include <functional>
#include <memory>

namespace {
bool until(const std::function<bool()> &ready, int timeoutMs = 5000) {
    QElapsedTimer timer;
    timer.start();
    do {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        if (ready()) return true;
        QThread::msleep(5);
    } while (timer.elapsed() < timeoutMs);
    return false;
}
bool settle(QObject *root) {
    return until([root] {
        for (auto *lister : root->findChildren<KCoreDirLister *>()) {
            if (!lister->isFinished()) return false;
        }
        return true;
    }, 10000);
}
void key(QWidget *widget, int code, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
    if (!widget) return;
    QPointer<QWidget> target(widget);
    QKeyEvent press(QEvent::KeyPress, code, modifiers);
    QApplication::sendEvent(widget, &press);
    // A shortcut may destroy the focused tab synchronously.
    if (target) {
        QKeyEvent release(QEvent::KeyRelease, code, modifiers);
        QApplication::sendEvent(target, &release);
    }
    QCoreApplication::processEvents();
}
bool click(QListView *view, const QString &path, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
    if (!view) return false;
    auto *model = qobject_cast<QFileSystemModel *>(view->model());
    if (!model) return false;
    QModelIndex index;
    if (!until([&] { index = model->index(path); return index.isValid() && index.parent() == view->rootIndex() && model->rowCount(view->rootIndex()) > 0; })) return false;
    view->setFocus();
    QCoreApplication::processEvents();
    view->scrollTo(index);
    view->doItemsLayout();
    const QPoint point = view->visualRect(index).center();
    if (!view->viewport()->rect().contains(point)) return false;
    const QPoint global = view->viewport()->mapToGlobal(point);
    QMouseEvent press(QEvent::MouseButtonPress, point, global, Qt::LeftButton, Qt::LeftButton, modifiers);
    QApplication::sendEvent(view->viewport(), &press);
    QMouseEvent release(QEvent::MouseButtonRelease, point, global, Qt::LeftButton, Qt::NoButton, modifiers);
    QApplication::sendEvent(view->viewport(), &release);
    QCoreApplication::processEvents();
    return true;
}
bool select(QListView *view, const QString &path) {
    if (!view) return false;
    auto *model = qobject_cast<QFileSystemModel *>(view->model());
    if (!model || !until([&] { return model->rowCount(view->rootIndex()) > 0 && model->index(path).isValid()
        && model->index(path).parent() == view->rootIndex(); })) return false;
    view->setCurrentIndex(model->index(path));
    view->setFocus();
    QCoreApplication::processEvents();
    return true;
}
}

bool runUiRegressionQa(const QString &fixturePath) {
    if (!qobject_cast<QApplication *>(QCoreApplication::instance()) || !QDir(fixturePath).exists()) return false;
    QTemporaryDir fixture(QDir(fixturePath).filePath(QStringLiteral("ui-regressions-XXXXXX")));
    if (!fixture.isValid()) return false;
    const QString base = fixture.path() + QStringLiteral("/tree");
    for (const QString &part : {QStringLiteral("/alpha/grand/deep"), QStringLiteral("/beta"), QStringLiteral("/gamma")}) {
        if (!QDir().mkpath(base + part)) return false;
    }
    QFile file(base + QStringLiteral("/item.txt"));
    if (!file.open(QIODevice::WriteOnly) || file.write("fixture\n") != 8) return false;
    file.close();
    const QString hiddenPath = base + QStringLiteral("/.hidden-marker.txt");
    QFile hiddenFile(hiddenPath);
    if (!hiddenFile.open(QIODevice::WriteOnly) || hiddenFile.write("hidden fixture\n") != 15) return false;
    hiddenFile.close();
    const QString link = base + QStringLiteral("/link-alpha");
    if (!QFile::link(base + QStringLiteral("/alpha"), link)) return false;
    const QString brokenTarget = base + QStringLiteral("/removed-symlink-target.txt");
    QFile brokenTargetFile(brokenTarget);
    if (!brokenTargetFile.open(QIODevice::WriteOnly) || brokenTargetFile.write("remove me\n") != 10) return false;
    brokenTargetFile.close();
    const QString brokenLink = base + QStringLiteral("/broken-link");
    if (!QFile::link(brokenTarget, brokenLink) || !QFile::remove(brokenTarget)) return false;

    // MainWindow/Pane use default QSettings. Redirect them before construction;
    // this entry point is intentionally run in a dedicated QA process.
    const auto oldFormat = QSettings::defaultFormat();
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, fixture.path() + QStringLiteral("/settings"));
    QSettings settings;
    // Optional reproduction input must be a caller-owned copy, never live settings.
    // Copy into our disposable QSettings store before MainWindow restores state.
    const QString copiedConfig = qEnvironmentVariable("KMILLER_QA_COPIED_CONFIG");
    QByteArray copiedState;
    if (!copiedConfig.isEmpty()) {
        if (!QFileInfo::exists(copiedConfig)) return false;
        QSettings source(copiedConfig, QSettings::IniFormat);
        for (const QString &key : source.allKeys()) settings.setValue(key, source.value(key));
        copiedState = source.value("mainwindow/state").toByteArray();
        if (source.status() != QSettings::NoError || copiedState.isEmpty()) return false;
    }
    settings.setValue("general/defaultView", Pane::Miller);
    settings.setValue("general/showPreviewPane", false);
    if (copiedConfig.isEmpty()) settings.setValue("general/theme", 0);
    settings.setValue("view/showThumbnails", false);
    settings.setValue("view/showFileExtensions", false);
    settings.setValue("view/millerColumnWidth", 287);
    settings.setValue("advanced/followSymlinks", true);
    settings.sync();
    {
        QWidget progressOwner;
        QWidget progressChild(&progressOwner);
        progressOwner.show();
        QProgressDialog *progress = createBusyProgressDialog(
            &progressChild, QStringLiteral("Extracting"), QStringLiteral("Synthetic archive progress"));
        QCoreApplication::processEvents();
        auto progressCheck = [](bool value, const char *name) {
            fprintf(stderr, "%s ui-regressions: %s\n", value ? "PASS" : "FAIL", name);
            return value;
        };
        if (!progressCheck(progress->parentWidget() == &progressOwner,
                           "archive progress has explicit top-level transient parent")
            || !progressCheck(progress->windowModality() == Qt::WindowModal,
                              "archive progress blocks only its owning window")
            || !progressCheck(progress->isVisible(),
                              "archive progress is visible after mapping opportunity")
            || !progressCheck(progress->findChild<QPushButton *>() != nullptr,
                              "archive progress exposes cancellation")) {
            progress->close();
            return false;
        }
        progress->close();
        progress->deleteLater();
        QCoreApplication::sendPostedEvents(progress, QEvent::DeferredDelete);
        progressOwner.close();
    }
    auto window = std::make_unique<MainWindow>(QUrl::fromLocalFile(base));
    QTimer diagnostic;
    QObject::connect(&diagnostic, &QTimer::timeout, [&] {
        if (auto *modal = QApplication::activeModalWidget()) {
            for (auto *label : modal->findChildren<QLabel *>()) fprintf(stderr, "QA modal: %s\n", qPrintable(label->text()));
            modal->close();
        }
    });
    diagnostic.start(1000);
    window->show();
    window->activateWindow();
    bool ok = true;
    int assertions = 0;
    auto check = [&](bool value, const char *name) {
        ++assertions;
        fprintf(stderr, "%s ui-regressions: %s\n", value ? "PASS" : "FAIL", name);
        ok = value && ok;
        return value;
    };
    // Avoid KDirLister destruction while its worker is still starting. A timeout
    // is a failure, not a license to enter a potentially unbounded destructor.
    auto cleanup = [&] {
        const bool drained = settle(window.get());
        check(drained, "listers settled before teardown");
        if (drained) window.reset();
        else window.release(); // dedicated QA process exits immediately after failure
        QSettings::setDefaultFormat(oldFormat);
        fprintf(stderr, "ui-regressions: %d assertions; %s\n", assertions, ok ? "PASS" : "FAIL");
        return ok;
    };
    if (!check(settle(window.get()), "initial listing settled")) return cleanup();
    Pane *pane = window->currentPane();
    // Geometry, not merely isVisible(): restoreState can remove a nested toolbar
    // from its layout while leaving its children painted over the navigator.
    auto rectInWindow = [&](QWidget *widget) {
        return QRect(widget->mapTo(window.get(), QPoint()), widget->size());
    };
    auto fullyExposed = [](QWidget *widget) {
        if (!widget->isVisible() || widget->width() <= 0 || widget->height() <= 0) return false;
        for (QWidget *ancestor = widget->parentWidget(); ancestor; ancestor = ancestor->parentWidget()) {
            if (!ancestor->rect().contains(QRect(widget->mapTo(ancestor, QPoint()), widget->size()))) return false;
        }
        return true;
    };
    check(copiedState.isEmpty() || settings.value("mainwindow/state").toByteArray() == copiedState,
          "constructor received original copied window state blob");
    const QString geometryEvidenceDir = qEnvironmentVariable("KMILLER_QA_SCREENSHOT_DIR");
    for (const QSize size : {QSize(1896, 1018), QSize(900, 650)}) {
        window->resize(size);
        // MainWindow already restored the blob during construction, exactly as
        // normal startup does; resizing must not collapse the pane-owned row.
        pane->ensurePaneControlsVisible();
        QCoreApplication::processEvents();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
        QCoreApplication::processEvents();
        const QRect selectorRect = rectInWindow(pane->viewBox);
        const QRect searchRect = rectInWindow(pane->searchBox);
        const QRect navigatorRect = rectInWindow(pane->nav);
        QString geometry;
        QDebug(&geometry) << "pane geometry" << size << "actual window" << window->size()
                << "selector" << selectorRect << "search" << searchRect << "navigator" << navigatorRect;
        fprintf(stderr, "%s\n", qPrintable(geometry));
        check(window->size() == size, "requested window size honored");
        check(fullyExposed(pane->viewBox) && fullyExposed(pane->searchBox), "selector and full Search editor inside every ancestor");
        check(selectorRect.bottom() < navigatorRect.top() && searchRect.bottom() < navigatorRect.top(), "controls occupy separate row above navigator");
        check(!selectorRect.intersects(searchRect) && pane->searchBox->width() == 150, "selector and 150px Search editor do not overlap");
        if (!geometryEvidenceDir.isEmpty()) {
            check(window->grab().save(QDir(geometryEvidenceDir).filePath(
                QStringLiteral("pane-state-%1x%2.png").arg(size.width()).arg(size.height()))), "pane geometry screenshot saved");
        }
    }
    MillerView *miller = pane->miller;
    pane->setViewMode(Pane::Miller);
    const QUrl root = QUrl::fromLocalFile(base);
    const QUrl alpha = QUrl::fromLocalFile(base + "/alpha");
    const QUrl grand = QUrl::fromLocalFile(base + "/alpha/grand");
    auto columnFor = [miller](const QString &path) -> QListView * {
        const QString clean = QDir::cleanPath(path);
        for (QListView *column : miller->columns) {
            if (QDir::cleanPath(column->property("millerPath").toString()) == clean) return column;
        }
        return nullptr;
    };
    auto fixtureColumn = [&] { return columnFor(base); };
    const int fixtureDepth = base.split('/', Qt::SkipEmptyParts).size() + 1;
    auto chainMatches = [&](const QString &destination) {
        QStringList expected{QStringLiteral("/")};
        QString prefix;
        for (const QString &part : QDir::cleanPath(destination).split('/', Qt::SkipEmptyParts)) {
            prefix += '/' + part;
            expected.append(prefix);
        }
        if (miller->columns.size() != expected.size()) return false;
        auto *sharedModel = miller->sharedModel();
        if (!sharedModel) return false;
        for (int i = 0; i < expected.size(); ++i) {
            auto *col = miller->columns.at(i);
            auto *model = qobject_cast<QFileSystemModel *>(col->model());
            if (model != sharedModel
                || QDir::cleanPath(col->property("millerPath").toString()) != expected.at(i)
                || QDir::cleanPath(model->filePath(col->rootIndex())) != expected.at(i)) return false;
            if (i + 1 < expected.size()
                && QDir::cleanPath(model->filePath(col->currentIndex())) != expected.at(i + 1)) return false;
        }
        return true;
    };
    if (!check(fixtureColumn() && until([&] { return chainMatches(base); }),
               "startup full lexical chain and selected ancestry from slash")) return cleanup();
    check(until([&] {
        auto *column = fixtureColumn();
        if (!column) return false;
        auto *model = qobject_cast<QFileSystemModel *>(column->model());
        if (!model) return false;
        const QModelIndex index = model->index(brokenLink);
        return index.isValid() && index.parent() == column->rootIndex();
    }), "Miller visibly lists dangling symlink for broken-link label");
    const QVector<QListView *> initialPrefix = miller->columns;
    check(!pane->canGoBack(), "initialization is not user history");
    const bool previewWasVisible = pane->m_previewVisible;
    pane->setPreviewVisible(true);
    const QString pdfPath = QDir(base).filePath(QStringLiteral("unpainted-paper.pdf"));
    {
        QPdfWriter writer(pdfPath);
        QPainter painter(&writer);
        painter.fillRect(200, 200, 500, 200, Qt::white);
        painter.drawText(200, 600, QStringLiteral("Synthetic pane PDF"));
        painter.end();
    }
    check(select(fixtureColumn(), pdfPath), "select synthetic PDF in actual Miller preview pane");
    check(until([&] { return !pane->previewImage->pixmap().isNull(); }), "pane PDF image ready");
    const QImage panePdf = pane->previewImage->pixmap().toImage();
    check(!panePdf.isNull() && panePdf.pixelColor(panePdf.width()/2, panePdf.height()/2) == QColor(Qt::white),
          "actual preview pane PDF has opaque white unpainted paper");
    check(panePdf.width() <= pane->previewImage->width() && panePdf.height() <= pane->previewImage->height(),
          "actual preview pane PDF fits label without clipping");
    for (const QString &marker : {QStringLiteral("APPROVED"), QStringLiteral("REJECTED")}) {
        const QString name = QStringLiteral("long-similar-prefix-") + QString(70, 'a')
            + marker + QString(70, 'b') + QStringLiteral(".txt");
        const QString path = QDir(base).filePath(name);
        QFile file(path);
        check(file.open(QIODevice::WriteOnly), "create distinguishable long-name fixture");
        file.close();
        auto *column = fixtureColumn();
        check(select(column, path), "select long filename without navigation");
        check(column->horizontalScrollBarPolicy() == Qt::ScrollBarAlwaysOff
              && column->textElideMode() == Qt::ElideMiddle,
              "per-column horizontal bars disabled with middle elision");
        check(until([&] { return pane->previewText->toPlainText().contains(name); }),
              "selected full filename including middle distinction survives in preview");
        const QPoint point = column->visualRect(column->currentIndex()).center();
        QHelpEvent help(QEvent::ToolTip, point, column->viewport()->mapToGlobal(point));
        QApplication::sendEvent(column->viewport(), &help);
        check(QToolTip::text().contains(name.toHtmlEscaped()), "tooltip contains entire long filename");
        QToolTip::hideText();
        miller->beginInlineRename(column, column->currentIndex());
        auto *editor = column->findChild<QLineEdit *>();
        check(editor && editor->text() == name, "rename editor retains unabridged filename");
        if (editor) key(editor, Qt::Key_Escape);
    }
    pane->setPreviewVisible(previewWasVisible);
    if (!check(click(fixtureColumn(), alpha.toLocalFile()), "actual click on directory")) return cleanup();
    check(pane->currentUrl() == alpha && miller->columns.size() == fixtureDepth + 1, "click drills without resetting chain");
    if (!check(select(miller->columns.last(), grand.toLocalFile()), "select grandchild")) return cleanup();
    key(miller->columns.last(), Qt::Key_Right);
    check(pane->currentUrl() == grand && miller->columns.size() == fixtureDepth + 2, "Right drills and keeps columns");
    pane->goBack();
    check(pane->currentUrl() == alpha && pane->canGoForward(), "Back reaches click entry");
    pane->goBack();
    check(pane->currentUrl() == root && !pane->canGoBack(), "Back reaches root without replay duplicates");
    pane->goForward();
    check(pane->currentUrl() == alpha && pane->canGoForward(), "Forward survives replay");
    pane->goForward();
    check(pane->currentUrl() == grand && !pane->canGoForward(), "Forward reaches keyboard entry");
    pane->goBack();
    pane->goBack();
    if (!check(select(miller->columns.last(), base + "/beta"), "select branch")) return cleanup();
    key(miller->columns.last(), Qt::Key_Right);
    check(pane->currentUrl() == QUrl::fromLocalFile(base + "/beta") && !pane->canGoForward(), "user branch truncates forward history");

    pane->setRoot(root);
    QListView *first = fixtureColumn();
    if (!check(select(first, base + "/alpha"), "select first sibling")) return cleanup();
    check(click(first, base + "/beta", Qt::ControlModifier), "Ctrl click dispatched");
    check(miller->columns.size() == fixtureDepth + 0 && miller->getSelectedUrls().size() == 2, "Ctrl selects directories without drill");
    check(click(first, base + "/gamma", Qt::ShiftModifier), "Shift click dispatched");
    check(miller->columns.size() == fixtureDepth + 0 && miller->getSelectedUrls().size() >= 2, "Shift extends directories without drill");

    // Earlier-column selection must remain the action target while a menu/editor
    // owns focus. Copy is a real Pane operation with an observable clipboard.
    select(first, alpha.toLocalFile());
    key(first, Qt::Key_Right);
    select(miller->columns.last(), grand.toLocalFile());
    key(miller->columns.last(), Qt::Key_Right);
    check(miller->columns.size() == fixtureDepth + 2, "three columns for active-column test");
    first = fixtureColumn();
    select(first, base + "/item.txt");
    pane->searchBox->setFocus();
    QCoreApplication::processEvents();
    // This stack-owned menu must outlive cleanup's explicit window deletion.
    QMenu menu;
    QAction *copy = menu.addAction("Copy fixture selection");
    QObject::connect(copy, &QAction::triggered, pane, &Pane::copySelected);
    menu.popup(window->mapToGlobal(QPoint(30, 30)));
    QCoreApplication::processEvents();
    copy->trigger();
    check(QApplication::clipboard()->mimeData()->urls() == QList<QUrl>{QUrl::fromLocalFile(base + "/item.txt")}, "menu copy targets earlier active column");
    menu.hide();
    pane->focusView();
    check(miller->m_activeColumn == first && first->hasFocus(), "focusView restores earlier active column");
    QListView *middle = columnFor(alpha.toLocalFile());
    middle->setFocus();
    key(middle, Qt::Key_Left);
    check(miller->columns.size() == fixtureDepth + 0 && miller->m_activeColumn == first && pane->currentUrl() == root, "Left is relative to receiving middle column");

    // The same entry guard is exercised through mouse and both keyboard paths.
    pane->setFollowSymlinks(false);
    for (int method = 0; method < 3; ++method) {
        pane->setRoot(root);
        first = fixtureColumn();
        if (!check(select(first, link), "select symlink")) return cleanup();
        if (method == 0) click(first, link);
        if (method == 1) key(first, Qt::Key_Right);
        if (method == 2) key(first, Qt::Key_Return, Qt::ControlModifier);
        check(miller->columns.size() == fixtureDepth + 0 && pane->currentUrl() == root, "symlink entry blocked consistently");
    }
    pane->setFollowSymlinks(true);
    for (int method = 0; method < 3; ++method) {
        pane->setRoot(root);
        first = fixtureColumn();
        if (!check(select(first, link), "select allowed symlink")) return cleanup();
        if (method == 0) click(first, link);
        if (method == 1) key(first, Qt::Key_Right);
        if (method == 2) key(first, Qt::Key_Return, Qt::ControlModifier);
        check(miller->columns.size() == fixtureDepth + 1 && pane->currentUrl() == QUrl::fromLocalFile(link), "symlink entry allowed consistently");
    }

    pane->setRoot(root);
    // Search through the actual editor/Return handler, then leave via navigator.
    pane->searchBox->setText("grand");
    QMetaObject::invokeMethod(pane->searchBox, "returnPressed", Qt::DirectConnection);
    check(pane->isSearchResultsActiveForTesting(), "editor starts search results view");
    if (!check(settle(window.get()), "search worker settled")) return cleanup();
    pane->nav->setLocationUrl(alpha);
    check(pane->currentUrl() == alpha && pane->stack->currentWidget() == miller
          && pane->viewBox->currentIndex() == Pane::Miller && pane->searchBox->text().isEmpty(), "location exit restores Miller stack selector URL and editor");
    pane->goBack();
    check(pane->isSearchResultsActiveForTesting(), "Back restores search entry");
    if (!check(settle(window.get()), "replayed search settled")) return cleanup();
    pane->goBack();
    check(pane->currentUrl() == root && pane->stack->currentWidget() == miller, "Back out of search restores underlying view");

    // Deep lexical replay, retained widget identity and viewport geometry.
    QString deep = base;
    for (int i = 0; i < 24; ++i) deep += QStringLiteral("/level-%1").arg(i);
    if (!check(QDir().mkpath(deep), "create 24-level disposable path")) return cleanup();
    pane->setRoot(QUrl::fromLocalFile(deep));
    if (!check(until([&] { return chainMatches(deep); }), "more than 20 columns retain full selected ancestry")) return cleanup();
    check(miller->columns.mid(0, fixtureDepth) == initialPrefix, "deep replay preserves original prefix widget identities");
    const auto deepChain = miller->columns;
    pane->setRoot(QUrl::fromLocalFile(deep));
    check(miller->columns == deepChain, "same-path replay does not recreate any widget");
    auto activeExposed = [&] {
        QListView *active = miller->m_activeColumn;
        if (!active) return false;
        QWidget *viewport = miller->m_scrollArea->viewport();
        const QRect rect(active->mapTo(viewport, QPoint()), active->size());
        return viewport->rect().contains(rect);
    };
    for (const QSize size : {QSize(900, 650), QSize(1896, 1018)}) {
        window->resize(size);
        check(until(activeExposed) && window->size() == size, "deep tail exposed without forced window growth");
        miller->columns.first()->setFocus();
        check(until(activeExposed) && miller->m_scrollArea->horizontalScrollBar()->value() == 0,
              "focus slash scrolls to retained oldest column");
        miller->columns.last()->setFocus();
        check(until(activeExposed) && miller->m_scrollArea->horizontalScrollBar()->value() > 0,
              "focus tail follows to right edge");
    }
    // Branch replacement from an earlier retained column, not just path replay.
    QPointer<QListView> discardedTail = miller->columns.last();
    if (!check(click(fixtureColumn(), alpha.toLocalFile()), "earlier-column branch click after deep navigation")) return cleanup();
    check(until([&] { return chainMatches(alpha.toLocalFile()); })
          && miller->columns.mid(0, fixtureDepth) == initialPrefix, "branch change prunes only downstream widgets");
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    check(discardedTail.isNull(), "pruned deep tail resources released");
    pane->nav->setLocationUrl(root);
    check(until([&] { return chainMatches(base); }) && miller->columns == initialPrefix,
          "breadcrumb ancestor preserves exact prefix and prunes descendants");
    pane->setUrl(grand); // Same entry used by external location/Places callers.
    check(until([&] { return chainMatches(grand.toLocalFile()); }), "external location entry builds rooted chain");
    pane->goBack();
    check(until([&] { return chainMatches(base); }), "Back replay retains rooted ancestor");
    pane->goForward();
    check(until([&] { return chainMatches(grand.toLocalFile()); }), "Forward replay reconstructs descendants");
    key(QApplication::focusWidget(), Qt::Key_L, Qt::ControlModifier);
    auto *pathEditor = pane->nav->findChild<QLineEdit *>();
    if (!check(pathEditor && pane->nav->isUrlEditable(), "path replay editor ready")) return cleanup();
    pathEditor->setText(deep);
    key(pathEditor, Qt::Key_Return);
    check(until([&] { return pane->currentUrl() == QUrl::fromLocalFile(deep) && chainMatches(deep); }),
          "typed absolute path builds full deep chain");
    const auto beforeMissing = miller->columns;
    pane->setRoot(QUrl::fromLocalFile(base + "/missing-directory"));
    miller->setRootUrl(QUrl::fromLocalFile(base + "/missing-directory"));
    check(miller->columns == beforeMissing && pane->currentUrl() == QUrl::fromLocalFile(deep),
          "missing path preserves live URL and entire chain");
    pane->setRoot(QUrl::fromLocalFile(link + "/grand"));
    check(until([&] { return chainMatches(link + "/grand"); }), "explicit symlink descendant retains lexical path");
    pane->setRoot(root);
    if (!check(select(fixtureColumn(), base + "/alpha"), "keyboard sibling fixture selected")) return cleanup();
    const QModelIndex beforeDown = fixtureColumn()->currentIndex();
    key(fixtureColumn(), Qt::Key_Down);
    check(fixtureColumn()->currentIndex() != beforeDown, "Down changes selected row without entering");
    key(fixtureColumn(), Qt::Key_Up);
    check(fixtureColumn()->currentIndex() == beforeDown && chainMatches(base), "Up restores row without pruning ancestry");
    QKeyEvent typeBeta(QEvent::KeyPress, Qt::Key_B, Qt::NoModifier, QStringLiteral("b"));
    QApplication::sendEvent(fixtureColumn(), &typeBeta);
    check(miller->getSelectedUrls() == QList<QUrl>{QUrl::fromLocalFile(base + "/beta")}, "type-to-select retains keyboard behavior");
    pane->setPreviewVisible(true);
    const bool previewExposed = until(activeExposed);
    if (!previewExposed) {
        QString geometry;
        QDebug(&geometry) << "preview active geometry" << miller->m_activeColumn->geometry()
            << "mapped" << miller->m_activeColumn->mapTo(miller->m_scrollArea->viewport(), QPoint())
            << "viewport" << miller->m_scrollArea->viewport()->rect()
            << "scroll" << miller->m_scrollArea->horizontalScrollBar()->value()
            << miller->m_scrollArea->horizontalScrollBar()->maximum();
        fprintf(stderr, "%s\n", qPrintable(geometry));
    }
    check(previewExposed, "preview split still exposes focused column");
    pane->setPreviewVisible(false);

    // Visible contract: the pane context-menu request represents the same
    // persisted setting as the main View action. It must update every pane and
    // make the hidden fixture appear in a new tab, not merely copy a boolean.
    pane->setViewMode(Pane::Miller);
    pane->setRoot(root);
    emit pane->showHiddenFilesRequested(true);
    check(window->actShowHidden->isChecked() && pane->showHiddenFiles(),
          "context-menu hidden request synchronizes window action and source pane");
    if (!check(settle(window.get()), "show-hidden source listing settled")) return cleanup();
    pane->focusView();
    key(QApplication::focusWidget(), Qt::Key_T, Qt::ControlModifier);
    if (!check(window->tabs->count() == 2, "Ctrl+T creates hidden-state contract tab")) return cleanup();
    Pane *hiddenCreated = window->currentPane();
    if (!check(settle(window.get()), "hidden-state contract tab listing settled")) return cleanup();
    auto hiddenVisibleInCreatedMiller = [&] {
        for (QListView *column : hiddenCreated->miller->columns) {
            auto *model = qobject_cast<QFileSystemModel *>(column->model());
            if (!model || QDir::cleanPath(column->property("millerPath").toString()) != QDir::cleanPath(base)) continue;
            const QModelIndex index = model->index(hiddenPath);
            return index.isValid() && index.parent() == column->rootIndex();
        }
        return false;
    };
    check(until(hiddenVisibleInCreatedMiller), "new tab visibly lists inherited hidden file");
    hiddenCreated->focusView();
    key(QApplication::focusWidget(), Qt::Key_W, Qt::ControlModifier);
    if (!check(window->tabs->count() == 1 && window->currentPane() == pane,
               "hidden-state contract tab closes")) return cleanup();

    // Actual shortcut dispatch with view/search/path focus. Each created pane
    // must receive all settings, not just default view/hidden/preview/zoom.
    for (int mode = Pane::Icons; mode <= Pane::Miller; ++mode) {
        pane->setViewMode(mode);
        if (!check(settle(window.get()), "view switch settled")) return cleanup();
        for (int focus = 0; focus < 3; ++focus) {
            pane->focusView();
            if (focus == 1) pane->searchBox->setFocus();
            if (focus == 2) {
                key(QApplication::focusWidget(), Qt::Key_L, Qt::ControlModifier);
                check(pane->nav->isUrlEditable(), "Ctrl+L opened path editor");
            }
            key(QApplication::focusWidget(), Qt::Key_T, Qt::ControlModifier);
            if (!check(window->tabs->count() == 2, "Ctrl+T creates tab from current focus")) return cleanup();
            Pane *created = window->currentPane();
            if (!check(settle(window.get()), "new tab listing settled")) return cleanup();
            check(!created->m_previewGenerator->isPreviewShown() && !created->m_showFileExtensions
                  && created->m_followSymlinks && created->miller->m_followSymlinks
                  && created->miller->m_columnWidth == 287
                  && created->miller->columns.first()->minimumWidth() == 287
                  && created->showHiddenFiles() == window->actShowHidden->isChecked()
                  && created->previewVisible() == window->actPreviewPane->isChecked()
                  && created->zoom->value() == window->globalZoomSlider->value(), "new tab inherits complete settings");
            auto *createdRoot = qobject_cast<QFileSystemModel *>(created->miller->columns.first()->model());
            auto *createdLeaf = qobject_cast<QFileSystemModel *>(created->miller->columns.last()->model());
            check(createdRoot && createdLeaf && createdRoot == createdLeaf
                  && created->miller->columns.first()->property("millerPath").toString() == QStringLiteral("/")
                  && QDir::cleanPath(created->miller->columns.last()->property("millerPath").toString())
                      == QDir::cleanPath(created->currentUrl().toLocalFile()),
                  "new tab shares one model and retains slash through startup destination");
            created->setViewMode(mode);
            if (!check(settle(window.get()), "new tab view settled")) return cleanup();
            created->focusView();
            if (focus == 1) created->searchBox->setFocus();
            if (focus == 2) key(QApplication::focusWidget(), Qt::Key_L, Qt::ControlModifier);
            key(QApplication::focusWidget(), Qt::Key_W, Qt::ControlModifier);
            if (!check(window->tabs->count() == 1 && window->currentPane() == pane, "Ctrl+W closes intended tab from current focus")) return cleanup();
        }
    }
    const QString evidenceDir = qEnvironmentVariable("KMILLER_QA_SCREENSHOT_DIR");
    if (!evidenceDir.isEmpty()) {
        pane->setViewMode(Pane::Miller);
        pane->setRoot(root);
        select(fixtureColumn(), alpha.toLocalFile());
        key(fixtureColumn(), Qt::Key_Right);
        check(settle(window.get()), "screenshot listing settled");
        QCoreApplication::processEvents();
        check(window->grab().save(QDir(evidenceDir).filePath("miller-workflow.png")), "Miller screenshot saved");
    }
    QApplication::clipboard()->clear();

    // Tab session restore filter & startup restoration check on isolated settings.
    {
        const QStringList filtered = MainWindow::filterRestorableTabPaths({
            base,
            base + QStringLiteral("/alpha"),
            base + QStringLiteral("/does-not-exist"),
            QStringLiteral("relative/path")
        });
        check(filtered.size() == 2 && filtered.at(0) == QDir::cleanPath(base)
              && filtered.at(1) == QDir::cleanPath(base + QStringLiteral("/alpha")),
              "tab session filter retains existing local folders and prunes missing/relative entries");

        settings.setValue(QStringLiteral("general/restoreTabs"), true);
        settings.setValue(QStringLiteral("mainwindow/openTabs"), filtered);
        settings.setValue(QStringLiteral("mainwindow/activeTabIndex"), 1);
        settings.sync();

        auto restored = std::make_unique<MainWindow>(QUrl::fromLocalFile(base), true);
        check(restored->tabs->count() == 2 && restored->tabs->currentIndex() == 1
              && restored->currentPane()->currentUrl() == QUrl::fromLocalFile(base + QStringLiteral("/alpha")),
              "startup restores saved local tabs and active tab index");
        const bool restoredSettled = settle(restored.get());
        check(restoredSettled, "restored-tabs window settled cleanly");
        if (restoredSettled) restored.reset();
        else restored.release();
    }

    return cleanup();
}
