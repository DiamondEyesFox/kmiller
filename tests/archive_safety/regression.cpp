// Compile the real implementation into this TU so rollback faults can be injected
// without shipping test hooks in production. All fixtures belong to QTemporaryDir.
#include "../../src/ArchiveService.cpp"
#include <QDebug>
#include <functional>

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
    test("keep-existing type conflicts skip whole subtree", [&](const QString &r) {
        auto z = zip(r, {{"dir/item", "new"}, {"file", "new"}});
        put(r+"/dest/dir", "original file"); put(r+"/dest/file/child", "original child");
        require(extractArchiveImpl(z,r+"/dest",Policy::KeepExisting).success,"type conflict keep");
        require(get(r+"/dest/dir")=="original file" && get(r+"/dest/file/child")=="original child","type conflicts unchanged");
    });
    test("destination root and ancestor symlinks rejected", [&](const QString &r) {
        auto z=zip(r,{{"item","new"}}); require(QDir().mkpath(r+"/outside"),"outside mkdir");
        require(QFile::link(r+"/outside",r+"/link"),"root link");
        for (const auto &dest : {r+"/link", r+"/link/nested"}) {
            auto result=extractArchiveImpl(z,dest,Policy::KeepExisting);
            require(!result.success && result.errorMessage.contains("symbolic link"),"reject root/ancestor symlink");
        }
        require(QDir(r+"/outside").entryList(QDir::AllEntries|QDir::NoDotAndDotDot).isEmpty(),"outside untouched");
    });
    test("destination child and dangling symlinks rejected under both policies", [&](const QString &r) {
        auto z=zip(r,{{"sub/item","intruder"}}); put(r+"/outside/item","original");
        require(QDir().mkpath(r+"/dest"),"dest mkdir");
        require(QFile::link(r+"/outside",r+"/dest/sub"),"child symlink");
        for(auto policy : {Policy::KeepExisting,Policy::ReplaceExisting}) {
            auto result=extractArchiveImpl(z,r+"/dest",policy);
            require(!result.success && result.errorMessage.contains("symbolic link"),"reject child symlink");
            require(get(r+"/outside/item")=="original","outside preserved");
        }
        require(QFile::remove(r+"/dest/sub"),"remove owned link");
        require(QFile::link(r+"/missing",r+"/dest/sub"),"dangling symlink");
        require(!extractArchiveImpl(z,r+"/dest",Policy::KeepExisting).success,"reject dangling symlink");
        require(!QFileInfo::exists(r+"/missing"),"dangling target not created");
    });
    test("archive symlink rejected before writes", [&](const QString &r) {
        KZip a(r+"/links.zip"); require(a.open(QIODevice::WriteOnly),"link zip open");
        require(a.writeSymLink("link",r+"/outside","",""),"link zip write"); require(a.close(),"link zip close");
        auto result=extractArchiveImpl(r+"/links.zip",r+"/dest",Policy::ReplaceExisting);
        require(!result.success && result.errorMessage.contains("symbolic link"),"archive link rejection");
        require(!QFileInfo::exists(r+"/dest"),"no destination before validation");
    });
    test("private backups do not reuse PID path; hard links preserved", [&](const QString &r) {
        auto z=zip(r,{{"item","new"}}); put(r+"/dest/item","original");
        require(::link(QFile::encodeName(r+"/dest/item").constData(),QFile::encodeName(r+"/outside").constData())==0,"hard link");
        const QString old=r+"/dest/.kmiller-archive-replace-backup-"+QString::number(app.applicationPid());
        put(old+"/sentinel","precious");
        require(extractArchiveImpl(z,r+"/dest",Policy::ReplaceExisting).success,"replace");
        require(get(old+"/sentinel")=="precious","preexisting backup sentinel");
        require(get(r+"/dest/item")=="new" && get(r+"/outside")=="original","replace does not truncate shared inode");
        require(QDir(r+"/dest").entryList({".kmiller-archive-*"},QDir::Dirs|QDir::Hidden|QDir::NoDotAndDotDot).size()==1,"only owned backup cleaned");
    });
    test("replace directory/file type conflicts", [&](const QString &r) {
        auto z=zip(r,{{"dir/item","new child"},{"file","new file"}});
        put(r+"/dest/dir","old file"); put(r+"/dest/file/old","old child");
        auto result=extractArchiveImpl(z,r+"/dest",Policy::ReplaceExisting);
        require(result.success,qPrintable(result.errorMessage));
        require(get(r+"/dest/dir/item")=="new child" && get(r+"/dest/file")=="new file","replace types");
    });
    test("late extraction failure rolls back originals", [&](const QString &r) {
        auto z=zip(r,{{"a","new"},{"b/item","new"},{"z/item","bad"}});
        put(r+"/dest/a","original"); put(r+"/outside/item","outside");
        require(QFile::link(r+"/outside",r+"/dest/z"),"late fail link");
        auto result=extractArchiveImpl(z,r+"/dest",Policy::ReplaceExisting);
        require(!result.success,"late failure"); require(get(r+"/dest/a")=="original","rollback restored original");
        require(!QFileInfo::exists(r+"/dest/b"),"rollback removes new subtree");
        require(get(r+"/outside/item")=="outside","late failure containment");
    });
    test("failed rollback retains private originals and reports recovery location", [&](const QString &r) {
        QString retained;
        {
            QTemporaryDir workspace(r+"/recovery-XXXXXX"); require(workspace.isValid(),"rollback workspace");
            retained=workspace.path(); put(retained+"/0","only original");
            ArchiveExtractionTransaction transaction;
            transaction.backups.append({r+"/missing-parent/item",retained+"/0"});
            QString error="injected extraction failure";
            require(!rollbackArchiveExtraction(transaction,workspace,&error),"injected restore failure");
            require(error.contains(retained) && error.contains("retained"),"recovery path reported");
            require(!workspace.autoRemove(),"failed recovery disables cleanup");
        }
        require(get(retained+"/0")=="only original","original survives workspace destruction");
    });
    test("rollback never clobbers an unexpected new original", [&](const QString &r) {
        put(r+"/backup","original"); put(r+"/target","concurrent content"); QString error;
        require(!restoreArchiveBackups({{r+"/target",r+"/backup"}},&error),"restore no clobber");
        require(get(r+"/backup")=="original" && get(r+"/target")=="concurrent content","both preserved");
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
        require(QDir(r).entryList({".kmiller-create-*"},QDir::Files|QDir::Hidden).isEmpty(),"no create debris");
    });
    test("create output symlink and output-inside-source rejected", [&](const QString &r) {
        put(r+"/source/item","data"); put(r+"/outside","precious");
        require(QFile::link(r+"/outside",r+"/link.zip"),"output symlink");
        require(!createArchiveImpl({r+"/source/item"},r+"/link.zip").success,"no output link traversal");
        require(get(r+"/outside")=="precious","output link target preserved");
        require(!createArchiveImpl({r+"/source"},r+"/source/new.zip").success,"no recursive output");
        require(QDir().mkpath(r+"/source/sub"),"nested source");
        require(!createArchiveImpl({r+"/source"},r+"/source/sub/new.zip").success,"no nested recursive output");
        require(!QFileInfo::exists(r+"/source/new.zip"),"recursive output not created");
    });
    test("no-replace publication helper rejects racing targets", [&](const QString &r) {
        put(r+"/temp","complete archive"); put(r+"/output","racing content");
        require(!renameNoReplace(r+"/temp",r+"/output"),"publication race no replace");
        require(get(r+"/output")=="racing content" && get(r+"/temp")=="complete archive","publication preserves both");
    });
    test("create and extract round trips supported common formats", [&](const QString &r) {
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
