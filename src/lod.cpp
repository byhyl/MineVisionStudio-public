#include "window.h"
#include "budget.h"
#include <vtkCamera.h>
#include <vtkMatrix4x4.h>
namespace minevision {
namespace {
struct Query {
    QString path, cache, python, adapter;
    QJsonObject args;
    Work job;
    QJsonObject run(Source result = {}) const {
        QTemporaryDir tmp;
        if (!tmp.isValid())
            throw QString("无法创建工作目录");
        QFile request(tmp.filePath("request"));
        if (!request.open(QFile::WriteOnly))
            throw QString("请求写入失败");
        request.write(QJsonDocument(args).toJson());
        request.close();
        QProcess p;
        p.setWorkingDirectory(tmp.path());
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert("OPENBLAS_NUM_THREADS", "1");
        p.setProcessEnvironment(env);
        p.start(python, {"-I", "-B", "-X", "utf8", adapter + "/spatial.py", path, cache, tmp.path()});
        if (!p.waitForStarted())
            throw p.errorString();
        QElapsedTimer timer;
        timer.start();
        while (!p.waitForFinished(100) && p.state() != QProcess::NotRunning) {
            if (job->cancel || timer.elapsed() > 3600000) {
                p.kill();
                p.waitForFinished(2000);
                throw QString("取消或超时");
            }
            while (p.canReadLine())
                job->progress = p.readLine().trimmed().toInt();
        }
        if (p.exitCode() != 0 || p.exitStatus() != QProcess::NormalExit)
            throw QString("空间查询失败 ") + QString::fromUtf8(p.readAllStandardError()).right(320);
        QFile file(tmp.filePath("result"));
        if (!file.open(QFile::ReadOnly))
            throw QString("缺失索引结果");
        auto json = QJsonDocument::fromJson(file.readAll()).object();
        if (result && !json["overflow"].toBool()) {
            auto n = json["visible"].toInteger(-1);
            QFile raw(tmp.filePath("raw"));
            if (n < 0 || n > args["budget"].toInteger() || !raw.open(QFile::ReadOnly) ||
                raw.size() != n * 38)
                throw QString("结果长度异常");
            result->points.resize(n);
            for (auto &point : result->points) {
                char buf[38];
                if (raw.read(buf, 38) != 38)
                    throw QString("点记录截断");
                memcpy(point.xyz.data(), buf, 24);
                memcpy(&point.index, buf + 24, 8);
                memcpy(point.rgb, buf + 32, 3);
                memcpy(&point.intensity, buf + 35, 2);
                point.classification = buf[37];
            }
            result->meta = json;
        }
        return json;
    }
};
} // namespace
void Window::buildIndex(Source d, bool force) {
    if (d->cache.isEmpty() || d->interpreter.isEmpty() || indexing.contains(d->id))
        return;
    auto job = std::make_shared<Job>();
    indexing[d->id] = job;
    Query q{d->path, d->cache, d->interpreter, d->adapter, {{"build", true}, {"force", force}}, job};
    q.args["operation"] = d->meta.value("operation");
    d->indexState = "正在构建";
    if (d->options.value("dataset") == "cloud")
        q.args["datasetOptions"] = d->options;
    auto meta = std::make_shared<QJsonObject>();
    int gen = epoch;
    console->start(
        "空间索引 · " + d->name, job,
        [q, meta] {
            *meta = q.run();
            return QString();
        },
        [=, this](QString err) {
            if (epoch != gen || indexing.value(d->id) != job)
                return;
            indexing.remove(d->id);
            if (project.data.value(d->id) != d)
                return;
            d->indexState = err.isEmpty() ? "就绪" : "失败";
            d->error = err;
            d->meta["indexHit"] = meta->value("hit").toBool();
            d->meta["indexBytes"] = meta->value("indexBytes")
                                        .toInteger(QFileInfo(d->cache + "/cells.bin").size() +
                                                   QFileInfo(d->cache + "/nodes.bin").size());
            drawCatalog();
            inspect();
            if (err.isEmpty())
                lodTimer.start(100);
        });
}
void Window::clearDetail(int i, QString key) {
    auto v = views[i];
    for (auto id : v->requests.keys())
        if (key.isEmpty() || key == id)
            v->requests.take(id)->cancel = true;
    for (auto id : v->detail.keys())
        if (key.isEmpty() || key == id) {
            v->detail.remove(id);
            v->refined.remove(id);
            for (auto &l : project.layers)
                if (l.source == id)
                    v->remove(l.id);
        }
}
void Window::refine(int i, QRect roi) {
    auto v = views[i];
    if (!v->isVisible())
        return;
    auto camera = v->renderer->GetActiveCamera();
    auto mat = camera->GetCompositeProjectionTransformMatrix(v->renderer->GetTiledAspectRatio(), -1, 1);
    bool exact = roi.isValid();
    if (!exact)
        roi = v->rect();
    if (roi.width() < 2 || roi.height() < 2)
        return;
    QJsonArray projection;
    // 裁剪框从 Qt 左上原点转换为 OpenGL 归一化设备坐标。
    for (int row = 0; row < 4; row++)
        for (int col = 0; col < 4; col++) {
            double x = mat->GetElement(row, col);
            double w = mat->GetElement(3, col);
            if (row == 0)
                x = (v->width() * x + (v->width() - 2 * roi.x() - roi.width()) * w) / roi.width();
            if (row == 1)
                x = (v->height() * x + (2 * roi.y() + roi.height() - v->height()) * w) / roi.height();
            projection.append(x);
        }
    int consumers = 0;
    QMap<QString, int> copies;
    for (const auto &l : std::as_const(project.layers)) {
        ++copies[l.source];
        for (int j = 0; j < 4; ++j)
            if (views[j]->isVisible() && l.shown(j) && l.style[j].mode != 7 &&
                project.data.value(l.source)->indexState == "就绪")
                ++consumers;
    }
    DisplayBudget room(*this);
    for (const auto &task : std::as_const(pending)) {
        room.cpu -= DisplayBudget::pointCpu * task->limit;
        room.gpu -= 4 * DisplayBudget::pointGpu * task->limit;
    }
    const auto shared =
        std::min({room.cpu / DisplayBudget::pointCpu, room.freeRam / DisplayBudget::pointCpu,
                  room.gpu / DisplayBudget::pointGpu}) /
        std::max(1, consumers);
    room.reserveDetail(*this);
    QSet<QString> seen;
    for (auto &l : project.layers) {
        if (!l.shown(i) || l.style[i].mode == 7 || seen.contains(l.source) ||
            !v->actors.contains(l.id) || !v->actors[l.id]->GetVisibility())
            continue;
        auto d = project.data.value(l.source);
        seen.insert(l.source);
        if (!d || d->indexState != "就绪") {
            if (exact)
                status->setText("需先完成空间索引，可在资源右键菜单重建");
            continue;
        }
        double span = std::max(d->high[0] - d->low[0], d->high[1] - d->low[1]);
        if (!exact && camera->GetParallelProjection() && camera->GetParallelScale() > .28 * span &&
            !d->meta["prefix"].toBool())
            continue;
        const int replicas = std::max(1, copies.value(d->id));
        const auto available = std::min({shared, room.cpu / DisplayBudget::pointCpu,
                                         room.gpu / (DisplayBudget::pointGpu * replicas)});
        if (available < 1000) {
            status->setText("共享内存或显存预算不足，保留现有显示");
            continue;
        }
        int budget = int(std::min<qint64>(
            available, std::clamp(settings.value("limit", 1000000).toInt(), 1000, 5000000)));
        auto o = project.origin;
        auto job = std::make_shared<Job>();
        job->limit = budget;
        room.cpu -= DisplayBudget::pointCpu * budget;
        room.gpu -= DisplayBudget::pointGpu * budget * replicas;
        if (auto old = v->requests.take(d->id))
            old->cancel = true;
        v->requests[d->id] = job;
        Query q{d->path,
                d->cache,
                d->interpreter,
                d->adapter,
                {{"origin", QJsonArray{o[0], o[1], o[2]}},
                 {"matrix", projection},
                 {"budget", budget},
                 {"exact", exact}},
                job};
        if (d->options.value("dataset") == "cloud")
            q.args["datasetOptions"] = d->options;
        auto result = std::make_shared<Data>();
        QJsonArray footprint;
        for (int k = 0; k < 16; k++)
            footprint.append(mat->GetElement(k / 4, k % 4));
        result->rgb = d->rgb;
        result->fields = d->fields;
        result->unit = d->unit;
        auto meta = std::make_shared<QJsonObject>();
        auto poly = std::make_shared<Geometry>();
        int generation = epoch;
        console->start(
            exact ? "框选原始点" : "视口细化 · " + d->name, job,
            [=] {
                *meta = q.run(result);
                if (!result->points.empty() && !job->cancel)
                    *poly = minevision::geometry(result, o);
                return QString();
            },
            [=, this](QString err) {
                if (epoch != generation || project.data.value(d->id) != d ||
                    v->requests.value(d->id) != job)
                    return;
                v->requests.remove(d->id);
                if (!err.isEmpty()) {
                    if (!job->cancel)
                        status->setText(err.right(100));
                    return;
                }
                if (meta->value("overflow").toBool()) {
                    auto count = meta->value("estimated").toInteger();
                    status->setText(QString("候选 %1 点 · 约 %2 MiB，超预算，请缩小选框")
                                        .arg(count)
                                        .arg(count * 200 / 1048576));
                    return;
                }
                if (!*poly) {
                    status->setText("范围内未找到点");
                    return;
                }
                clearDetail(i, d->id);
                for (auto &layer : project.layers)
                    if (layer.source == d->id)
                        v->remove(layer.id);
                result->meta["projection"] = footprint;
                result->meta["region"] =
                    QJsonArray{roi.x(), roi.y(), roi.width(), roi.height(), v->width(), v->height()};
                v->detail[d->id] = result;
                v->refined[d->id] = *poly;
                apply();
                status->setText(QString("%1 · %2 点 · %3 块")
                                    .arg(meta->value("exact").toBool() ? "局部原始点" : "视口 LOD")
                                    .arg(result->points.size())
                                    .arg(meta->value("blocks").toInt()));
                if (active == i)
                    inspect();
            });
    }
}
void Window::exactPoint(int i, QPoint pos, Source d, QString key, bool multi) {
    auto v = views[i];
    auto cam = v->renderer->GetActiveCamera();
    auto m = cam->GetCompositeProjectionTransformMatrix(v->renderer->GetTiledAspectRatio(), -1, 1);
    QJsonArray a;
    // Crop the view frustum to a square centred on the pointer.
    for (int row = 0; row < 4; row++)
        for (int col = 0; col < 4; col++) {
            double f = m->GetElement(row, col), w = m->GetElement(3, col);
            if (row == 0)
                f = (v->width() * f + (v->width() - 2 * pos.x()) * w) / (2 * snapRadius);
            if (row == 1)
                f = (v->height() * f + (2 * pos.y() - v->height()) * w) / (2 * snapRadius);
            a.append(f);
        }
    auto o = project.origin;
    auto job = precise = std::make_shared<Job>();
    Query q{
        d->path,
        d->cache,
        d->interpreter,
        d->adapter,
        {{"origin", QJsonArray{o[0], o[1], o[2]}}, {"matrix", a}, {"budget", 250000}, {"exact", true}},
        job};
    if (d->options.value("dataset") == "cloud")
        q.args["datasetOptions"] = d->options;
    auto result = v->detail.value(d->id);
    bool hit = result && result->meta.value("exact").toBool();
    if (hit) {
        auto a = result->meta.value("region").toArray(),
             projection = result->meta.value("projection").toArray();
        hit = a.size() == 6 && projection.size() == 16 && a.at(4).toInt() == v->width() &&
              a.at(5).toInt() == v->height() &&
              QRect(a.at(0).toInt(), a.at(1).toInt(), a.at(2).toInt(), a.at(3).toInt())
                  .adjusted(snapRadius, snapRadius, -snapRadius, -snapRadius)
                  .contains(pos);
        for (int k = 0; hit && k < 16; k++)
            hit = projection.at(k).toDouble() == m->GetElement(k / 4, k % 4);
    }
    if (!hit)
        result = std::make_shared<Data>();
    std::array<double, 16> matrix;
    for (int k = 0; k < 16; k++)
        matrix[k] = a.at(k).toDouble();
    auto version = pickToken;
    auto best = std::make_shared<int>(-1);
    console->start(
        "原始点回查", job,
        [=]() -> QString {
            if (!hit && q.run(result).value("overflow").toBool())
                return "候选过多，请放大后重试";
            double depth = 2, dist = 2;
            for (int k = 0; k < int(result->points.size()); k++) {
                if (!(k % 4096) && job->cancel)
                    return "取消";
                const auto &pt = result->points[k];
                double clip[4] = {};
                for (int r = 0; r < 4; r++) {
                    clip[r] = matrix[r * 4 + 3];
                    for (int j = 0; j < 3; j++)
                        clip[r] += (pt.xyz[j] - o[j]) * matrix[r * 4 + j];
                }
                if (clip[3] <= 0)
                    continue;
                double radius = std::hypot(clip[0], clip[1]) / clip[3], z = clip[2] / clip[3];
                if (radius <= 1 && z >= -1 && z <= 1 && (z < depth || (z == depth && radius < dist))) {
                    *best = k;
                    depth = z;
                    dist = radius;
                }
            }
            return *best < 0 ? "未找到范围内的原始点" : QString();
        },
        [=, this](QString err) {
            if (version != pickToken || project.data.value(d->id) != d || !project.find(key))
                return;
            if (!err.isEmpty()) {
                status->setText(err);
                return;
            }
            lockPoint(i, key, result->points[*best], multi,
                      hit ? "索引回查 · 驻留前沿点" : "索引回查 · 前沿点");
        });
}
} // namespace minevision
