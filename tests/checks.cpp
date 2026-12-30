#include "model.h"
using namespace minevision;
#define VERIFY(x)                                                                                       \
    if (!(x))                                                                                           \
        return __LINE__;
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir dir;
    auto job = std::make_shared<Job>();
    Project p;
    auto d = simulate(10000, job);
    VERIFY(d->high[2] > d->low[2] + 100)
    p.data[d->id] = d;
    Layer l;
    l.source = d->id;
    l.style[2].opacity = 37;
    l.visibility[1]=0;
    l.style[2].symbol["field"]="属性";
    p.layers << l;
    auto copy=l;copy.id=uid();copy.visibility[1]=1;p.layers<<copy;
    p.origin = d->center();
    p.layout = 3;
    auto dom = p.target("DOM"), dem = p.target("DEM");
    VERIFY(p.move(d->id, dom)) VERIFY(!p.move(p.target("栅格数据"), dom)) p.folder(dom)->name = "正射图";
    VERIFY(p.target("DOM") == dom)
    auto path = dir.filePath("中文 测试.mvsproj");
    VERIFY(p.save(path))
    auto q = Project::read(path);
    VERIFY(q.data[d->id]->parent == dom && q.folder(dom)->name == "正射图" && q.move(d->id, dem))
    VERIFY(!q.layers.first().shown(1)&&q.layers.last().shown(1)&&q.layers.first().style[2].symbol["field"]=="属性")
    VERIFY(q.data.size()==1 && q.layers.size()==2)
    VERIFY(q.id == p.id && q.layers.first().style[2].opacity == 37 && q.origin == p.origin &&
           q.layout == 3)
    QFile legacy(path);
    VERIFY(legacy.open(QIODevice::ReadOnly))
    auto old = QJsonDocument::fromJson(legacy.readAll()).object();
    legacy.close();
    old["schemaVersion"] = 1;
    old.remove("folders");
    VERIFY(legacy.open(QIODevice::WriteOnly)) legacy.write(QJsonDocument(old).toJson());
    legacy.close();
    auto migrated = Project::read(path);
    VERIFY(migrated.legacy && migrated.save(path))
    VERIFY(QDir(dir.path()).entryList({"*.v1.bak"}).size() == 1 && !Project::read(path).legacy)
    QFile bad(path);
    VERIFY(bad.open(QFile::WriteOnly)) bad.write("{}");
    bad.close();
    try {
        Project::read(path);
        return 2;
    } catch (QString &) {
    }
    for (auto file :
         {path, dir.filePath("missing.png"), dir.filePath("empty.jpg"), dir.filePath("bad.bmp")}) {
        if (file.endsWith("jpg") || file.endsWith("bmp")) {
            QFile f(file);
            VERIFY(f.open(QFile::WriteOnly)) if (file.endsWith("bmp")) f.write("bad");
        }
        try {
            load(file, job);
            return 3;
        } catch (QString &) {
        }
    }
    if (argc > 1) {
        job->root = argv[1];
        job->python = argv[2];
        job->limit = 1000;
        job->cache = dir.path();
        for (QString ext : {"las", "laz", "tif"}) {
            auto s = load(job->root + "/build/样例 数据/test." + ext, job);
            VERIFY(load(s->path, job)->meta["cacheHit"].toBool())
            QFile corrupt(s->cache + "/preview");
            VERIFY(corrupt.open(QFile::WriteOnly)) corrupt.write("bad");
            corrupt.close();
            VERIFY(!load(s->path, job)->meta["cacheHit"].toBool())
            if (ext == "tif") {
                VERIFY(s->image.width() == 512 && !s->crs.isEmpty())
            } else {
                VERIFY(s->points.size() == 1000 && s->points[1].index == 10 && s->count == 10000 &&
                       s->points[0].intensity == 1234)
            }
        }
    }
    return 0;
}
