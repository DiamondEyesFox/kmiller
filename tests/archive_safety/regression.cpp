// Compile the real implementation into this TU so internal safety contracts can
// be exercised without shipping test hooks. Every fixture is disposable.
#include "../../src/ArchiveService.cpp"
#include <QDebug>
#include <functional>
#include <limits>

static void require(bool value, const char *message) {
    if (!value) { qCritical().noquote() << "FAIL:" << message; std::exit(1); }
}
static void put(const QString &path, const QByteArray &data) {
    require(QDir().mkpath(QFileInfo(path).absolutePath()), "fixture mkdir");
    QFile f(path); require(f.open(QIODevice::WriteOnly), "fixture open");
    require(f.write(data) == data.size(), "fixture write");
}
static QByteArray get(const QString &path) {
    QFile f(path); require(f.open(QIODevice::ReadOnly), "fixture read"); return f.readAll();
}

int main(int argc, char **argv) {
    qInstallMessageHandler([](QtMsgType, const QMessageLogContext &, const QString &message) {
        fprintf(stderr, "%s\n", qPrintable(message));
    });
    QCoreApplication app(argc, argv);
    int passed = 0;
    auto test = [&](const char *name, const std::function<void(const QString &)> &body) {
        QTemporaryDir fixture(QDir::tempPath() + "/kmiller-archive-safety-XXXXXX");
        require(fixture.isValid(), "fixture root"); body(fixture.path());
        qInfo().noquote() << "PASS" << name; ++passed;
    };
    using Policy = ArchiveService::ExtractConflictPolicy;
    auto zip = [](const QString &root, const QList<QPair<QString, QByteArray>> &entries) {
        const QString path = root + "/input.zip";
        KZip archive(path); require(archive.open(QIODevice::WriteOnly), "zip open");
        for (const auto &entry : entries) require(archive.writeFile(entry.first, entry.second), "zip write");
        require(archive.close(), "zip close"); return path;
    };

    test("keep-existing files and nested merge", [&](const QString &r) {
        auto z = zip(r, {{"item", "new"}, {"sub/old", "new"}, {"sub/new", "added"}});
        put(r+"/dest/item", "original"); put(r+"/dest/sub/old", "nested original");
        auto result = extractArchiveImpl(z,r+"/dest",Policy::KeepExisting);
        require(result.success, qPrintable(result.errorMessage));
        require(get(r+"/dest/item")=="original" && get(r+"/dest/sub/old")=="nested original", "keep existing bytes");
        require(get(r+"/dest/sub/new")=="added", "merge missing child");
    });
    test("type conflicts preserve whole existing object", [&](const QString &r) {
        auto z = zip(r, {{"dir/item", "new"}, {"file", "new"}});
        put(r+"/dest/dir", "original file"); put(r+"/dest/file/child", "original child");
        require(extractArchiveImpl(z,r+"/dest",Policy::KeepExisting).success,"type conflict keep");
        require(get(r+"/dest/dir")=="original file" && get(r+"/dest/file/child")=="original child","type conflicts unchanged");
    });
    test("destination root ancestor and child symlinks rejected", [&](const QString &r) {
        auto z=zip(r,{{"sub/item","intruder"}}); put(r+"/outside/item","original");
        require(QFile::link(r+"/outside",r+"/link"),"root link");
        for (const auto &dest : {r+"/link", r+"/link/nested"}) {
            auto result=extractArchiveImpl(z,dest,Policy::KeepExisting);
            require(!result.success && result.errorMessage.contains("symbolic link"),"reject root/ancestor symlink");
        }
        require(QDir().mkpath(r+"/dest"),"dest mkdir");
        require(QFile::link(r+"/outside",r+"/dest/sub"),"child symlink");
        auto result=extractArchiveImpl(z,r+"/dest",Policy::KeepExisting);
        require(!result.success && result.errorMessage.contains("symbolic link"),"reject child symlink");
        require(get(r+"/outside/item")=="original","outside preserved");
    });
    test("archive symlink rejected before destination creation", [&](const QString &r) {
        KZip a(r+"/links.zip"); require(a.open(QIODevice::WriteOnly),"link zip open");
        require(a.writeSymLink("link",r+"/outside","",""),"link zip write"); require(a.close(),"link zip close");
        auto result=extractArchiveImpl(r+"/links.zip",r+"/dest",Policy::KeepExisting);
        require(!result.success && result.errorMessage.contains("symbolic link"),"archive link rejection");
        require(!QFileInfo::exists(r+"/dest"),"no destination before validation");
    });
    test("late failure never removes destination objects", [&](const QString &r) {
        auto z=zip(r,{{"a","new"},{"b/item","new"},{"z/item","bad"}});
        put(r+"/dest/a","original"); put(r+"/outside/item","outside");
        require(QFile::link(r+"/outside",r+"/dest/z"),"late fail link");
        auto result=extractArchiveImpl(z,r+"/dest",Policy::KeepExisting);
        require(!result.success,"late failure");
        require(get(r+"/dest/a")=="original","existing original preserved");
        require(get(r+"/dest/b/item")=="new","published new subtree retained rather than unsafely unlinked");
        require(get(r+"/outside/item")=="outside","outside preserved");
    });
    test("conflict preview is depth bounded before filesystem inspection", [&](const QString &r) {
        QString deeplyNested;
        for (int i = 0; i < 130; ++i) deeplyNested += QStringLiteral("d%1/").arg(i);
        deeplyNested += QStringLiteral("item");
        const auto z = zip(r, {{deeplyNested, "data"}});
        QString error;
        const auto conflicts = listExtractionConflictsImpl(z, r + "/dest", &error);
        require(conflicts.isEmpty(), "bounded conflict preview returns no partial results");
        require(error.contains("nesting") && error.contains("safety"), "bounded conflict preview rejects depth");
    });
    test("resource ceilings reject entry count size depth ratio and free-space risk", [&](const QString &r) {
        auto z=zip(r,{{"a","12"},{"deep/child/file",QByteArray(4096,'x')}});
        ArchiveLimits limits; limits.maxEntries=1;
        require(!extractArchiveImpl(z,r+"/count",Policy::KeepExisting,{},limits).success,"entry ceiling");
        limits=ArchiveLimits{}; limits.maxSingleFileBytes=2;
        require(!extractArchiveImpl(z,r+"/single",Policy::KeepExisting,{},limits).success,"single ceiling");
        limits=ArchiveLimits{}; limits.maxExpandedBytes=3;
        require(!extractArchiveImpl(z,r+"/total",Policy::KeepExisting,{},limits).success,"total ceiling");
        limits=ArchiveLimits{}; limits.maxDepth=1;
        require(!extractArchiveImpl(z,r+"/depth",Policy::KeepExisting,{},limits).success,"depth ceiling");
        limits=ArchiveLimits{}; limits.ratioCheckFloorBytes=1; limits.maxExpansionRatio=1;
        require(!extractArchiveImpl(z,r+"/ratio",Policy::KeepExisting,{},limits).success,"ratio ceiling");
        limits=ArchiveLimits{}; limits.minimumFreeBytesAfterExtraction=std::numeric_limits<quint64>::max();
        require(!extractArchiveImpl(z,r+"/space",Policy::KeepExisting,{},limits).success,"free-space reserve");
        for(const QString &name : {"count","single","total","depth","ratio","space"})
            require(!QFileInfo::exists(r+"/"+name),"preflight has no destination writes");
    });
    test("pre-cancelled create and extract have no published output", [&](const QString &r) {
        auto z=zip(r,{{"item","data"}}); put(r+"/source","input");
        auto cancelled=std::make_shared<std::atomic_bool>(true);
        auto result=extractArchiveImpl(z,r+"/dest",Policy::KeepExisting,cancelled);
        require(!result.success && result.errorMessage.contains("cancelled"),"extract cancel");
        result=createArchiveImpl({r+"/source"},r+"/output.zip",cancelled);
        require(!result.success && result.errorMessage.contains("cancelled"),"create cancel");
        require(!QFileInfo::exists(r+"/dest") && !QFileInfo::exists(r+"/output.zip"),"cancel no publication");
    });
    test("create validates inputs and never truncates existing output", [&](const QString &r) {
        put(r+"/old.zip","existing archive bytes");
        require(!createArchiveImpl({r+"/missing"},r+"/old.zip").success,"missing create rejects");
        require(get(r+"/old.zip")=="existing archive bytes","existing archive preserved");
        put(r+"/source","input");
        require(!createArchiveImpl({r+"/source"},r+"/old.zip").success,"valid input no overwrite");
        require(!createArchiveImpl({r+"/source",r+"/missing"},r+"/new.zip").success,"validate all inputs");
        require(!QFileInfo::exists(r+"/new.zip"),"failed create not published");
        require(!createArchiveImpl({},r+"/empty.zip").success,"empty selection rejected");
        put(r+"/tree/a","a"); put(r+"/tree/b","b");
        ArchiveLimits limits; limits.maxEntries=2;
        require(!createArchiveImpl({r+"/tree"},r+"/limited.zip",{},limits).success,"create entry ceiling");
        require(!QFileInfo::exists(r+"/limited.zip"),"limited create not published");
        put(r+"/deep/a/b/item","deep");
        limits=ArchiveLimits{}; limits.maxDepth=1;
        require(!createArchiveImpl({r+"/deep"},r+"/deep.zip",{},limits).success,"create depth ceiling");
        limits=ArchiveLimits{}; limits.minimumFreeBytesAfterExtraction=std::numeric_limits<quint64>::max();
        require(!createArchiveImpl({r+"/source"},r+"/space.zip",{},limits).success,"create free-space reserve");
        require(!QFileInfo::exists(r+"/deep.zip") && !QFileInfo::exists(r+"/space.zip"),"create preflight no publication");
    });
    test("create output symlink and output-inside-source rejected", [&](const QString &r) {
        put(r+"/source/item","data"); put(r+"/outside","precious");
        require(QFile::link(r+"/outside",r+"/link.zip"),"output symlink");
        require(!createArchiveImpl({r+"/source/item"},r+"/link.zip").success,"no output link traversal");
        require(get(r+"/outside")=="precious","output link target preserved");
        require(!createArchiveImpl({r+"/source"},r+"/source/new.zip").success,"no recursive output");
    });
    test("no-replace publication helper rejects racing targets", [&](const QString &r) {
        put(r+"/temp","complete archive"); put(r+"/output","racing content");
        require(!renameNoReplace(r+"/temp",r+"/output"),"publication race no replace");
        require(get(r+"/output")=="racing content" && get(r+"/temp")=="complete archive","publication preserves both");
    });
    test("create and extract round trip common formats", [&](const QString &r) {
        put(r+"/source/item","round trip");
        for(const QString extension : {".zip",".tar",".tar.gz",".tar.bz2",".tar.xz",".7z"}) {
            auto result=createArchiveImpl({r+"/source"},r+"/output"+extension);
            require(result.success,qPrintable(extension+": "+result.errorMessage));
            result=extractArchiveImpl(r+"/output"+extension,r+"/dest"+extension,Policy::KeepExisting);
            require(result.success,qPrintable(extension+": "+result.errorMessage));
            require(get(r+"/dest"+extension+"/source/item")=="round trip","round trip contents");
        }
    });
    test("RAR is fail-closed with honest capability", [&](const QString &r) {
        require(!ArchiveService::canExtractArchive(r+"/input.rar"),"RAR capability disabled");
        auto result=extractArchiveImpl(r+"/input.rar",r+"/dest",Policy::KeepExisting);
        require(!result.success && result.errorMessage.contains("disabled"),"RAR failure message");
        require(!QFileInfo::exists(r+"/dest"),"RAR no side effects");
    });
    qInfo().noquote() << "archive_safety:" << passed << "tests passed";
    return 0;
}
