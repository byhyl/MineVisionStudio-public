#include "model.h"
#include <QImageReader>
#include <random>
namespace minevision {
void Data::bounds() {
    if (points.empty())
        throw QString("点云为空");
    low = high = points[0].xyz;
    for (auto &p : points)
        for (int i = 0; i < 3; i++) {
            double v = p.xyz[i];
            if (!std::isfinite(v) || std::abs(v) > 1e15)
                throw QString("坐标异常");
            low[i] = std::min(low[i], v);
            high[i] = std::max(high[i], v);
        }
}
Source simulate(int n, Work job) {
    auto d = std::make_shared<Data>();
    d->name = "露天矿台阶 · 模拟示例数据";
    d->path = "sample:mine";
    d->unit = "m";
    d->crs = "模拟局部坐标";
    d->rgb = true;
    d->count = n;
    std::mt19937 rng(51);
    std::uniform_real_distribution<double> u(0, 1);
    d->points.reserve(n);
    // 椭圆扰动控制矿坑轮廓，连续螺旋坡道穿过每一级平台。
    for (int k = 0; k < n; k++) {
        if (!(k % 8192)) {
            if (job->cancel)
                throw QString("取消");
            job->progress = k * 100 / n;
        }
        double a = u(rng) * 6.2831853, r = sqrt(u(rng)), x = r * cos(a), y = r * sin(a);
        double t = r * 12 + 0.56 * sin(6 * x + 2 * y) + .25 * sin(9 * y - 5 * x) +
                   .16 * sin(x * 17 + y * 11) + .045 * sin(a * 19) * r;
        double phase = t - floor(t), s = std::clamp((phase - .33) * 1.65, 0., 1.);
        double road = std::remainder(t - 3 * a / 6.2831853, 3.0);
        bool path = std::abs(road) < .105;
        double h = std::max(1.45, floor(t) + s);
        double blend = std::clamp((.31 - std::abs(road)) / .21, 0., 1.);
        h += blend * (std::max(1.45, t - road - .13) - h);
        double wave = sin(40 * x + 7 * sin(y * 16)) + sin(y * 100 + x * 54) + sin(213 * x + 123 * y);
        double z = h * 22 + wave * (path ? .12 : 1.1) + (u(rng) - .5) * (path ? .4 : 3);
        bool grass = t > 10.85 + .25 * wave;
        double light = (u(rng) - .5) * 70 + wave * 9 + sin(33 * a + 4 * r) * 12;
        double b = phase < .33 ? 166 : 93 + 32 * cos(a + 1) + 12 * sin(t * 4);
        if (path) {
            b = 209;
            light *= .36;
        }
        if (grass) {
            b = 62;
            z += u(rng) * 13;
        }
        auto byte = [](double v) { return quint8(std::clamp(v, 0., 255.)); };
        double warm = sin(4 * a + 2 * t) * 18 + 9 + 17 * cos(3 * a) + 8 * wave;
        Point p{{400000 + 540 * x, 4240000 + 435 * y, 420 + z},
                quint64(k),
                {byte(b + light + warm), byte(b + light + (grass ? 38 : 0)),
                 byte(b + light - warm - (grass ? 30 : 0))},
                0,
                0};
        if (h <= 1.45 && r < .085) {
            p.xyz[2] = 452.0;
            p.rgb[0] = 19;
            p.rgb[1] = quint8(95 + wave * 8);
            p.rgb[2] = 120;
        }
        d->points.push_back(p);
    }
    d->bounds();
    return d;
}
Source load(QString path, Work j) {
    if (path == "sample:mine")
        return simulate(std::min(j->limit, 900000), j);
    QFileInfo f(path);
    if (!f.isFile() || f.size() <= 0)
        throw QString("文件不存在或为空 ") + path;
    auto d = std::make_shared<Data>();
    d->path = f.absoluteFilePath();
    d->name = f.completeBaseName();
    d->bytes = f.size();
    auto ext = f.suffix().toLower();
    const bool dataset = !j->options.value("dataset").toString().isEmpty();
    if (!dataset && QStringList{"png", "jpg", "jpeg", "bmp"}.contains(ext)) {
        QImageReader reader(path);
        auto sz = reader.size();
        if (!sz.isValid())
            throw QString("影像头无效或缺少图像解码器");
        if (qint64(sz.width()) * sz.height() <= 8000000) {
            d->image = reader.read();
            if (d->image.isNull())
                throw reader.errorString();
            d->meta = {{"width", sz.width()}, {"height", sz.height()}, {"dtype", "Qt RGB 预览"}};
            return d;
        }
    }
    if (!QStringList{"las", "laz", "dng", "osgb", "tif", "tiff", "img", "asc", "vrt", "png", "bmp",
                     "jpg", "jpeg", "pcd", "ply",  "obj",     "stl", "glb",  "csv", "txt",
                     "xyz", "pts",  "pos", "xlsx", "geojson", "shp", "gpkg", "kml", "dxf"}
             .contains(ext))
        throw QString("不支持的格式 ") + ext;
    QTemporaryDir tmp;
    if (!tmp.isValid())
        throw QString("无法创建预览缓存");
    d->interpreter = j->python;
    d->adapter = j->root + "/python";
    auto settings = QJsonDocument(j->options).toJson(QJsonDocument::Compact);
    QByteArray identity =
        "v2.0-3/" + f.canonicalFilePath().toUtf8() + settings + QByteArray::number(j->limit);
    for (QString aux :
         {path, path + ".ovr", path + ".aux.xml", f.path() + "/" + f.completeBaseName() + ".dbf",
          f.path() + "/" + f.completeBaseName() + ".prj", f.path() + "/" + f.completeBaseName() + ".tfw",
          f.path() + "/" + f.completeBaseName() + ".shx"}) {
        QFileInfo stat(aux);
        identity += "/" + QByteArray::number(stat.size()) + ":" +
                    QByteArray::number(stat.lastModified().toMSecsSinceEpoch());
    }
    auto base =
        j->cache.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::CacheLocation) : j->cache;
    d->cache = QDir(base).absoluteFilePath(
        "mvs-v2/" +
        QString::fromLatin1(QCryptographicHash::hash(identity, QCryptographicHash::Sha256).toHex()));
    QDir().mkpath(d->cache);
    auto fetch = [](QString name) {
        QFile file(name);
        return file.open(QFile::ReadOnly) && file.size() <= 512LL * 1024 * 1024 ? file.readAll()
                                                                                : QByteArray();
    };
    auto store = [](QString name, QByteArray bytes) {
        QSaveFile f(name);
        return f.open(QFile::WriteOnly) && f.write(bytes) == bytes.size() && f.commit();
    };
    bool hit = false;
    if (!dataset && j->options.value("cache").toBool(true) && ext != "vrt" && ext != "obj") {
        QByteArray packet = fetch(d->cache + "/preview");
        if (packet.size() > 32 &&
            QCryptographicHash::hash(QByteArrayView(packet).sliced(32), QCryptographicHash::Sha256) ==
                packet.left(32)) {
            QDataStream stream(packet.sliced(32));
            hit = true;
            for (QString name : {"meta", "raw", "edges", "faces", "scalars"}) {
                QByteArray bytes;
                stream >> bytes;
                if (stream.status() != QDataStream::Ok ||
                    (!bytes.isEmpty() && !store(tmp.filePath(name), bytes))) {
                    hit = false;
                    break;
                }
            }
        }
    }
    if (!hit) {
        if (!store(tmp.filePath("request"), settings))
            throw QString("请求写入失败");
        QProcess p;
        p.setWorkingDirectory(tmp.path());
        p.start(j->python, {"-I", "-B", "-X", "utf8", j->root + "/python/read.py", path, tmp.path(),
                            QString::number(j->limit)});
        if (!p.waitForStarted())
            throw QString("请在系统设置指定含 laspy/lazrs/rasterio 的解释器");
        QElapsedTimer timer;
        timer.start();
        while (!p.waitForFinished(100) && p.state() != QProcess::NotRunning) {
            if (j->cancel || timer.elapsed() > 300000) {
                p.kill();
                p.waitForFinished();
                throw QString("已取消或读取超时");
            }
            while (p.canReadLine())
                j->progress = p.readLine().trimmed().toInt();
        }
        if (p.exitCode() || p.exitStatus() != QProcess::NormalExit)
            throw QString::fromUtf8(p.readAllStandardError()).right(600) + " 数据适配器失败";
        if (!dataset && j->options.value("cache").toBool(true) && ext != "vrt" && ext != "obj") {
            QByteArray packet;
            QDataStream stream(&packet, QIODevice::WriteOnly);
            for (QString name : {"meta", "raw", "edges", "faces", "scalars"})
                stream << fetch(tmp.filePath(name));
            if (packet.size() <= 128 * 1024 * 1024)
                store(d->cache + "/preview",
                      QCryptographicHash::hash(packet, QCryptographicHash::Sha256) + packet);
        }
    }
    QFile meta(tmp.filePath("meta")), raw(tmp.filePath("raw"));
    if (!meta.open(QFile::ReadOnly) || !raw.open(QFile::ReadOnly))
        throw QString("缺少解析结果");
    auto m = d->meta = QJsonDocument::fromJson(meta.readAll()).object();
    d->meta["cacheHit"] = hit;
    if (dataset) {
        d->bytes = m["totalBytes"].toInteger(d->bytes);
        if (m["dataset"] == "osgb")
            return d; // Catalogue only. No synthetic geometry or texture.
    }
    d->crs = m["crs"].toString();
    d->unit = m["unit"].toString();
    if (m.contains("count")) {
        d->count = m["count"].toInteger();
        d->rgb = m["rgb"].toBool();
        d->fields = m["fields"].toBool();
        // 小端、紧密排列的磁盘记录不能按 C++ 结构体对齐直接解释。
        if (raw.size() % 38 || raw.size() / 38 > j->limit)
            throw QString("点记录长度异常");
        d->points.resize(raw.size() / 38);
        for (auto &v : d->points) {
            char buf[38];
            if (raw.read(buf, 38) != 38)
                throw QString("记录截断");
            memcpy(v.xyz.data(), buf, 24);
            memcpy(&v.index, buf + 24, 8);
            memcpy(v.rgb, buf + 32, 3);
            memcpy(&v.intensity, buf + 35, 2);
            v.classification = buf[37];
        }
        d->bounds();
        auto columns = m["scalarFields"].toArray();
        if (!columns.empty()) {
            QFile file(tmp.filePath("scalars"));
            qint64 stride = qint64(d->points.size()) * sizeof(double);
            if (!file.open(QFile::ReadOnly) || file.size() > 128LL * 1024 * 1024 ||
                file.size() != stride * columns.size())
                throw QString("点云标量列长度异常");
            for (auto field : columns) {
                auto key = field.toString();
                if (key.isEmpty() || d->scalars.contains(key) || j->cancel)
                    throw QString("标量列重复、无效或已取消");
                auto &column = d->scalars[key];
                column.resize(d->points.size());
                if (file.read(reinterpret_cast<char *>(column.data()), stride) != stride)
                    throw QString("点云标量列截断");
            }
        }
        for (int i = 0; i < 3 && m["low"].toArray().size() == 3 && m["high"].toArray().size() == 3;
             i++) {
            d->low[i] = m["low"].toArray()[i].toDouble();
            d->high[i] = m["high"].toArray()[i].toDouble();
        }
        for (QString key : {"faces", "edges"})
            if (m[key].toInt() > 0) {
                auto bytes = fetch(tmp.filePath(key));
                auto &idx = key == "faces" ? d->faces : d->edges;
                if (bytes.size() != qint64(m[key].toInt()) * (key == "faces" ? 12 : 8))
                    throw QString("拓扑数据损坏");
                idx.resize(bytes.size() / 4);
                memcpy(idx.data(), bytes.data(), bytes.size());
                for (auto x : idx)
                    if (x >= d->points.size())
                        throw QString("索引越界");
            }
    } else {
        int w = m["w"].toInt(), h = m["h"].toInt();
        if (w < 1 || w > 3072 || h < 1 || h > 3072 || raw.size() != 4 * w * h)
            throw QString("栅格尺寸异常");
        auto bytes = raw.readAll();
        d->image = QImage((uchar *)bytes.data(), w, h, 4 * w, QImage::Format_RGBA8888).copy();
    }
    return d;
}
} // namespace minevision
