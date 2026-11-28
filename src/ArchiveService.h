#pragma once

#include <QObject>
#include <QList>
#include <QString>
#include <QUrl>

#include <atomic>
#include <memory>

class ArchiveService : public QObject {
    Q_OBJECT

public:
    enum class ExtractConflictPolicy {
        KeepExisting,
    };

    struct PreviewEntry {
        QString path;
        quint64 size = 0;
        bool isDirectory = false;
    };

    struct PreviewResult {
        bool success = false;
        QList<PreviewEntry> entries;
        quint64 totalEntries = 0;
        quint64 totalUncompressedBytes = 0;
        bool truncated = false;
        QString errorMessage;
    };

    static QString defaultArchiveExtension();
    static QString supportedCreateFormatsHint();
    static bool canCreateArchiveAtPath(const QString &archivePath);
    static bool canExtractArchive(const QString &archivePath);
    static bool canPreviewExtractionConflicts(const QString &archivePath);
    static PreviewResult previewContents(const QString &archivePath, int maxEntries = 300);
    static QStringList listExtractionConflicts(const QUrl &archiveUrl, const QString &destinationPath, QString *errorMessage = nullptr);

    static ArchiveService *createArchive(const QList<QUrl> &urls, const QString &archivePath, QObject *parent = nullptr);
    static ArchiveService *extractArchive(const QUrl &archiveUrl,
                                          const QString &destinationPath,
                                          ExtractConflictPolicy conflictPolicy = ExtractConflictPolicy::KeepExisting,
                                          QObject *parent = nullptr);

signals:
    void finished(bool success, const QString &errorMessage);

public slots:
    void cancel();

private:
    explicit ArchiveService(QObject *parent = nullptr);

    void startCreate(const QStringList &sourcePaths, const QString &archivePath);
    void startExtract(const QString &archivePath, const QString &destinationPath, ExtractConflictPolicy conflictPolicy);

    std::shared_ptr<std::atomic_bool> m_cancelRequested;
};
