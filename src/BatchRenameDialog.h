#pragma once

#include "BatchRenamePlanner.h"

#include <QDialog>
#include <QList>
#include <QUrl>

class QCheckBox;
class QComboBox;
class QDialogButtonBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QStackedWidget;
class QTableWidget;

class BatchRenameDialog final : public QDialog {
    Q_OBJECT
public:
    explicit BatchRenameDialog(const QList<QUrl> &urls, QWidget *parent = nullptr);

    BatchRenamePlanner::Plan currentPlan() const { return m_plan; }

private slots:
    void refreshPreview();

private:
    BatchRenamePlanner::Options collectOptions() const;

    QList<QUrl> m_urls;
    BatchRenamePlanner::Plan m_plan;

    QComboBox *m_modeBox = nullptr;
    QStackedWidget *m_modeStack = nullptr;

    // Replace mode
    QLineEdit *m_findEdit = nullptr;
    QLineEdit *m_replaceEdit = nullptr;
    QCheckBox *m_caseSensitiveCheck = nullptr;

    // Add text mode
    QLineEdit *m_addTextEdit = nullptr;
    QComboBox *m_addPositionBox = nullptr;

    // Format numbered mode
    QLineEdit *m_baseNameEdit = nullptr;
    QSpinBox *m_startIndexSpin = nullptr;
    QSpinBox *m_padWidthSpin = nullptr;

    QCheckBox *m_preserveExtCheck = nullptr;
    QTableWidget *m_previewTable = nullptr;
    QLabel *m_summaryLabel = nullptr;
    QPushButton *m_renameButton = nullptr;
};
