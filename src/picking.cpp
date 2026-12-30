#include "window.h"
#include <vtkPointPicker.h>
#include <vtkCamera.h>
namespace minevision {
namespace {
void crosshair(QPainter &p, QPoint c, int radius, QColor color) {
    p.save();
    p.translate(c);
    for (auto pen : {QPen(Qt::black, 3), QPen(color, 1)}) {
        p.setPen(pen);
        for (int d : {-1, 1}) {
            p.drawLine(d * 3, 0, d * radius, 0);
            p.drawLine(0, d * 3, 0, d * radius);
        }
    }
    p.restore();
}
QString number(double d) { return QString::number(d, 'f', 7); }
void drawCard(QPainter &p, QWidget *v, QPoint c, QJsonObject m, bool hover, bool own) {
    p.save();
    crosshair(p, c, 13, hover ? Qt::white : QColor("#56f5de"));
    if (!hover && own) {
        auto text = m["text"].toString();
        QFont font = p.font();
        font.setPixelSize(12);
        p.setFont(font);
        auto b = p.boundingRect(QRect(0, 0, qMax(40, v->width() - 30), 200), Qt::TextWordWrap, text)
                     .adjusted(-7, -5, 7, 5);
        b.moveTo(qBound(0, c.x() + 15 + b.width() > v->width() ? c.x() - 15 - b.width() : c.x() + 15,
                        qMax(0, v->width() - b.width())),
                 qBound(0, c.y() + 12, qMax(0, v->height() - b.height())));
        p.setPen(QColor("#60c6ce"));
        p.setBrush(QColor(13, 27, 40, 223));
        p.drawRoundedRect(b, 5, 5);
        p.setPen(Qt::white);
        p.drawText(b.adjusted(7, 5, -7, -5), Qt::TextWordWrap, text);
    }
    p.restore();
}
} // namespace
void Window::attachQuery(RasterView *r, int i) {
    if (querying)
        r->viewport()->setCursor(view()->cursor());
    r->requestLock = [this, r, i](bool) -> qint64 {
        if (!querying)
            return 0;
        if (precise)
            precise->cancel = true;
        ++pickToken;
        if (r->src->provider != "GDAL" || r->src->crs.isEmpty() ||
            !r->src->meta["affineValid"].toBool() || (i < 4 && panes[i].kind->currentIndex() == 2)) {
            status->setText("没有可靠地理配准，只显示像素值");
            return 0;
        }
        return pickToken;
    };
    r->sample = [this, r, i](QJsonObject reply) {
        if (!querying || r->src->crs.isEmpty() || !r->src->meta["affineValid"].toBool() ||
            (i < 4 && panes[i].kind->currentIndex() == 2))
            return;
        bool click = reply.contains("token");
        if (click && reply["token"].toInteger() != qint64(pickToken))
            return;
        auto xy = reply["xy"].toArray(), px = reply["pixel"].toArray();
        if (!reply["valid"].toBool() || !xy.at(0).isDouble() || !xy.at(1).isDouble()) {
            hoverPoint = {};
            redrawMarks();
            status->setText("无有效栅格像素");
            return;
        }
        auto layer = project.find(r->key);
        if (!layer)
            return;
        auto d = r->src;
        bool dem = QStringList{"DEM", "DSM", "DTM"}.contains(d->type);
        QJsonValue z = dem ? reply["elevation"] : QJsonValue();
        auto id = QString::number(px[1].toInteger() * d->meta["width"].toInteger() + px[0].toInteger());
        auto kind = dem ? d->type + " 像元中心" : "像元中心";
        bool multi = reply["multi"].toBool();
        auto text =
            QString(
                "#%1  %2  ·  %3 (%4,%5)\nX %6   Y %7\nZ %8   ·   高程基准未统一\n%9  ·  经纬度未转换")
                .arg(multi ? project.marks.size() + 1 : 1)
                .arg(layer->name.left(18), kind)
                .arg(px[0].toInt())
                .arg(px[1].toInt())
                .arg(number(xy[0].toDouble()), number(xy[1].toDouble()),
                     z.isDouble() ? number(z.toDouble()) : "未知", d->crs.left(32));
        QJsonObject m{{"text", text}, {"layer", r->key}, {"name", layer->name}, {"crs", d->crs},
                      {"id", id},     {"x", xy.at(0)},   {"y", xy.at(1)},       {"z", z},
                      {"view", i},    {"type", kind},    {"pixel", px}};
        if (click) {
            if (!multi)
                project.marks = {};
            project.marks.append(m);
            hoverPoint = {};
            updateTitle();
            status->setText(text.simplified());
        } else
            hoverPoint = m;
        redrawMarks();
    };
    r->drawMarks = [this, r, i](QPainter &p) {
        auto g = r->src->meta.value("geo").toArray();
        if (g.size() != 6 || !r->src->meta.value("affineValid").toBool() ||
            (i < 4 && panes[i].kind->currentIndex() == 2))
            return;
        QTransform t(g[0].toDouble(), g[3].toDouble(), g[1].toDouble(), g[4].toDouble(), g[2].toDouble(),
                     g[5].toDouble());
        if (!t.isInvertible())
            return;
        auto mark = [&](QJsonObject m, bool hover) {
            if (m.empty() || r->src->crs.isEmpty() || m["crs"] != r->src->crs ||
                !project.find(m["layer"].toString()))
                return;
            bool own = m["view"].toInt() == i && m["layer"] == r->key;
            if (!own && !linkedPointer)
                return;
            auto px = t.inverted().map(QPointF(m["x"].toDouble(), m["y"].toDouble()));
            if (!r->scene.sceneRect().contains(px))
                return;
            auto pos = r->mapFromScene(px);
            if (r->viewport()->rect().contains(pos))
                drawCard(p, r->viewport(), pos, m, hover, own);
        };
        for (auto m : project.marks)
            mark(m.toObject(), false);
        mark(hoverPoint, true);
    };
}
void Window::redrawMarks() {
    auto update = [this](RasterView *r) {
        if (!r || !r->isVisible())
            return;
        r->viewport()->update();
    };
    for (auto &pane : panes)
        update(pane.r);
    update(image());
    for (auto v : views)
        v->hud->update();
}
void Window::queryMode(bool on) {
    querying = on;
    pointTimer.stop();
    hoverPoint = {};
    ++pickToken;
    if (precise)
        precise->cancel = true;
    actions["复制查询"]->setEnabled(on);
    for (auto v : views) {
        v->tool = on ? "查询" : "选择";
        v->setMouseTracking(on);
        if (on) {
            auto dpi = v->devicePixelRatioF();
            QPixmap cursor(qRound(39 * dpi), qRound(39 * dpi));
            cursor.fill(Qt::transparent);
            cursor.setDevicePixelRatio(dpi);
            QPainter p(&cursor);
            crosshair(p, {19, 19}, 17, Qt::white);
            p.end();
            v->setCursor(QCursor(cursor, 19, 19));
        } else
            v->unsetCursor();
    }
    auto cursor = [this, on](RasterView *r) {
        if (!r)
            return;
        if (on)
            r->viewport()->setCursor(view()->cursor());
        else
            r->viewport()->unsetCursor();
    };
    for (auto &p : panes)
        cursor(p.r);
    for (int j = 1; j < tabs->count(); j++)
        cursor(dynamic_cast<RasterView *>(tabs->widget(j)));
    redrawMarks();
    if (on)
        status->setText("单击锁定 · Ctrl 加点 · Delete 删除末点 · Esc 退出");
}
void Window::removeMark() {
    ++pickToken;
    if (precise)
        precise->cancel = true;
    if (!project.marks.empty()) {
        project.marks.removeLast();
        updateTitle();
        redrawMarks();
    }
}
void Window::pointAt(int i, QPoint pos, bool click, bool multi) {
    if (!querying)
        return;
    if (click) {
        ++pickToken;
        if (precise)
            precise->cancel = true;
    }
    auto v = views[i];
    vtkNew<vtkPointPicker> picker;
    picker->SetTolerance(snapRadius / std::max(1., std::hypot(v->width(), v->height())));
    double dpi = v->devicePixelRatioF();
    hoverPoint = {};
    redrawMarks();
    if (!picker->Pick(pos.x() * dpi, (v->height() - 1 - pos.y()) * dpi, 0, v->renderer)) {
        status->setText("未拾取到可见点");
        return;
    }
    for (auto &l : project.layers) {
        if (v->actors.value(l.id).GetPointer() != picker->GetActor())
            continue;
        auto d = project.data.value(l.source);
        auto shown = l.style[i].mode == 7 ? d : v->detail.value(l.source, d);
        auto idx = picker->GetPointId();
        if (idx < 0 || idx >= qint64(shown->points.size()))
            return;
        auto &pt = shown->points[idx];
        if (click && d->indexState == "就绪" && d->count > qint64(d->points.size())) {
            status->setText("正在精确定位");
            exactPoint(i, pos, d, l.id, multi);
            return;
        }
        lockPoint(i, l.id, pt, multi,
                  click ? (d->count == qint64(d->points.size()) ? "驻留顶点" : "显示样本") : "悬停");
        return;
    }
}
void Window::lockPoint(int i, QString key, const Point &pt, bool multi, QString type) {
    auto l = project.find(key);
    if (!l)
        return;
    auto d = project.data.value(l->source);
    auto a = pt.xyz;
    bool hasZ = d->supports(2);
    bool hover = type == "悬停";
    int id = multi ? project.marks.size() + 1 : 1;
    auto crs = d->crs.isEmpty() ? QString("未知") : d->crs;
    QString fid;
    if (d->provider == "Fiona") {
        for (auto item : d->meta["featureRanges"].toArray()) {
            auto row = item.toArray();
            if (pt.index >= quint64(row.at(0).toInteger()) &&
                pt.index < quint64(row.at(1).toInteger())) {
                fid = row.at(2).toString();
                break;
            }
        }
        if (!fid.isEmpty())
            type += " FID " + fid + " · 顶点";
    }
    auto text =
        QString("#%1  %2  ·  %3  ID %4\nX  %5     Y  %6\nZ  %7   ·   高程基准未统一\n%8   ·   %9")
            .arg(id)
            .arg(l->name.left(22), type)
            .arg(pt.index)
            .arg(number(a[0]), number(a[1]), hasZ ? number(a[2]) : QString("未知"), crs.left(25),
                 crs == "EPSG:4326" || crs == "EPSG:4490" ? "X 经度 / Y 纬度" : "经纬度未转换");
    status->setText(text.simplified());
    status->setToolTip(text);
    QJsonObject m{{"source_fid", fid}, {"text", text},
                  {"layer", key},      {"crs", crs},
                  {"name", l->name},   {"id", QString::number(pt.index)},
                  {"view", i},         {"x", a[0]},
                  {"y", a[1]},         {"z", hasZ ? QJsonValue(a[2]) : QJsonValue()},
                  {"type", type}};
    if (hover)
        hoverPoint = m;
    else {
        hoverPoint = {};
        if (!multi)
            project.marks = {};
        project.marks.append(m);
        updateTitle();
    }
    redrawMarks();
}
void Window::overlay(int i, QPainter &p) {
    auto v = views[i];
    auto &r = v->renderer;
    auto dpi = v->devicePixelRatioF();
    auto mark = [&](QJsonObject m, bool hover) {
        if (m.empty())
            return;
        bool own = m["view"].toInt() == i;
        if (!own && (!linkedPointer || m["crs"] == "未知" || !m["z"].isDouble()))
            return;
        if (!project.find(m["layer"].toString()))
            return;
        if (!own || m.contains("pixel")) {
            bool match = false;
            for (auto &l : project.layers)
                if (l.shown(i) && !project.data[l.source]->points.empty() &&
                    m["crs"] == project.data[l.source]->crs)
                    match = true;
            if (!linkedPointer || !match || !m["z"].isDouble())
                return;
            own = false;
        }
        r->SetWorldPoint(m["x"].toDouble() - project.origin[0], m["y"].toDouble() - project.origin[1],
                         (m["z"].isDouble()
                              ? m["z"].toDouble()
                              : project.data[project.find(m["layer"].toString())->source]->low[2]) -
                             project.origin[2],
                         1);
        r->WorldToDisplay();
        auto q = r->GetDisplayPoint();
        if (q[2] < 0 || q[2] > 1 || !std::isfinite(q[0]) || !std::isfinite(q[1]))
            return;
        QPoint c(qRound(q[0] / dpi), v->height() - 1 - qRound(q[1] / dpi));
        if (!v->rect().contains(c))
            return;
        drawCard(p, v, c, m, hover, own);
    };
    for (auto m : project.marks)
        mark(m.toObject(), false);
    mark(hoverPoint, true);
}
void Window::savePoints(QString file) {
    if (project.marks.isEmpty()) {
        status->setText("暂无查询记录");
        return;
    }
    if (file.isEmpty())
        file = QFileDialog::getSaveFileName(this, "保存查询", "查询.csv",
                                            "CSV (*.csv);;GeoJSON (WGS84) (*.geojson);;GeoPackage "
                                            "(*.gpkg);;Shapefile (*.shp);;Excel (*.xlsx)");
    if (file.isEmpty())
        return;
    if (QFileInfo::exists(file)) {
        status->setText("请选择新文件，避免覆盖已有数据");
        return;
    }
    auto job = std::make_shared<Job>();
    QJsonArray valid;
    for (auto mark : project.marks) {
        auto m = mark.toObject();
        auto l = project.find(m["layer"].toString());
        if (!l || !m["x"].isDouble() || !m["y"].isDouble()) {
            status->setText("含失效标记，请删除后再导出");
            return;
        }
        valid.append(m);
    }
    auto data = QJsonDocument(valid).toJson();
    auto py = settings.value("python", defaultPython()).toString(),
         script = root() + "/python/export_marks.py";
    console->start(
        "导出查询", job,
        [=]() -> QString {
            QProcess proc;
            proc.start(py, {"-I", "-B", "-X", "utf8", script, file});
            if (!proc.waitForStarted())
                return proc.errorString();
            proc.write(data);
            proc.closeWriteChannel();
            if (!proc.waitForFinished(30000) || proc.exitCode() ||
                proc.exitStatus() != QProcess::NormalExit)
                return "导出失败 " + QString::fromUtf8(proc.readAllStandardError()).right(250);
            return {};
        },
        [this, file, g = epoch](QString err) {
            if (g == epoch)
                status->setText(err.isEmpty() ? file : err);
        });
}
} // namespace minevision
