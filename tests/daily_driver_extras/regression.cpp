#include "BatchRenameDialog.h"
#include "BatchRenamePlanner.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QPushButton>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QUrl>

#include <cstdio>

namespace {

int failures = 0;

void check(bool condition, const char *label) {
    fprintf(stderr, "%s daily-driver-extras: %s\n", condition ? "PASS" : "FAIL", label);
    if (!condition) {
        ++failures;
    }
}

} // namespace

int main(int argc, char *argv[]) {
    QApplication app(argc, argv);

    QTemporaryDir temp;
    check(temp.isValid(), "temporary fixture created");
    if (!temp.isValid()) return 1;

    const QString f1 = temp.filePath(QStringLiteral("draft_report.txt"));
    const QString f2 = temp.filePath(QStringLiteral("draft_bundle.tar.gz"));
    const QString f3 = temp.filePath(QStringLiteral("existing_final.txt"));
    for (const QString &p : {f1, f2, f3}) {
        QFile f(p);
        check(f.open(QIODevice::WriteOnly) && f.write("x\n") == 2, "fixture file created");
    }

    const QList<QUrl> batch = {QUrl::fromLocalFile(f1), QUrl::fromLocalFile(f2)};

    // 1. Replace text preserving compound extensions
    {
        BatchRenamePlanner::Options opt;
        opt.mode = BatchRenamePlanner::Mode::ReplaceText;
        opt.findText = QStringLiteral("draft");
        opt.replaceText = QStringLiteral("final");
        opt.preserveExtension = true;
        const auto plan = BatchRenamePlanner::buildPlan(batch, opt);
        check(plan.canExecute() && plan.changedCount == 2 && plan.errorCount == 0,
              "replace mode builds conflict-free plan");
        check(plan.items.at(0).proposedName == QStringLiteral("final_report.txt")
              && plan.items.at(1).proposedName == QStringLiteral("final_bundle.tar.gz"),
              "replace mode preserves simple and compound extensions");
    }

    // 2. Add text prefix and suffix before extension
    {
        BatchRenamePlanner::Options opt;
        opt.mode = BatchRenamePlanner::Mode::AddText;
        opt.addText = QStringLiteral("_v2");
        opt.addAsPrefix = false;
        opt.preserveExtension = true;
        const auto plan = BatchRenamePlanner::buildPlan(batch, opt);
        check(plan.canExecute()
              && plan.items.at(0).proposedName == QStringLiteral("draft_report_v2.txt")
              && plan.items.at(1).proposedName == QStringLiteral("draft_bundle_v2.tar.gz"),
              "suffix inserts before simple and compound extensions");
    }

    // 3. Format with sequential zero-padded numbering
    {
        BatchRenamePlanner::Options opt;
        opt.mode = BatchRenamePlanner::Mode::FormatNumbered;
        opt.baseName = QStringLiteral("Archive");
        opt.startIndex = 5;
        opt.zeroPadWidth = 3;
        opt.preserveExtension = true;
        const auto plan = BatchRenamePlanner::buildPlan(batch, opt);
        check(plan.canExecute()
              && plan.items.at(0).proposedName == QStringLiteral("Archive 005.txt")
              && plan.items.at(1).proposedName == QStringLiteral("Archive 006.tar.gz"),
              "format numbering applies start index, zero-padding, and preserves extensions");
    }

    // 4. Rejects path-traversal / slash invalid names
    {
        BatchRenamePlanner::Options opt;
        opt.mode = BatchRenamePlanner::Mode::AddText;
        opt.addText = QStringLiteral("../evil/");
        opt.addAsPrefix = true;
        const auto plan = BatchRenamePlanner::buildPlan(batch, opt);
        check(!plan.canExecute() && plan.errorCount == 2,
              "path traversal characters blocked in batch rename");
    }

    // 5. Rejects intra-batch duplicate targets
    {
        BatchRenamePlanner::Options opt;
        opt.mode = BatchRenamePlanner::Mode::ReplaceText;
        opt.findText = QStringLiteral("draft_report");
        opt.replaceText = QStringLiteral("same");
        opt.preserveExtension = false;
        const QList<QUrl> sameExt = {
            QUrl::fromLocalFile(f1),
            QUrl::fromLocalFile(temp.filePath(QStringLiteral("same.txt")))
        };
        QFile sameFile(temp.filePath(QStringLiteral("same.txt")));
        check(sameFile.open(QIODevice::WriteOnly), "collision fixture created");
        sameFile.close();
        const auto plan = BatchRenamePlanner::buildPlan(sameExt, opt);
        check(!plan.canExecute() && plan.errorCount >= 1,
              "collision with another selected item blocked");
        QFile::remove(temp.filePath(QStringLiteral("same.txt")));
    }

    // 6. Rejects on-disk collision with unselected existing file
    {
        BatchRenamePlanner::Options opt;
        opt.mode = BatchRenamePlanner::Mode::ReplaceText;
        opt.findText = QStringLiteral("draft_report");
        opt.replaceText = QStringLiteral("existing_final");
        const auto plan = BatchRenamePlanner::buildPlan({QUrl::fromLocalFile(f1)}, opt);
        check(!plan.canExecute() && plan.errorCount == 1,
              "collision with existing unselected file on disk blocked");
    }

    // 7. Rejects non-local URLs
    {
        BatchRenamePlanner::Options opt;
        opt.mode = BatchRenamePlanner::Mode::AddText;
        opt.addText = QStringLiteral("pre_");
        const auto plan = BatchRenamePlanner::buildPlan({QUrl(QStringLiteral("sftp://example.com/a.txt"))}, opt);
        check(!plan.canExecute() && plan.errorCount == 1,
              "non-local URL rejected by batch rename planner");
    }

    // 8. BatchRenameDialog smoke test
    {
        BatchRenameDialog dlg(batch);
        auto *table = dlg.findChild<QTableWidget *>();
        check(table && table->rowCount() == 2, "BatchRenameDialog populates preview table");
    }

    return failures == 0 ? 0 : 1;
}
