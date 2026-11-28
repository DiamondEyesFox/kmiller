#include "BatchRenameDialog.h"

#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTableWidget>
#include <QVBoxLayout>

BatchRenameDialog::BatchRenameDialog(const QList<QUrl> &urls, QWidget *parent)
    : QDialog(parent),
      m_urls(urls) {
    setWindowTitle(tr("Batch Rename (%1 items)").arg(urls.size()));
    setModal(true);
    resize(660, 480);

    auto *mainLayout = new QVBoxLayout(this);

    auto *modeRow = new QHBoxLayout;
    modeRow->addWidget(new QLabel(tr("Rename Mode:"), this));
    m_modeBox = new QComboBox(this);
    m_modeBox->addItems({tr("Replace Text"), tr("Add Text"), tr("Format with Numbering")});
    modeRow->addWidget(m_modeBox, 1);
    mainLayout->addLayout(modeRow);

    m_modeStack = new QStackedWidget(this);

    // 0: Replace Text
    {
        auto *page = new QWidget(m_modeStack);
        auto *form = new QFormLayout(page);
        m_findEdit = new QLineEdit(page);
        m_findEdit->setPlaceholderText(tr("Text to find"));
        m_replaceEdit = new QLineEdit(page);
        m_replaceEdit->setPlaceholderText(tr("Replacement text (leave empty to remove)"));
        m_caseSensitiveCheck = new QCheckBox(tr("Case sensitive"), page);
        form->addRow(tr("Find:"), m_findEdit);
        form->addRow(tr("Replace with:"), m_replaceEdit);
        form->addRow(QString(), m_caseSensitiveCheck);
        m_modeStack->addWidget(page);
    }

    // 1: Add Text
    {
        auto *page = new QWidget(m_modeStack);
        auto *form = new QFormLayout(page);
        m_addTextEdit = new QLineEdit(page);
        m_addTextEdit->setPlaceholderText(tr("Text to insert"));
        m_addPositionBox = new QComboBox(page);
        m_addPositionBox->addItems({tr("Before name (prefix)"), tr("After name (suffix)")});
        form->addRow(tr("Text:"), m_addTextEdit);
        form->addRow(tr("Position:"), m_addPositionBox);
        m_modeStack->addWidget(page);
    }

    // 2: Format Numbered
    {
        auto *page = new QWidget(m_modeStack);
        auto *form = new QFormLayout(page);
        m_baseNameEdit = new QLineEdit(page);
        m_baseNameEdit->setPlaceholderText(tr("e.g., Photo"));
        m_startIndexSpin = new QSpinBox(page);
        m_startIndexSpin->setRange(0, 999999);
        m_startIndexSpin->setValue(1);
        m_padWidthSpin = new QSpinBox(page);
        m_padWidthSpin->setRange(1, 6);
        m_padWidthSpin->setValue(2);
        form->addRow(tr("Base Name:"), m_baseNameEdit);
        form->addRow(tr("Start Number:"), m_startIndexSpin);
        form->addRow(tr("Digits (zero-pad):"), m_padWidthSpin);
        m_modeStack->addWidget(page);
    }

    mainLayout->addWidget(m_modeStack);

    m_preserveExtCheck = new QCheckBox(tr("Preserve file extensions"), this);
    m_preserveExtCheck->setChecked(true);
    mainLayout->addWidget(m_preserveExtCheck);

    m_previewTable = new QTableWidget(this);
    m_previewTable->setColumnCount(3);
    m_previewTable->setHorizontalHeaderLabels({tr("Current Name"), tr("New Name"), tr("Status")});
    m_previewTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_previewTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_previewTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_previewTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_previewTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_previewTable->verticalHeader()->setVisible(false);
    mainLayout->addWidget(m_previewTable, 1);

    m_summaryLabel = new QLabel(this);
    mainLayout->addWidget(m_summaryLabel);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    m_renameButton = buttons->addButton(tr("Rename"), QDialogButtonBox::AcceptRole);
    m_renameButton->setEnabled(false);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    mainLayout->addWidget(buttons);

    connect(m_modeBox, qOverload<int>(&QComboBox::currentIndexChanged), m_modeStack, &QStackedWidget::setCurrentIndex);
    connect(m_modeBox, qOverload<int>(&QComboBox::currentIndexChanged), this, &BatchRenameDialog::refreshPreview);
    connect(m_findEdit, &QLineEdit::textChanged, this, &BatchRenameDialog::refreshPreview);
    connect(m_replaceEdit, &QLineEdit::textChanged, this, &BatchRenameDialog::refreshPreview);
    connect(m_caseSensitiveCheck, &QCheckBox::toggled, this, &BatchRenameDialog::refreshPreview);
    connect(m_addTextEdit, &QLineEdit::textChanged, this, &BatchRenameDialog::refreshPreview);
    connect(m_addPositionBox, qOverload<int>(&QComboBox::currentIndexChanged), this, &BatchRenameDialog::refreshPreview);
    connect(m_baseNameEdit, &QLineEdit::textChanged, this, &BatchRenameDialog::refreshPreview);
    connect(m_startIndexSpin, qOverload<int>(&QSpinBox::valueChanged), this, &BatchRenameDialog::refreshPreview);
    connect(m_padWidthSpin, qOverload<int>(&QSpinBox::valueChanged), this, &BatchRenameDialog::refreshPreview);
    connect(m_preserveExtCheck, &QCheckBox::toggled, this, &BatchRenameDialog::refreshPreview);

    refreshPreview();
}

BatchRenamePlanner::Options BatchRenameDialog::collectOptions() const {
    BatchRenamePlanner::Options opt;
    const int idx = m_modeBox->currentIndex();
    if (idx == 0) {
        opt.mode = BatchRenamePlanner::Mode::ReplaceText;
    } else if (idx == 1) {
        opt.mode = BatchRenamePlanner::Mode::AddText;
    } else {
        opt.mode = BatchRenamePlanner::Mode::FormatNumbered;
    }
    opt.findText = m_findEdit->text();
    opt.replaceText = m_replaceEdit->text();
    opt.caseSensitive = m_caseSensitiveCheck->isChecked();
    opt.addText = m_addTextEdit->text();
    opt.addAsPrefix = (m_addPositionBox->currentIndex() == 0);
    opt.baseName = m_baseNameEdit->text();
    opt.startIndex = m_startIndexSpin->value();
    opt.zeroPadWidth = m_padWidthSpin->value();
    opt.preserveExtension = m_preserveExtCheck->isChecked();
    return opt;
}

void BatchRenameDialog::refreshPreview() {
    m_plan = BatchRenamePlanner::buildPlan(m_urls, collectOptions());
    m_previewTable->setRowCount(m_plan.items.size());

    for (int row = 0; row < m_plan.items.size(); ++row) {
        const auto &item = m_plan.items.at(row);
        auto *curCell = new QTableWidgetItem(item.currentName);
        auto *newCell = new QTableWidgetItem(item.proposedName);
        QString statusText = tr("Unchanged");
        if (!item.valid()) {
            statusText = item.error;
        } else if (item.changed) {
            statusText = tr("Ready");
        }
        auto *statusCell = new QTableWidgetItem(statusText);
        if (!item.valid()) {
            const QColor errColor(QStringLiteral("#e05252"));
            newCell->setForeground(errColor);
            statusCell->setForeground(errColor);
        }
        m_previewTable->setItem(row, 0, curCell);
        m_previewTable->setItem(row, 1, newCell);
        m_previewTable->setItem(row, 2, statusCell);
    }

    if (m_plan.errorCount > 0) {
        m_summaryLabel->setText(tr("%1 issue(s) must be resolved before renaming.").arg(m_plan.errorCount));
    } else if (m_plan.changedCount == 0) {
        m_summaryLabel->setText(tr("No file names will change."));
    } else {
        m_summaryLabel->setText(tr("Ready to rename %1 of %2 item(s).").arg(m_plan.changedCount).arg(m_plan.items.size()));
    }
    m_renameButton->setEnabled(m_plan.canExecute());
}
