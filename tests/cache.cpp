#include "cache.h"
using namespace minevision;
#define CHECK(x)                                                                                        \
    if (!(x))                                                                                           \
    return __LINE__
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir work;
    CHECK(work.isValid());
    PreviewStore store(work.path(), work.filePath("private"));
    auto create = [&](QString name) {
        auto folder = work.filePath("mvs-v2/" + name);
        QDir().mkpath(folder);
        QFile out(folder + "/preview");
        QByteArray payload(150, 'A');
        if (!out.open(QFile::WriteOnly) ||
            out.write(QCryptographicHash::hash(payload, QCryptographicHash::Sha256) + payload) != 182)
            return QString();
        return folder;
    };
    QString a = create(QString(64, 'a')), b = create(QString(64, 'b')), c = create(QString(64, 'c')),
            other = create("user");
    CHECK(!a.isEmpty() && !b.isEmpty() && !c.isEmpty() && !other.isEmpty());
    auto active = work.filePath("使用中.las").toCaseFolded();
    CHECK(store.update(4096, {}, a, active, true).bytes == 182);
    CHECK(store.update(4096, {}, b, work.filePath("old.las"), true).bytes == 364);
    CHECK(store.update(4096, {}, c, work.filePath("changed.las"), true).bytes == 546);
    QFile changed(c + "/preview");
    CHECK(changed.open(QFile::ReadWrite) && changed.seek(100) && changed.write("x") == 1);
    changed.close();
    CHECK(store.update(0, {active}, other, work.filePath("other.las"), true).removed == 182);
    CHECK(!QFileInfo::exists(b + "/preview") && QFileInfo::exists(a + "/preview"));
    CHECK(QFileInfo::exists(other + "/preview") && QFileInfo::exists(c + "/preview"));
    ++PreviewStore::revision;
    CHECK(store.update(0, {}).removed == 0);
    CHECK(store.update(0, {}, {}, {}, false, 1).removed == 182);
    return 0;
}
