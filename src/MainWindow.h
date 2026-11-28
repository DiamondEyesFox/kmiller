#pragma once
#include <QMainWindow>
#include <QList>
class QAction;
class QMenu;
class QStatusBar;
class QLabel;
class QSlider;
#include <QSplitter>
#include <QTabWidget>
#include <QToolBar>
#include <QAction>
#include <KFilePlacesView>
#include <KFilePlacesModel>

class Pane;
class SettingsDialog;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    MainWindow(QWidget *parent=nullptr);
    explicit MainWindow(const QUrl &initialUrl, QWidget *parent=nullptr);
    MainWindow(const QUrl &initialUrl, bool allowRestoreTabs, QWidget *parent=nullptr);

    static QStringList filterRestorableTabPaths(const QStringList &savedPaths);
    
    // Public getters for current state (for SettingsDialog)
    bool isToolbarVisible() const { return actShowToolbar->isChecked(); }
    bool isPreviewPaneVisible() const { return actPreviewPane->isChecked(); }
    bool areHiddenFilesVisible() const { return actShowHidden->isChecked(); }
    int getCurrentTheme() const { return currentTheme; }
    int getCurrentViewMode() const;

public slots:
    void updateStatusBar(int totalFiles, int selectedFiles, qint64 selectedSize = 0, const QString &extraInfo = QString());

protected:
    void closeEvent(QCloseEvent *event) override;

private slots:
    void newTab();
    void closeCurrentTab();
    void undoLastFileOperation();
    void redoLastFileOperation();
    void placeActivated(const QUrl &url);
    void toggleToolbar(bool on);
    void openPreferences();
    void setViewIcons();
    void setViewDetails();
    void setViewCompact();
    void setViewMiller();
    void quickLook();
    void showAbout();
    void goToFolder();
    void connectToServer();
private:
    friend bool runUiRegressionQa(const QString &fixturePath);
    QAction *actPreviewPane = nullptr;

    QSplitter *splitter;
    KFilePlacesModel *placesModel;
    KFilePlacesView *placesView;
    QWidget *rightContainer;
    QTabWidget *tabs;
    QToolBar *tb;
    QAction *actNewTab;
    QAction *actCloseTab;
    QAction *actShowToolbar;
    QAction *actShowHidden;
    QAction *actPrefs;
    QAction *actQuickLook;
    QAction *actUndo = nullptr;
    QAction *actRedo = nullptr;

    // Status bar
    QLabel *statusLabel;
    QSlider *globalZoomSlider;
    
    // Current theme tracking
    int currentTheme = 0;

    void addInitialTab(const QUrl &url);
    Pane* currentPane() const;
    QList<Pane*> allPanes() const;
    void buildMenus();
    void refreshAllPanes();
    void loadSettings();
    void applyPaneSettings(Pane *pane);
    void saveSettings();
    void applyTheme(int theme);
};
