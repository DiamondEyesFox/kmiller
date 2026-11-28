// Local headers
#include "MainWindow.h"
#include "DialogUtils.h"
#include "LocalFilePolicy.h"
#include "Pane.h"
#include "SettingsDialog.h"

// Qt Core
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QTimer>
#include <QUrl>

// Qt GUI
#include <QCloseEvent>
#include <QDesktopServices>
#include <QIcon>

// Qt Widgets
#include <QAction>
#include <QCompleter>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileSystemModel>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QShortcut>
#include <QStatusBar>
#include <QTabBar>
#include <QVBoxLayout>

#include <KIO/FileUndoManager>

MainWindow::MainWindow(QWidget *parent) : MainWindow(QUrl::fromLocalFile("/"), false, parent) {}

MainWindow::MainWindow(const QUrl &initialUrl, QWidget *parent) : MainWindow(initialUrl, false, parent) {}

QStringList MainWindow::filterRestorableTabPaths(const QStringList &savedPaths) {
    QStringList valid;
    valid.reserve(savedPaths.size());
    for (const QString &raw : savedPaths) {
        const QString clean = QDir::cleanPath(raw.trimmed());
        if (clean.isEmpty() || !QDir::isAbsolutePath(clean)) continue;
        const QFileInfo fi(clean);
        if (fi.exists() && fi.isDir() && fi.isReadable()) {
            valid.append(clean);
        }
    }
    return valid;
}

MainWindow::MainWindow(const QUrl &initialUrl, bool allowRestoreTabs, QWidget *parent) : QMainWindow(parent) {
    resize(1500, 900);
    setWindowTitle(QString("KMiller %1").arg(KMILLER_VERSION_STR));
    splitter = new QSplitter(this);
    setCentralWidget(splitter);

    placesModel = new KFilePlacesModel(this);
    placesView = new KFilePlacesView(splitter);
    placesView->setModel(placesModel);

    rightContainer = new QWidget(splitter);
    auto *v = new QVBoxLayout(rightContainer);
    v->setContentsMargins(0,0,0,0);

    tabs = new QTabWidget(rightContainer);
    tabs->setTabsClosable(true);
    tabs->setDocumentMode(true);
    v->addWidget(tabs);

    // Tab bar context menu (supports right-click on empty tab strip area).
    tabs->tabBar()->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(tabs->tabBar(), &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        QTabBar *bar = tabs->tabBar();
        const int tabIndex = bar->tabAt(pos);

        QMenu menu(this);
        QAction *newTabAction = menu.addAction("New Tab");
        QAction *closeTabAction = nullptr;
        QAction *closeOtherTabsAction = nullptr;

        if (tabIndex >= 0) {
            closeTabAction = menu.addAction("Close Tab");
            closeOtherTabsAction = menu.addAction("Close Other Tabs");
        }

        QAction *chosen = menu.exec(bar->mapToGlobal(pos));
        if (!chosen) return;

        if (chosen == newTabAction) {
            newTab();
            return;
        }
        if (tabIndex >= 0 && chosen == closeTabAction) {
            tabs->setCurrentIndex(tabIndex);
            closeCurrentTab();
            return;
        }
        if (tabIndex >= 0 && chosen == closeOtherTabsAction) {
            QWidget *keep = tabs->widget(tabIndex);
            for (int i = tabs->count() - 1; i >= 0; --i) {
                QWidget *w = tabs->widget(i);
                if (w == keep) continue;
                tabs->removeTab(i);
                delete w;
            }
            tabs->setCurrentWidget(keep);
        }
    });

    connect(tabs, &QTabWidget::tabCloseRequested, this, [this](int idx){
        QWidget *w = tabs->widget(idx);
        tabs->removeTab(idx);
        delete w;
        if (tabs->count()==0) newTab();
    });
    
    // Update status bar when switching tabs
    connect(tabs, &QTabWidget::currentChanged, this, [this]{
        if (auto *p = currentPane()) {
            p->updateStatus(); // Trigger status update for current pane
        }
    });

    splitter->addWidget(placesView);
    splitter->addWidget(rightContainer);
    splitter->setStretchFactor(1, 1);

    tb = addToolBar("Main");
    tb->setToolButtonStyle(Qt::ToolButtonIconOnly);
    tb->setIconSize(QSize(18,18));

    // Navigation buttons
    auto *actBack = tb->addAction(QIcon::fromTheme("go-previous"), "Back");
    connect(actBack, &QAction::triggered, this, [this]{ if (auto p=currentPane()) p->goBack(); });
    
    auto *actForward = tb->addAction(QIcon::fromTheme("go-next"), "Forward");
    connect(actForward, &QAction::triggered, this, [this]{ if (auto p=currentPane()) p->goForward(); });
    
    tb->addSeparator();

    actNewTab = tb->addAction(QIcon::fromTheme("tab-new"), "New Tab");
    connect(actNewTab, &QAction::triggered, this, &MainWindow::newTab);

    actCloseTab = tb->addAction(QIcon::fromTheme("tab-close"), "Close Tab");
    connect(actCloseTab, &QAction::triggered, this, &MainWindow::closeCurrentTab);

    tb->setVisible(false);

    connect(placesView, &KFilePlacesView::urlChanged, this, &MainWindow::placeActivated);

    buildMenus();

    auto *undoManager = KIO::FileUndoManager::self();
    connect(undoManager, &KIO::FileUndoManager::undoAvailable, this, [this](bool available) {
        if (actUndo) {
            actUndo->setEnabled(available);
        }
    });
    connect(undoManager, &KIO::FileUndoManager::redoAvailable, this, [this](bool available) {
        if (actRedo) {
            actRedo->setEnabled(available);
        }
    });
    connect(undoManager, &KIO::FileUndoManager::undoTextChanged, this, [this](const QString &text) {
        if (actUndo) {
            actUndo->setText(text.isEmpty() ? QStringLiteral("Undo") : text);
        }
    });
    connect(undoManager, &KIO::FileUndoManager::redoTextChanged, this, [this](const QString &text) {
        if (actRedo) {
            actRedo->setText(text.isEmpty() ? QStringLiteral("Redo") : text);
        }
    });
    connect(undoManager, &KIO::FileUndoManager::undoJobFinished, this, &MainWindow::refreshAllPanes);

    if (actUndo) {
        actUndo->setEnabled(undoManager->isUndoAvailable());
        actUndo->setText(undoManager->undoText().isEmpty() ? QStringLiteral("Undo") : undoManager->undoText());
    }
    if (actRedo) {
        actRedo->setEnabled(undoManager->isRedoAvailable());
        actRedo->setText(undoManager->redoText().isEmpty() ? QStringLiteral("Redo") : undoManager->redoText());
    }

    // Setup status bar
    statusLabel = new QLabel("Ready");
    statusBar()->addWidget(statusLabel);
    
    // Add zoom control to status bar (right side)
    statusBar()->addPermanentWidget(new QLabel("Zoom:"));
    globalZoomSlider = new QSlider(Qt::Horizontal);
    globalZoomSlider->setObjectName(QStringLiteral("globalZoomSlider"));
    globalZoomSlider->setRange(32, 192);
    globalZoomSlider->setValue(64);
    globalZoomSlider->setFixedWidth(100);
    statusBar()->addPermanentWidget(globalZoomSlider);
    
    // Connect zoom slider to current pane
    connect(globalZoomSlider, &QSlider::valueChanged, this, [this](int value) {
        for (Pane *p : allPanes()) {
            p->setZoomValue(value);
        }
        saveSettings();
    });
    
    // Load saved settings before constructing initial tabs so every tab starts
    // with final hidden-file/theme/view state instead of interrupting initial KIO listings.
    loadSettings();

    const QUrl fallbackUrl = initialUrl.isValid() ? initialUrl : QUrl::fromLocalFile(QStringLiteral("/"));
    bool restoredAnyTab = false;
    if (allowRestoreTabs) {
        QSettings settings;
        if (settings.value(QStringLiteral("general/restoreTabs"), true).toBool()) {
            const QStringList saved = filterRestorableTabPaths(
                settings.value(QStringLiteral("mainwindow/openTabs")).toStringList());
            for (const QString &dirPath : saved) {
                addInitialTab(QUrl::fromLocalFile(dirPath));
                restoredAnyTab = true;
            }
            if (restoredAnyTab) {
                const int savedIndex = settings.value(QStringLiteral("mainwindow/activeTabIndex"), 0).toInt();
                if (savedIndex >= 0 && savedIndex < tabs->count()) {
                    tabs->setCurrentIndex(savedIndex);
                }
            }
        }
    }
    if (!restoredAnyTab) {
        addInitialTab(fallbackUrl);
    }

    // Restore window geometry, state, and splitter sizes from last session.
    {
        QSettings settings;
        if (settings.contains("mainwindow/geometry"))
            restoreGeometry(settings.value("mainwindow/geometry").toByteArray());
        if (settings.contains("mainwindow/state"))
            restoreState(settings.value("mainwindow/state").toByteArray());
        if (settings.contains("mainwindow/splitterSizes"))
            splitter->restoreState(settings.value("mainwindow/splitterSizes").toByteArray());
    }

    // Set focus to the main view after the window is shown. Reassert the
    // pane-owned controls here because QMainWindow::restoreState() can
    // incorrectly restore nested QToolBars as hidden alongside the optional
    // main toolbar.
    QTimer::singleShot(0, this, [this]() {
        if (auto *p = currentPane()) {
            p->ensurePaneControlsVisible();
            p->focusView();
        }
    });
}

void MainWindow::buildMenus() {
    auto file = menuBar()->addMenu("&File");
    actNewTab->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_T));
    actCloseTab->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_W));
    file->addAction(actNewTab);
    file->addAction(actCloseTab);
    file->addSeparator();
    actPrefs = file->addAction(QIcon::fromTheme("configure"), "Preferences…");
    connect(actPrefs, &QAction::triggered, this, &MainWindow::openPreferences);

    auto edit = menuBar()->addMenu("&Edit");
    actUndo = edit->addAction("Undo");
    actUndo->setShortcut(QKeySequence::Undo);
    connect(actUndo, &QAction::triggered, this, &MainWindow::undoLastFileOperation);

    actRedo = edit->addAction("Redo");
    actRedo->setShortcut(QKeySequence::Redo);
    connect(actRedo, &QAction::triggered, this, &MainWindow::redoLastFileOperation);

    edit->addSeparator();

    auto *actCut = edit->addAction("Cut");
    actCut->setShortcut(QKeySequence::Cut);
    connect(actCut, &QAction::triggered, this, [this]{ if (auto p=currentPane()) p->cutSelected(); });

    auto *actCopy = edit->addAction("Copy");
    actCopy->setShortcut(QKeySequence::Copy);
    connect(actCopy, &QAction::triggered, this, [this]{ if (auto p=currentPane()) p->copySelected(); });

    auto *actPaste = edit->addAction("Paste");
    actPaste->setShortcut(QKeySequence::Paste);
    connect(actPaste, &QAction::triggered, this, [this]{ if (auto p=currentPane()) p->pasteFiles(); });

    edit->addSeparator();

    auto *actDelete = edit->addAction("Delete");
    actDelete->setShortcut(QKeySequence::Delete);
    connect(actDelete, &QAction::triggered, this, [this]{ if (auto p=currentPane()) p->deleteSelected(); });

    auto *actRename = edit->addAction("Rename");
    actRename->setShortcut(QKeySequence(Qt::Key_F2));
    connect(actRename, &QAction::triggered, this, [this]{ if (auto p=currentPane()) p->renameSelected(); });

    edit->addSeparator();

    auto *actNewFolder = edit->addAction("New Folder");
    actNewFolder->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_N));
    connect(actNewFolder, &QAction::triggered, this, [this]{ if (auto p=currentPane()) p->createNewFolder(); });

    auto view = menuBar()->addMenu("&View");
    view->addAction("Icons", this, &MainWindow::setViewIcons);
    view->addAction("Details", this, &MainWindow::setViewDetails);
    view->addAction("Compact", this, &MainWindow::setViewCompact);
    view->addAction("Miller Columns", this, &MainWindow::setViewMiller);
    view->addSeparator();
    
    // Sort options
    auto *sortMenu = view->addMenu("Sort By");
    sortMenu->addAction("Name", [this]{ if (auto p=currentPane()) p->setSortCriteria(0); });
    sortMenu->addAction("Size", [this]{ if (auto p=currentPane()) p->setSortCriteria(1); });
    sortMenu->addAction("Type", [this]{ if (auto p=currentPane()) p->setSortCriteria(2); });
    sortMenu->addAction("Date Modified", [this]{ if (auto p=currentPane()) p->setSortCriteria(3); });
    sortMenu->addSeparator();
    sortMenu->addAction("Ascending", [this]{ if (auto p=currentPane()) p->setSortOrder(Qt::AscendingOrder); });
    sortMenu->addAction("Descending", [this]{ if (auto p=currentPane()) p->setSortOrder(Qt::DescendingOrder); });
    
    view->addSeparator();

    actShowToolbar = view->addAction("Show Toolbar");
    actShowToolbar->setCheckable(true);
    actShowToolbar->setChecked(false);
    connect(actShowToolbar, &QAction::toggled, this, &MainWindow::toggleToolbar);

    actShowHidden = view->addAction("Show Hidden Files");
    actShowHidden->setCheckable(true);
    actShowHidden->setChecked(false);
    actShowHidden->setShortcut(QKeySequence("Ctrl+Shift+H"));
    connect(actShowHidden, &QAction::toggled, this, [this](bool on){
        for (Pane *p : allPanes()) {
            p->setShowHiddenFiles(on);
        }
        saveSettings();
    });

    view->addSeparator();
    actPreviewPane = view->addAction("Preview Pane");
    actPreviewPane->setCheckable(true);
    actPreviewPane->setChecked(false);
    connect(actPreviewPane, &QAction::toggled, this, [this](bool on){
        for (Pane *p : allPanes()) {
            p->setPreviewVisible(on);
        }
        saveSettings();
    });

    view->addSeparator();
    actQuickLook = view->addAction("Quick Look\tSpace", this, &MainWindow::quickLook);

    auto go = menuBar()->addMenu("&Go");
    go->addAction("Back", [this]{ if (auto p=currentPane()) p->goBack(); })->setShortcut(QKeySequence("Alt+Left"));
    go->addAction("Forward", [this]{ if (auto p=currentPane()) p->goForward(); })->setShortcut(QKeySequence("Alt+Right"));
    go->addSeparator();
    go->addAction("Enclosing Folder", [this]{ if (auto p=currentPane()) p->goUp(); })->setShortcut(QKeySequence("Ctrl+Up"));
    go->addAction("Open Selection", [this]{ if (auto p=currentPane()) p->openSelected(); })->setShortcut(QKeySequence("Ctrl+Down"));
    go->addAction("Home", [this]{ if (auto p=currentPane()) p->goHome(); });
    go->addSeparator();
    auto *actGoToFolder = go->addAction("Go to Folder…", [this]{ goToFolder(); });
    actGoToFolder->setShortcut(QKeySequence("Ctrl+Shift+G"));
    auto *actConnectServer = go->addAction("Connect to Server…", [this]{ connectToServer(); });
    actConnectServer->setShortcut(QKeySequence("Ctrl+K"));
    
    go->addSeparator();
    
    // Stock locations
    QString homeDir = QDir::homePath();
    go->addAction("Desktop", [this, homeDir]{ if (auto p=currentPane()) p->setUrl(QUrl::fromLocalFile(homeDir + "/Desktop")); });
    go->addAction("Documents", [this, homeDir]{ if (auto p=currentPane()) p->setUrl(QUrl::fromLocalFile(homeDir + "/Documents")); });
    go->addAction("Downloads", [this, homeDir]{ if (auto p=currentPane()) p->setUrl(QUrl::fromLocalFile(homeDir + "/Downloads")); });
    go->addAction("Music", [this, homeDir]{ if (auto p=currentPane()) p->setUrl(QUrl::fromLocalFile(homeDir + "/Music")); });
    go->addAction("Pictures", [this, homeDir]{ if (auto p=currentPane()) p->setUrl(QUrl::fromLocalFile(homeDir + "/Pictures")); });
    go->addAction("Videos", [this, homeDir]{ if (auto p=currentPane()) p->setUrl(QUrl::fromLocalFile(homeDir + "/Videos")); });
    
    go->addSeparator();
    go->addAction("Root (/)", [this]{ if (auto p=currentPane()) p->setUrl(QUrl::fromLocalFile("/")); });
    go->addAction("Applications (/usr/share/applications)", [this]{ if (auto p=currentPane()) p->setUrl(QUrl::fromLocalFile("/usr/share/applications")); });
    go->addSeparator();
    go->addAction("Network", [this]{ if (auto p=currentPane()) p->setUrl(QUrl(QStringLiteral("remote:/"))); });
    go->addAction("Trash", [this]{ if (auto p=currentPane()) p->setUrl(QUrl(QStringLiteral("trash:/"))); });

    auto tools = menuBar()->addMenu("&Tools");
    tools->addAction("Preferences…", this, &MainWindow::openPreferences);

    auto help = menuBar()->addMenu("&Help");
    QAction *actNotes = help->addAction("Patch Notes…");
    connect(actNotes, &QAction::triggered, this, [this]{
        const QString appDir = QCoreApplication::applicationDirPath();
        QStringList candidates = {
            appDir + QStringLiteral("/../share/doc/kmiller/PATCHNOTES.md"),
            appDir + QStringLiteral("/../share/doc/KMiller/PATCHNOTES.md"),
            appDir + QStringLiteral("/../PATCHNOTES.md"),
            appDir + QStringLiteral("/PATCHNOTES.md"),
        };
        candidates.append(QStandardPaths::locateAll(
            QStandardPaths::GenericDataLocation, QStringLiteral("doc/kmiller/PATCHNOTES.md")));
        candidates.append(QStandardPaths::locateAll(
            QStandardPaths::GenericDataLocation, QStringLiteral("doc/KMiller/PATCHNOTES.md")));

        QString foundPath;
        for (const QString &candidate : candidates) {
            if (QFileInfo::exists(candidate)) {
                foundPath = QFileInfo(candidate).canonicalFilePath();
                break;
            }
        }
        if (foundPath.isEmpty()) {
            QMessageBox::information(
                this,
                tr("Patch Notes"),
                tr("PATCHNOTES.md was not found alongside this installation. Release notes are available in the KMiller repository."));
            return;
        }
        QDesktopServices::openUrl(QUrl::fromLocalFile(foundPath));
    });
    help->addAction("About", this, &MainWindow::showAbout);
}
static QString tabTitleForUrl(const QUrl &url) {
    if (url.isLocalFile()) {
        const QString path = url.toLocalFile();
        return (path == QLatin1String("/")) ? QStringLiteral("/") : QFileInfo(path).fileName();
    }
    const QString scheme = url.scheme().toLower();
    if (scheme == QLatin1String("trash")) {
        return QStringLiteral("Trash");
    }
    if (scheme == QLatin1String("filenamesearch")) {
        return QStringLiteral("Search Results");
    }
    if (scheme == QLatin1String("remote") && (url.path().isEmpty() || url.path() == QLatin1String("/"))) {
        return QStringLiteral("Network");
    }
    QString cleanPath = url.path();
    while (cleanPath.size() > 1 && cleanPath.endsWith(QLatin1Char('/'))) {
        cleanPath.chop(1);
    }
    if (!cleanPath.isEmpty() && cleanPath != QLatin1String("/")) {
        const QString tail = QFileInfo(cleanPath).fileName();
        if (!tail.isEmpty()) {
            return tail;
        }
    }
    if (!url.host().isEmpty()) {
        return QStringLiteral("%1 (%2)").arg(url.host(), scheme);
    }
    if (!scheme.isEmpty()) {
        return scheme.toUpper();
    }
    return url.toDisplayString();
}

void MainWindow::addInitialTab(const QUrl &url) {
    Pane *p = new Pane(url, this);
    int idx = tabs->addTab(p, tabTitleForUrl(url));
    tabs->setCurrentIndex(idx);

    // Connect status updates
    connect(p, &Pane::statusChanged, this, &MainWindow::updateStatusBar);
    connect(p, &Pane::showHiddenFilesRequested, this, [this](bool show) {
        // The context-menu and menu-bar controls represent the same persisted
        // window setting. Route both through the QAction so every live pane,
        // future tabs, and QSettings stay synchronized.
        if (actShowHidden->isChecked() != show) {
            actShowHidden->setChecked(show);
            return;
        }
        for (Pane *pane : allPanes()) {
            pane->setShowHiddenFiles(show);
        }
        saveSettings();
    });

    // Update tab title when navigating
    connect(p, &Pane::urlChanged, this, [this, p](const QUrl &newUrl) {
        int tabIdx = tabs->indexOf(p);
        if (tabIdx >= 0) {
            tabs->setTabText(tabIdx, tabTitleForUrl(newUrl));
        }
    });

    applyPaneSettings(p);
}

void MainWindow::newTab() {
    QUrl target = QUrl::fromLocalFile(QDir::homePath());
    if (auto *p = currentPane()) {
        const QUrl current = p->currentUrl();
        if (current.isValid()) target = current;
    }
    addInitialTab(target);
}

void MainWindow::closeCurrentTab() {
    int idx = tabs->currentIndex();
    if (idx>=0) {
        QWidget *w = tabs->widget(idx);
        tabs->removeTab(idx);
        delete w;
        if (tabs->count()==0) newTab();
    }
}

void MainWindow::undoLastFileOperation() {
    auto *undoManager = KIO::FileUndoManager::self();
    if (!undoManager->isUndoAvailable()) {
        return;
    }
    if (auto *ui = undoManager->uiInterface()) {
        ui->setParentWidget(this);
    }
    undoManager->undo();
}

void MainWindow::redoLastFileOperation() {
    auto *undoManager = KIO::FileUndoManager::self();
    if (!undoManager->isRedoAvailable()) {
        return;
    }
    if (auto *ui = undoManager->uiInterface()) {
        ui->setParentWidget(this);
    }
    undoManager->redo();
}

void MainWindow::placeActivated(const QUrl &url) { if (auto *p = currentPane()) p->setUrl(url); }
void MainWindow::toggleToolbar(bool on) {
    tb->setVisible(on);
    saveSettings();
}
void MainWindow::openPreferences() { 
    SettingsDialog dlg(this); 
    connect(&dlg, &SettingsDialog::settingsApplied, this, &MainWindow::loadSettings);
    if (dlg.exec() == QDialog::Accepted) {
        loadSettings(); // Reload settings to sync UI
    }
}
void MainWindow::setViewIcons(){ if (auto p=currentPane()) { p->setViewMode(0); saveSettings(); } }
void MainWindow::setViewDetails(){ if (auto p=currentPane()) { p->setViewMode(1); saveSettings(); } }
void MainWindow::setViewCompact(){ if (auto p=currentPane()) { p->setViewMode(2); saveSettings(); } }
void MainWindow::setViewMiller(){ if (auto p=currentPane()) { p->setViewMode(3); saveSettings(); } }

int MainWindow::getCurrentViewMode() const {
    if (auto *p = currentPane()) {
        return p->currentViewMode();
    }
    return 0; // Default to Icons
}
void MainWindow::quickLook(){ if (auto p=currentPane()) p->quickLookSelected(); 
}

Pane* MainWindow::currentPane() const {
    return qobject_cast<Pane*>(tabs->currentWidget());
}

QList<Pane*> MainWindow::allPanes() const {
    QList<Pane*> panes;
    if (!tabs) return panes;

    panes.reserve(tabs->count());
    for (int i = 0; i < tabs->count(); ++i) {
        if (auto *pane = qobject_cast<Pane*>(tabs->widget(i))) {
            panes.push_back(pane);
        }
    }
    return panes;
}

void MainWindow::refreshAllPanes() {
    for (Pane *pane : allPanes()) {
        pane->refreshCurrentLocation();
    }
}

static QString formatSize(qint64 size) {
    if (size < 1024) {
        return QString("%1 bytes").arg(size);
    } else if (size < 1024 * 1024) {
        return QString("%1 KB").arg(size / 1024);
    } else if (size < 1024 * 1024 * 1024) {
        return QString("%1 MB").arg(size / (1024 * 1024));
    } else {
        return QString("%1.%2 GB").arg(size / (1024LL * 1024 * 1024))
                                   .arg((size / (1024LL * 1024 * 100)) % 10);
    }
}

void MainWindow::updateStatusBar(int totalFiles, int selectedFiles, qint64 selectedSize, const QString &extraInfo) {
    QString text;
    if (selectedFiles == 0) {
        text = QString("%1 items").arg(totalFiles);
    } else if (selectedFiles == 1) {
        if (selectedSize > 0) {
            text = QString("%1 of %2 selected, %3")
                .arg(selectedFiles).arg(totalFiles).arg(formatSize(selectedSize));
        } else {
            text = QString("%1 of %2 selected").arg(selectedFiles).arg(totalFiles);
        }
    } else {
        if (selectedSize > 0) {
            text = QString("%1 of %2 selected, %3 total")
                .arg(selectedFiles).arg(totalFiles).arg(formatSize(selectedSize));
        } else {
            text = QString("%1 of %2 selected").arg(selectedFiles).arg(totalFiles);
        }
    }

    // Append extra info (e.g. broken symlink indicator)
    if (!extraInfo.isEmpty()) {
        text += extraInfo;
    }

    // Append free disk space for local directories
    if (auto *p = currentPane()) {
        QUrl url = p->currentUrl();
        if (url.isLocalFile()) {
            QStorageInfo storage(url.toLocalFile());
            if (storage.isValid() && storage.isReady()) {
                text += QString("  —  %1 free").arg(formatSize(storage.bytesAvailable()));
            }
        }
    }

    statusLabel->setText(text);
}

void MainWindow::applyPaneSettings(Pane *p) {
    const QSettings settings;
    p->setShowHiddenFiles(actShowHidden->isChecked());
    p->setPreviewVisible(actPreviewPane->isChecked());
    p->setViewMode(settings.value("general/defaultView", 3).toInt());
    p->setZoomValue(globalZoomSlider->value());
    p->setShowThumbnails(settings.value("view/showThumbnails", true).toBool());
    p->setShowFileExtensions(settings.value("view/showFileExtensions", true).toBool());
    p->setMillerColumnWidth(settings.value("view/millerColumnWidth", 200).toInt());
    p->setFollowSymlinks(settings.value("advanced/followSymlinks", false).toBool());
    p->applyTheme(currentTheme);
}

void MainWindow::loadSettings() {
    QSettings settings;
    
    // Temporarily block signals to prevent triggering saves during load
    actShowToolbar->blockSignals(true);
    actShowHidden->blockSignals(true);  
    actPreviewPane->blockSignals(true);
    
    // Load toolbar visibility
    bool showToolbar = settings.value("general/showToolbar", false).toBool();
    actShowToolbar->setChecked(showToolbar);
    tb->setVisible(showToolbar);
    
    // Load hidden files setting
    bool showHidden = settings.value("general/showHiddenFiles", false).toBool();
    actShowHidden->setChecked(showHidden);
    
    // Load preview pane setting (default ON for Finder-like behavior)
    bool showPreview = settings.value("general/showPreviewPane", true).toBool();
    actPreviewPane->setChecked(showPreview);
    
    // Load icon size used by status bar zoom slider and pane icon scaling.
    int iconSize = settings.value("view/iconSize", 64).toInt();
    globalZoomSlider->blockSignals(true);
    globalZoomSlider->setValue(iconSize);
    globalZoomSlider->blockSignals(false);

    for (Pane *p : allPanes()) applyPaneSettings(p);
    
    // Load and apply theme
    int theme = settings.value("general/theme", 1).toInt();  // Dark theme
    applyTheme(theme);  // Use single source of truth for theme styling
    
    // Re-enable signals
    actShowToolbar->blockSignals(false);
    actShowHidden->blockSignals(false);
    actPreviewPane->blockSignals(false);
}

void MainWindow::saveSettings() {
    QSettings settings;
    
    // General settings (save what we can track from main window state)
    settings.setValue("general/showToolbar", actShowToolbar->isChecked());
    settings.setValue("general/showHiddenFiles", actShowHidden->isChecked());
    settings.setValue("general/showPreviewPane", actPreviewPane->isChecked());
    settings.setValue("general/theme", currentTheme);
    settings.setValue("view/iconSize", globalZoomSlider->value());
    
    // Save current view mode from active pane
    if (auto *p = currentPane()) {
        settings.setValue("general/defaultView", p->currentViewMode());
    }
    
    // Don't overwrite other settings that we don't track in MainWindow
    // (view settings, advanced settings, etc. are managed by SettingsDialog)
    // Only save what MainWindow actually manages to avoid data loss
}

void MainWindow::closeEvent(QCloseEvent *event) {
    // Persist window-driven settings one more time as a safety net.
    saveSettings();

    // Save window geometry, state, splitter sizes, and open local tabs for next launch.
    QSettings settings;
    settings.setValue("mainwindow/geometry", saveGeometry());
    settings.setValue("mainwindow/state", saveState());
    settings.setValue("mainwindow/splitterSizes", splitter->saveState());

    QStringList openTabPaths;
    for (Pane *pane : allPanes()) {
        const QUrl url = pane->currentUrl();
        if (url.isLocalFile()) {
            const QString clean = QDir::cleanPath(url.toLocalFile());
            if (!clean.isEmpty() && QFileInfo(clean).isDir()) {
                openTabPaths.append(clean);
            }
        }
    }
    if (!openTabPaths.isEmpty()) {
        settings.setValue(QStringLiteral("mainwindow/openTabs"), openTabPaths);
        settings.setValue(QStringLiteral("mainwindow/activeTabIndex"), tabs->currentIndex());
    }

    QMainWindow::closeEvent(event);
}

void MainWindow::applyTheme(int theme) {
    currentTheme = theme;  // Track current theme
    QString styleSheet;
    
    switch (theme) {
        case 0: // Default
            // Keep native look, but force readable pathbar contrast.
            styleSheet =
                "KUrlNavigator { "
                    "background-color: #f7f7f7; color: #111111; "
                    "border: 1px solid #c8c8c8; border-radius: 6px; "
                    "padding: 2px 4px; "
                "}"
                "KUrlNavigator QToolButton, KUrlNavigator QPushButton, KUrlNavigator QAbstractButton { "
                    "color: #111111; border: 1px solid #d0d5dc; background: #edf1f5; "
                    "border-radius: 10px; padding: 2px 8px; margin: 1px; "
                "}"
                "KUrlNavigator QToolButton:hover, KUrlNavigator QPushButton:hover, KUrlNavigator QAbstractButton:hover { background-color: #e3e9f0; }"
                "KUrlNavigator QToolButton:pressed, KUrlNavigator QPushButton:pressed, KUrlNavigator QAbstractButton:pressed { background-color: #d7e0ea; }"
                "KUrlNavigator QLineEdit { "
                    "background-color: #ffffff; color: #111111; "
                    "border: 1px solid #c8c8c8; border-radius: 4px; "
                    "padding: 2px 6px; "
                "}";
            setStyleSheet(styleSheet);
            break;
            
        case 1: // Dark
            styleSheet =
                "QMainWindow { background-color: #2b2b2b; color: #ffffff; }"
                "QMenuBar { background-color: #3c3c3c; color: #ffffff; border: none; }"
                "QMenuBar::item { background-color: transparent; padding: 4px 8px; }"
                "QMenuBar::item:selected { background-color: #555555; }"
                "QMenu { background-color: #3c3c3c; color: #ffffff; border: 1px solid #555555; }"
                "QMenu::item:selected { background-color: #555555; }"
                "QToolBar { background-color: #3c3c3c; color: #ffffff; border: none; }"
                "QStatusBar { background-color: #3c3c3c; color: #ffffff; }"
                "QTreeView, QListView { background-color: #2b2b2b; color: #ffffff; alternate-background-color: #353535; }"
                "QHeaderView::section { background-color: #3c3c3c; color: #ffffff; border: 1px solid #555555; }"
                "QComboBox, QLineEdit { background-color: #3c3c3c; color: #ffffff; border: 1px solid #555555; }"
                "QTextEdit { background-color: transparent; color: #ffffff; }"
                "QLabel { color: #ffffff; }"
                "QTabWidget::pane { background-color: #2b2b2b; }"
                "QTabBar::tab { background-color: #3c3c3c; color: #ffffff; padding: 4px 8px; }"
                "QTabBar::tab:selected { background-color: #555555; }"
                "KUrlNavigator { background-color: #3c3c3c; color: #ffffff; }"
                "KUrlNavigator QToolButton, KUrlNavigator QPushButton, KUrlNavigator QAbstractButton { "
                    "color: #f3f3f3; border: 1px solid #5b5b5b; background: #4a4a4a; "
                    "border-radius: 10px; padding: 2px 8px; margin: 1px; "
                "}"
                "KUrlNavigator QToolButton:hover, KUrlNavigator QPushButton:hover, KUrlNavigator QAbstractButton:hover { background-color: #585858; }"
                "KUrlNavigator QToolButton:pressed, KUrlNavigator QPushButton:pressed, KUrlNavigator QAbstractButton:pressed { background-color: #666666; }"
                "KUrlNavigator QLineEdit { background-color: #3c3c3c; color: #ffffff; }"
                "QScrollBar:vertical, QAbstractScrollArea QScrollBar:vertical { "
                    "background-color: #2b2b2b; width: 12px; border: none; margin: 0px; "
                "}"
                "QScrollBar::handle:vertical, QAbstractScrollArea QScrollBar::handle:vertical { "
                    "background-color: #4a4a4a; border-radius: 5px; "
                    "min-height: 24px; margin: 2px; "
                "}"
                "QScrollBar::handle:vertical:hover, QAbstractScrollArea QScrollBar::handle:vertical:hover { background-color: #636363; }"
                "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical, "
                "QAbstractScrollArea QScrollBar::add-line:vertical, QAbstractScrollArea QScrollBar::sub-line:vertical { "
                    "height: 0px; background: none; border: none; "
                "}"
                "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical, "
                "QAbstractScrollArea QScrollBar::add-page:vertical, QAbstractScrollArea QScrollBar::sub-page:vertical { "
                    "background-color: #2b2b2b; "
                "}"
                "QScrollBar:horizontal, QAbstractScrollArea QScrollBar:horizontal { "
                    "background-color: #2b2b2b; height: 12px; border: none; margin: 0px; "
                "}"
                "QScrollBar::handle:horizontal, QAbstractScrollArea QScrollBar::handle:horizontal { "
                    "background-color: #4a4a4a; border-radius: 5px; "
                    "min-width: 24px; margin: 2px; "
                "}"
                "QScrollBar::handle:horizontal:hover, QAbstractScrollArea QScrollBar::handle:horizontal:hover { background-color: #636363; }"
                "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal, "
                "QAbstractScrollArea QScrollBar::add-line:horizontal, QAbstractScrollArea QScrollBar::sub-line:horizontal { "
                    "width: 0px; background: none; border: none; "
                "}"
                "QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal, "
                "QAbstractScrollArea QScrollBar::add-page:horizontal, QAbstractScrollArea QScrollBar::sub-page:horizontal { "
                    "background-color: #2b2b2b; "
                "}"
                "QAbstractScrollArea::corner { background-color: #2b2b2b; }";
            setStyleSheet(styleSheet);
            break;

        case 2: // Light
            styleSheet = 
                "QMainWindow { background-color: #ffffff; color: #000000; }"
                "QMenuBar { background-color: #f0f0f0; color: #000000; }"
                "QMenu { background-color: #ffffff; color: #000000; }"
                "QToolBar { background-color: #f0f0f0; color: #000000; }"
                "QStatusBar { background-color: #f0f0f0; color: #000000; }"
                "QTreeView, QListView { background-color: #ffffff; color: #000000; alternate-background-color: #f5f5f5; }"
                "QHeaderView::section { background-color: #e0e0e0; color: #000000; }"
                "QComboBox, QLineEdit { background-color: #ffffff; color: #000000; }"
                "KUrlNavigator { background-color: #ffffff; color: #000000; border: 1px solid #d9d9d9; border-radius: 6px; }"
                "KUrlNavigator QToolButton, KUrlNavigator QPushButton, KUrlNavigator QAbstractButton { color: #000000; border: 1px solid #d0d5dc; background: #edf1f5; border-radius: 10px; padding: 2px 8px; margin: 1px; }"
                "KUrlNavigator QToolButton:hover, KUrlNavigator QPushButton:hover, KUrlNavigator QAbstractButton:hover { background-color: #e3e9f0; }"
                "KUrlNavigator QToolButton:pressed, KUrlNavigator QPushButton:pressed, KUrlNavigator QAbstractButton:pressed { background-color: #d7e0ea; }"
                "KUrlNavigator QLineEdit { background-color: #ffffff; color: #000000; border: 1px solid #d9d9d9; border-radius: 4px; }"
                "QTabWidget::pane { background-color: #ffffff; }"
                "QTabBar::tab { background-color: #e0e0e0; color: #000000; }"
                "QTabBar::tab:selected { background-color: #ffffff; }";
            setStyleSheet(styleSheet);
            break;
            
        case 3: // Finder
            styleSheet = 
                "QMainWindow { background-color: #f6f6f6; color: #000000; }"
                "QLabel { color: #000000; }"
                "QMenuBar { background-color: #f6f6f6; color: #000000; border: none; }"
                "QMenuBar::item { background-color: transparent; padding: 4px 8px; border-radius: 4px; color: #000000; }"
                "QMenuBar::item:selected { background-color: #007aff; color: #ffffff; }"
                "QMenu { background-color: #ffffff; color: #000000; border: 1px solid #d1d1d1; border-radius: 6px; padding: 4px; }"
                "QMenu::item { padding: 6px 16px; border-radius: 4px; color: #000000; }"
                "QMenu::item:selected { background-color: #007aff; color: #ffffff; }"
                "QToolBar { background-color: #f6f6f6; color: #000000; border: none; padding: 4px; }"
                "QToolBar QLabel { color: #000000; }"
                "QStatusBar { background-color: #f6f6f6; color: #666666; border-top: 1px solid #d1d1d1; }"
                "QStatusBar QLabel { color: #666666; }"
                "QTreeView, QListView { "
                    "background-color: #ffffff; color: #000000; "
                    "alternate-background-color: #f8f8f8; "
                    "selection-background-color: #007aff; "
                    "selection-color: #ffffff; "
                    "border: 1px solid #d1d1d1; "
                    "border-radius: 6px; "
                "}"
                "QTreeView::item, QListView::item { color: #000000; }"
                "QTreeView::item:selected, QListView::item:selected { background-color: #007aff; color: #ffffff; }"
                "QHeaderView::section { "
                    "background-color: #f1f1f1; color: #000000; "
                    "border: none; border-right: 1px solid #d1d1d1; "
                    "padding: 4px 8px; font-weight: 500; "
                "}"
                "QComboBox { "
                    "background-color: #ffffff; color: #000000; "
                    "border: 1px solid #d1d1d1; border-radius: 6px; "
                    "padding: 4px 8px; selection-background-color: #007aff; "
                "}"
                "QComboBox:hover { border-color: #007aff; }"
                "QComboBox:focus { border-color: #007aff; outline: none; }"
                "QComboBox::drop-down { border: none; }"
                "QComboBox::down-arrow { color: #000000; }"
                "QComboBox QAbstractItemView { background-color: #ffffff; color: #000000; selection-background-color: #007aff; }"
                "QComboBox QAbstractItemView::item { color: #000000; padding: 4px; }"
                "QComboBox QAbstractItemView::item:selected { background-color: #007aff; color: #ffffff; }"
                "QLineEdit { "
                    "background-color: #ffffff; color: #000000; "
                    "border: 1px solid #d1d1d1; border-radius: 6px; "
                    "padding: 4px 8px; "
                "}"
                "QLineEdit:focus { border-color: #007aff; }"
                "KUrlNavigator { "
                    "background-color: #ffffff; color: #000000; "
                    "border: 1px solid #d1d1d1; border-radius: 6px; "
                    "padding: 2px 4px; "
                "}"
                "KUrlNavigator QToolButton, KUrlNavigator QPushButton, KUrlNavigator QAbstractButton { "
                    "color: #000000; border: 1px solid #d0d5dc; background: #edf1f5; "
                    "border-radius: 10px; padding: 2px 8px; margin: 1px; "
                "}"
                "KUrlNavigator QToolButton:hover, KUrlNavigator QPushButton:hover, KUrlNavigator QAbstractButton:hover { background-color: #e3e9f0; }"
                "KUrlNavigator QToolButton:pressed, KUrlNavigator QPushButton:pressed, KUrlNavigator QAbstractButton:pressed { background-color: #d7e0ea; }"
                "KUrlNavigator QLineEdit { "
                    "background-color: #ffffff; color: #000000; "
                    "border: 1px solid #d1d1d1; border-radius: 4px; "
                    "padding: 2px 6px; "
                "}"
                "QTabWidget::pane { background-color: #ffffff; border: 1px solid #d1d1d1; border-radius: 6px; }"
                "QTabBar::tab { "
                    "background-color: #f1f1f1; color: #000000; "
                    "padding: 6px 12px; margin-right: 2px; "
                    "border-top-left-radius: 6px; border-top-right-radius: 6px; "
                "}"
                "QTabBar::tab:selected { background-color: #ffffff; border-bottom: none; color: #000000; }"
                "QTabBar::tab:hover:!selected { background-color: #e8e8e8; }"
                "QSplitter::handle { background-color: #d1d1d1; width: 1px; }"
                "QScrollBar:vertical, QAbstractScrollArea QScrollBar:vertical { "
                    "background-color: transparent; width: 12px; "
                    "border-radius: 6px; "
                "}"
                "QScrollBar::handle:vertical, QAbstractScrollArea QScrollBar::handle:vertical { "
                    "background-color: #c1c1c1; border-radius: 6px; "
                    "min-height: 20px; margin: 2px; "
                "}"
                "QScrollBar::handle:vertical:hover, QAbstractScrollArea QScrollBar::handle:vertical:hover { background-color: #a1a1a1; }"
                "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical, "
                "QAbstractScrollArea QScrollBar::add-line:vertical, QAbstractScrollArea QScrollBar::sub-line:vertical { "
                    "height: 0px; "
                "}"
                "QScrollBar:horizontal, QAbstractScrollArea QScrollBar:horizontal { "
                    "background-color: transparent; height: 12px; "
                    "border-radius: 6px; "
                "}"
                "QScrollBar::handle:horizontal, QAbstractScrollArea QScrollBar::handle:horizontal { "
                    "background-color: #c1c1c1; border-radius: 6px; "
                    "min-width: 20px; margin: 2px; "
                "}"
                "QScrollBar::handle:horizontal:hover, QAbstractScrollArea QScrollBar::handle:horizontal:hover { background-color: #a1a1a1; }"
                "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal, "
                "QAbstractScrollArea QScrollBar::add-line:horizontal, QAbstractScrollArea QScrollBar::sub-line:horizontal { "
                    "width: 0px; "
                "}";
            setStyleSheet(styleSheet);
            break;
    }
    if (globalZoomSlider) {
        if (theme == 1) {
            globalZoomSlider->setStyleSheet(
                "QSlider::groove:horizontal { height: 4px; background: #4f545e; border-radius: 2px; }"
                "QSlider::handle:horizontal { background: #b8c0cc; width: 12px; margin: -4px 0; border-radius: 6px; }"
                "QSlider::handle:horizontal:hover { background: #e2e6ed; }");
        } else {
            globalZoomSlider->setStyleSheet(
                "QSlider::groove:horizontal { height: 4px; background: #cfd5df; border-radius: 2px; }"
                "QSlider::handle:horizontal { background: #5a6372; width: 12px; margin: -4px 0; border-radius: 6px; }"
                "QSlider::handle:horizontal:hover { background: #363d48; }");
        }
    }
    for (Pane *p : allPanes()) {
        p->applyTheme(theme);
    }
}

void MainWindow::showAbout() {
    QDialog dialog(this);
    dialog.setWindowTitle("About KMiller");
    dialog.setModal(true);
    dialog.resize(500, 420);

    auto *layout = new QVBoxLayout(&dialog);

    // Logo/Icon section
    auto *iconLabel = new QLabel();
    QIcon appIcon = QIcon::fromTheme(QStringLiteral("kmiller"), QIcon(QStringLiteral(":/icons/kmiller.png")));
    QPixmap icon = appIcon.pixmap(72, 72);
    if (icon.isNull()) {
        icon = QPixmap(QStringLiteral(":/icons/kmiller.png")).scaled(72, 72, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    iconLabel->setPixmap(icon);
    iconLabel->setAlignment(Qt::AlignCenter);
    layout->addWidget(iconLabel);

    // Title and version
    auto *titleLabel = new QLabel(QString("<h2>KMiller %1</h2>").arg(KMILLER_VERSION_STR));
    titleLabel->setAlignment(Qt::AlignCenter);
    layout->addWidget(titleLabel);

    // Description
    auto *descLabel = new QLabel(
        "<p align='center'><b>Finder-inspired Miller-columns file manager for Linux</b></p>"
        "<p align='center'>Built for fast Miller-column browsing, instant Quick Look previews, "
        "and safe everyday local-file workflows.</p>"
    );
    descLabel->setWordWrap(true);
    layout->addWidget(descLabel);

    layout->addSpacing(12);

    // Features
    auto *featuresLabel = new QLabel(
        "<p><b>Key Features:</b></p>"
        "<ul>"
        "<li>Miller columns with resizable dividers, double-click auto-fit, and folder chevrons</li>"
        "<li>Asynchronous Quick Look for images, multi-page PDFs, syntax-highlighted code/Markdown, archives, and folders</li>"
        "<li>Multiple view modes (Miller, Icons, Details, Compact, Search Results)</li>"
        "<li>KIO-backed file operations (copy, move, rename, trash, delete, duplicate, Undo/Redo)</li>"
        "<li>Safe archive creation, extraction, and read-only inspection</li>"
        "<li>Theme-aware Dark, Light, Finder, and system-default styles</li>"
        "</ul>"
    );
    featuresLabel->setWordWrap(true);
    layout->addWidget(featuresLabel);

    layout->addSpacing(12);

    // Credits and links
    auto *infoLabel = new QLabel(
        "<p align='center'><small>"
        "Built with Qt 6 and KDE Frameworks 6<br/>"
        "<a href='https://github.com/DiamondEyesFox/kmiller'>github.com/DiamondEyesFox/kmiller</a>"
        "</small></p>"
    );
    infoLabel->setOpenExternalLinks(true);
    infoLabel->setWordWrap(true);
    layout->addWidget(infoLabel);

    // Close button
    auto *buttonBox = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(buttonBox, &QDialogButtonBox::rejected, &dialog, &QDialog::accept);
    layout->addWidget(buttonBox);

    dialog.exec();
}

void MainWindow::goToFolder() {
    auto *dialog = new QDialog;
    DialogUtils::prepareModalDialog(dialog, this, "Go to Folder", QSize(450, 120));
    dialog->setStyleSheet(
        DialogUtils::finderDialogStyleSheet() +
        "QLineEdit { "
            "background-color: rgba(74, 78, 86, 240); "
            "color: #f5f7fa; "
            "border: 1px solid #6f7785; "
            "border-radius: 6px; "
            "padding: 4px 8px; "
            "selection-background-color: #4a90e2; "
        "}"
        "QLineEdit:focus { border-color: #6db3ff; }"
    );
    auto *layout = new QVBoxLayout(dialog);

    auto *label = new QLabel("Enter a folder path or location URL:", dialog);
    layout->addWidget(label);

    auto *lineEdit = new QLineEdit(dialog);
    lineEdit->setPlaceholderText("/path/to/folder  or  sftp://server/path");
    if (auto *p = currentPane()) {
        const QUrl cur = p->currentUrl();
        lineEdit->setText(cur.isLocalFile() ? cur.toLocalFile() : cur.toDisplayString());
    } else {
        lineEdit->setText(QDir::homePath());
    }
    lineEdit->selectAll();
    layout->addWidget(lineEdit);

    auto *completer = new QCompleter(dialog);
    auto *fsModel = new QFileSystemModel(completer);
    fsModel->setRootPath("");
    fsModel->setFilter(QDir::AllDirs | QDir::NoDotAndDotDot);
    completer->setModel(fsModel);
    completer->setCompletionMode(QCompleter::PopupCompletion);
    lineEdit->setCompleter(completer);

    auto *buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dialog);
    layout->addWidget(buttonBox);

    auto *closeOnCtrlL = new QShortcut(QKeySequence("Ctrl+L"), dialog);
    auto *closeOnCtrlShiftG = new QShortcut(QKeySequence("Ctrl+Shift+G"), dialog);

    auto acceptPath = [this, dialog, lineEdit]() {
        QString path = lineEdit->text().trimmed();
        if (path.isEmpty()) {
            dialog->close();
            return;
        }

        if (!path.startsWith(QLatin1Char('/')) && !path.startsWith(QLatin1Char('~'))
            && path.contains(QStringLiteral(":/"))) {
            const QUrl targetUrl(path);
            if (LocalFilePolicy::canBrowseLocation(targetUrl)) {
                if (auto *p = currentPane()) {
                    p->setUrl(targetUrl);
                }
                dialog->close();
            } else {
                QMessageBox::warning(this, "Unsupported Location",
                    LocalFilePolicy::unsupportedLocationMessage(targetUrl, tr("Browsing")));
            }
            return;
        }

        if (path.startsWith("~")) {
            path = QDir::homePath() + path.mid(1);
        }

        QFileInfo fi(path);
        if (fi.exists() && fi.isDir()) {
            if (auto *p = currentPane()) {
                p->setUrl(QUrl::fromLocalFile(fi.absoluteFilePath()));
            }
            dialog->close();
        } else if (fi.exists()) {
            if (auto *p = currentPane()) {
                p->setUrl(QUrl::fromLocalFile(fi.absolutePath()));
            }
            dialog->close();
        } else {
            QMessageBox::warning(this, "Invalid Path",
                QString("The path \"%1\" does not exist.").arg(path));
        }
    };

    connect(buttonBox, &QDialogButtonBox::accepted, dialog, acceptPath);
    connect(buttonBox, &QDialogButtonBox::rejected, dialog, &QDialog::close);
    connect(lineEdit, &QLineEdit::returnPressed, dialog, acceptPath);
    connect(closeOnCtrlL, &QShortcut::activated, dialog, &QDialog::close);
    connect(closeOnCtrlShiftG, &QShortcut::activated, dialog, &QDialog::close);

    DialogUtils::presentDialog(dialog, lineEdit);
}

void MainWindow::connectToServer() {
    auto *dialog = new QDialog;
    DialogUtils::prepareModalDialog(dialog, this, "Connect to Server", QSize(500, 155));
    dialog->setStyleSheet(
        DialogUtils::finderDialogStyleSheet() +
        "QLineEdit { "
            "background-color: rgba(74, 78, 86, 240); "
            "color: #f5f7fa; "
            "border: 1px solid #6f7785; "
            "border-radius: 6px; "
            "padding: 4px 8px; "
            "selection-background-color: #4a90e2; "
        "}"
        "QLineEdit:focus { border-color: #6db3ff; }"
    );
    auto *layout = new QVBoxLayout(dialog);

    auto *label = new QLabel("Server or device address:", dialog);
    layout->addWidget(label);

    auto *lineEdit = new QLineEdit(dialog);
    lineEdit->setPlaceholderText("sftp://user@server/path  or  smb://server/share");
    if (auto *p = currentPane()) {
        const QUrl cur = p->currentUrl();
        if (LocalFilePolicy::isDeviceOrRemoteUrl(cur)) {
            lineEdit->setText(cur.toDisplayString());
            lineEdit->selectAll();
        }
    }
    layout->addWidget(lineEdit);

    auto *hint = new QLabel(
        "Examples: sftp://user@host/home  •  smb://server/share  •  mtp:/  •  remote:/",
        dialog);
    hint->setStyleSheet("color: #aeb6c2; font-size: 11px;");
    hint->setWordWrap(true);
    layout->addWidget(hint);

    auto *buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dialog);
    if (auto *okBtn = buttonBox->button(QDialogButtonBox::Ok)) {
        okBtn->setText("Connect");
    }
    layout->addWidget(buttonBox);

    auto acceptUrl = [this, dialog, lineEdit]() {
        const QString raw = lineEdit->text().trimmed();
        if (raw.isEmpty()) {
            dialog->close();
            return;
        }
        const QUrl url(raw);
        if (!url.isValid() || url.scheme().isEmpty() || !LocalFilePolicy::canBrowseLocation(url)) {
            QMessageBox::warning(
                this,
                "Connect to Server",
                QStringLiteral("Unsupported address \"%1\".\n\n"
                               "Supported locations include sftp://, smb://, nfs://, ftp://, webdavs://, "
                               "mtp:/, afc:/, kdeconnect:/, and remote:/.").arg(raw));
            return;
        }
        if (auto *p = currentPane()) {
            p->setUrl(url);
        }
        dialog->close();
    };

    connect(buttonBox, &QDialogButtonBox::accepted, dialog, acceptUrl);
    connect(buttonBox, &QDialogButtonBox::rejected, dialog, &QDialog::close);
    connect(lineEdit, &QLineEdit::returnPressed, dialog, acceptUrl);

    DialogUtils::presentDialog(dialog, lineEdit);
}
