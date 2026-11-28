#include "PaneSettingsApplier.h"

#include "MillerView.h"

#include <KDirLister>
#include <KDirModel>
#include <KFilePreviewGenerator>

void PaneSettingsApplier::applyShowHiddenFiles(KDirModel *dirModel, MillerView *miller, const QUrl &currentRoot, bool show) {
    if (dirModel) {
        if (auto *lister = dirModel->dirLister()) {
            const bool changed = (lister->showHiddenFiles() != show);
            lister->setShowHiddenFiles(show);
            if (changed && currentRoot.isValid()) {
                lister->openUrl(currentRoot, KDirLister::OpenUrlFlags(KDirLister::Reload));
            }
        }
    }
    if (miller) {
        miller->setShowHiddenFiles(show);
    }
}

void PaneSettingsApplier::applyShowThumbnails(KFilePreviewGenerator *previewGenerator, bool show) {
    if (previewGenerator) {
        previewGenerator->setPreviewShown(show);
    }
}

void PaneSettingsApplier::applyMillerColumnWidth(MillerView *miller, int width) {
    if (miller) {
        miller->setColumnWidth(width);
    }
}

void PaneSettingsApplier::applyFollowSymlinks(MillerView *miller, bool follow) {
    if (miller) {
        miller->setFollowSymlinks(follow);
    }
}
