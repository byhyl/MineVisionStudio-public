#include "window.h"
#include <vtkPointData.h>
namespace minevision {
void Window::relativeHeight() {
    auto d = layer() ? project.data.value(layer()->source) : Source{};
    if (!d || layer()->locked || d->points.empty() || !d->supports(2) ||
        d->count != qint64(d->points.size()) || d->kind == "矢量" || !d->faces.empty()) {
        status->setText("请选择已完整载入、含 Z 且未锁定的点云。抽样数据不能计算全局相对高程");
        return;
    }
    auto target = current;
    auto pane = active;
    auto generation = epoch;
    auto job = std::make_shared<Job>();
    job->python = settings.value("python", defaultPython()).toString();
    job->root = root();
    auto o = project.origin;
    QJsonObject task{{"version", 1},
                     {"algorithm", "relative_height"},
                     {"resource", d->id},
                     {"source", d->path},
                     {"count", d->count},
                     {"crs", d->crs},
                     {"vertical", project.vertical},
                     {"unit", d->unit},
                     {"origin", QJsonArray{o[0], o[1], o[2]}},
                     {"time", now()},
                     {"fields", "ID:uint64,X:f64,Y:f64,Z:f64"}};
    auto values = std::make_shared<QVector<double>>();
    auto reply = std::make_shared<QJsonObject>();
    console->start(
        "Python · 相对高程", job,
        [=]() -> QString {
            QTemporaryDir dir;
            if (!dir.isValid())
                return "无法创建算法目录";
            QFile manifest(dir.filePath("task.json")), points(dir.filePath("points"));
            auto json = QJsonDocument(task).toJson();
            if (!manifest.open(QFile::WriteOnly) || manifest.write(json) != json.size() ||
                !points.open(QFile::WriteOnly))
                return "无法写入算法输入";
            manifest.close();
            for (const auto &p : d->points) {
                if (job->cancel)
                    return "取消";
                if (points.write((const char *)&p.index, 8) != 8 ||
                    points.write((const char *)p.xyz.data(), 24) != 24)
                    return "点记录写入失败";
            }
            points.close();
            QProcess worker;
            worker.setWorkingDirectory(dir.path());
            worker.start(job->python,
                         {"-I", "-B", "-X", "utf8", job->root + "/python/relative_height.py"});
            if (!worker.waitForStarted())
                return worker.errorString();
            QElapsedTimer timer;
            timer.start();
            while (!worker.waitForFinished(80) && worker.state() != QProcess::NotRunning)
                if (job->cancel || timer.elapsed() > 120000) {
                    worker.kill();
                    worker.waitForFinished();
                    return "计算超时或取消";
                }
            if (worker.exitStatus() != QProcess::NormalExit || worker.exitCode())
                return "算法异常退出 " + QString::fromUtf8(worker.readAllStandardError()).right(300);
            *reply = QJsonDocument::fromJson(worker.readAllStandardOutput()).object();
            QFile result(dir.filePath("result"));
            if (reply->value("resource") != d->id || reply->value("count").toInteger() != d->count ||
                !result.open(QFile::ReadOnly) || result.size() != 16 * d->count)
                return "返回资源或记录数不符";
            values->reserve(d->count);
            for (const auto &p : d->points) {
                quint64 key;
                double value;
                if (job->cancel || result.read((char *)&key, 8) != 8 ||
                    result.read((char *)&value, 8) != 8 || key != p.index || !std::isfinite(value))
                    return "标量无效或原始 ID 不匹配";
                values->append(value);
            }
            return {};
        },
        [=, this](QString error) {
            if (epoch != generation || project.data.value(d->id) != d)
                return;
            auto l = project.find(target);
            if (!error.isEmpty()) {
                status->setText(error);
                return;
            }
            if (!l || l->locked || l->source != d->id || !meshes.value(d->id))
                return;
            QString field = "相对高程 · Python";
            meshes.value(d->id)->GetPointData()->RemoveArray(("custom/" + field).toUtf8().constData());
            d->scalars[field] = std::move(*values);
            d->meta["relativeHeight"] = *reply;
            auto &s = l->style[pane];
            s.mode = 7;
            s.symbol = {{"field", field}};
            s.ramp = 2;
            inspect();
            apply();
            updateTitle();
            status->setText("已挂载相对高程 · 全量 ID 校验通过，重开工程需重新计算");
        });
}
} // namespace minevision
