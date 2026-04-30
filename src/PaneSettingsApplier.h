#pragma once

#include <QUrl>

class KDirModel;
class KFilePreviewGenerator;
class MillerView;

class PaneSettingsApplier {
public:
    static void applyShowHiddenFiles(KDirModel *dirModel, MillerView *miller, const QUrl &currentRoot, bool show);
    static void applyShowThumbnails(KFilePreviewGenerator *previewGenerator, bool show);
    static void applyMillerColumnWidth(MillerView *miller, int width);
    static void applyFollowSymlinks(MillerView *miller, bool follow);
};
