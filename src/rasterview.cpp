#include "view.h"
namespace minevision {
// Clip the overview out below finished tiles so transparent NoData stays transparent.
class OverviewItem final : public QGraphicsPixmapItem {
    RasterView *owner;

  public:
    OverviewItem(RasterView *v, QPixmap pix) : QGraphicsPixmapItem(pix), owner(v) {}
    void paint(QPainter *p, const QStyleOptionGraphicsItem *opt, QWidget *w) override {
        QPainterPath clip;
        clip.addRect(boundingRect());
        for (auto tile : owner->visible)
            clip.addRect(mapRectFromScene(tile->sceneBoundingRect()));
        p->save();
        p->setClipPath(clip, Qt::IntersectClip);
        QGraphicsPixmapItem::paint(p, opt, w);
        p->restore();
    }
};
static QString tileKey(QJsonArray tile) {
    return QString::fromUtf8(QJsonDocument(tile).toJson(QJsonDocument::Compact));
}
RasterView::RasterView(Source d, QString id) : src(d), key(id) {
    setScene(&scene);
    item = new OverviewItem(this, QPixmap::fromImage(src->image));
    scene.addItem(item);
    item->setShapeMode(QGraphicsPixmapItem::BoundingRectShape);
    // Scene coordinates are original pixel coordinates even when only a thumbnail is available.
    int w = d->meta["width"].toInt(), h = d->meta["height"].toInt();
    item->setTransform(
        QTransform::fromScale(double(w) / d->image.width(), double(h) / d->image.height()));
    scene.setSceneRect(0, 0, w, h);
    setDragMode(ScrollHandDrag);
    setTransformationAnchor(AnchorUnderMouse);
    setMouseTracking(true);
    setBackgroundBrush(QColor("#101216"));
    settle.setSingleShot(true);
    hover.setSingleShot(true);
    connect(&settle, &QTimer::timeout, this, [this] { requestTiles(); });
    connect(&hover, &QTimer::timeout, this, [this] {
        wantPixel = true;
        sendNext();
    });
    connect(horizontalScrollBar(), &QScrollBar::valueChanged, this, [this] { changed(); });
    connect(verticalScrollBar(), &QScrollBar::valueChanged, this, [this] { changed(); });
    if (d->meta["provider"] != "GDAL")
        return;
    QFile request(temp.filePath("request"));
    if (!temp.isValid() || !request.open(QFile::WriteOnly))
        return;
    auto options = d->options;
    options["type"] = d->type;
    request.write(QJsonDocument(QJsonObject{{"options", options}, {"meta", d->meta}}).toJson());
    request.close();
    connect(&worker, &QProcess::readyReadStandardOutput, this, [this] { consume(); });
    connect(&worker, &QProcess::started, this, [this] { sendNext(); });
    connect(&worker, &QProcess::finished, this, [this](int code) {
        busy = false;
        if (isVisible() && code && report)
            report("瓦片失败 " + QString::fromUtf8(worker.readAllStandardError()).right(120));
    });
}
RasterView::~RasterView() {
    horizontalScrollBar()->disconnect(this);
    verticalScrollBar()->disconnect(this);
    setScene(nullptr);
    worker.disconnect(this);
    worker.kill();
    worker.waitForFinished(1200);
}
void RasterView::showEvent(QShowEvent *e) {
    QGraphicsView::showEvent(e);
    changed();
}
void RasterView::hideEvent(QHideEvent *e) {
    QGraphicsView::hideEvent(e);
    settle.stop();
    hover.stop();
    generation++;
    todo.clear();
    worker.kill();
    lru.clear();
    qDeleteAll(visible);
    visible.clear();
}
void RasterView::changed() {
    ++generation;
    todo.clear();
    settle.start(120);
}
void RasterView::fit() {
    adaptive = true;
    fitInView(scene.sceneRect(), Qt::KeepAspectRatio);
    changed();
}
void RasterView::oneToOne() {
    adaptive = false;
    resetTransform();
    scale(1 / devicePixelRatioF(), 1 / devicePixelRatioF());
    changed();
}
void RasterView::resizeEvent(QResizeEvent *e) {
    QGraphicsView::resizeEvent(e);
    if (adaptive)
        fit();
    else
        changed();
}
void RasterView::mousePressEvent(QMouseEvent *e) {
    if (activate)
        activate();
    down = e->pos();
    QGraphicsView::mousePressEvent(e);
}
void RasterView::drawForeground(QPainter *p, const QRectF &rect) {
    QGraphicsView::drawForeground(p, rect);
    if (drawMarks) {
        p->save();
        p->resetTransform();
        drawMarks(*p);
        p->restore();
    }
}
void RasterView::mouseReleaseEvent(QMouseEvent *e) {
    QGraphicsView::mouseReleaseEvent(e);
    if (!requestLock || e->button() != Qt::LeftButton || (down - e->pos()).manhattanLength() > 3)
        return;
    auto pos = mapToScene(e->pos());
    if (!scene.sceneRect().contains(pos) || !item->isVisible())
        return;
    auto serial = requestLock(e->modifiers().testFlag(Qt::ControlModifier));
    if (!serial)
        return;
    lockRequest = {{"token", serial},
                   {"multi", e->modifiers().testFlag(Qt::ControlModifier)},
                   {"pixel", QJsonArray{int(pos.x()), int(pos.y())}}};
    sendNext();
}
void RasterView::wheelEvent(QWheelEvent *e) {
    if (activate)
        activate();
    adaptive = false;
    double f = e->angleDelta().y() > 0 ? 1.25 : .8;
    if (transform().m11() * f > .000001 && transform().m11() * f < 128)
        scale(f, f);
    changed();
    if (moved)
        moved();
}
void RasterView::mouseMoveEvent(QMouseEvent *e) {
    QGraphicsView::mouseMoveEvent(e);
    if (e->buttons() && moved)
        moved();
    auto p = mapToScene(e->pos());
    if (!scene.sceneRect().contains(p))
        return;
    pixel = {int(p.x()), int(p.y())};
    if (src->meta["provider"] == "GDAL") {
        if (!hover.isActive())
            hover.start(50);
    } else if (report && src->image.valid(pixel))
        report(QString("像素 (%1, %2) RGB %3")
                   .arg(pixel.x())
                   .arg(pixel.y())
                   .arg(src->image.pixelColor(pixel).name()));
}
void RasterView::requestTiles() {
    if (!isVisible() || src->meta["provider"] != "GDAL")
        return;
    if (worker.state() == QProcess::NotRunning) {
        worker.setWorkingDirectory(temp.path());
        worker.start(src->interpreter, {"-I", "-B", "-X", "utf8", src->adapter + "/tiles.py", src->path,
                                        src->cache, temp.path()});
    }
    double ratio = transform().m11() * devicePixelRatioF();
    level = std::clamp(int(floor(log2(1 / ratio))), 0, qMin(20, src->meta["levels"].toInt()));
    int stride = 1 << level, span = 256 * stride;
    auto bounds = scene.sceneRect().toRect();
    auto rect = mapToScene(viewport()->rect()).boundingRect().toAlignedRect().intersected(bounds);
    if (rect.isEmpty())
        return;
    QSet<QString> keep;
    todo.clear();
    for (int y = rect.top() / span * span; y <= rect.bottom(); y += span)
        for (int x = rect.left() / span * span; x <= rect.right(); x += span) {
            QJsonArray tile{x, y, qMin(span, bounds.width() - x), qMin(span, bounds.height() - y),
                            stride};
            QString k = tileKey(tile);
            keep.insert(k);
            if (!visible.contains(k))
                todo.append(tile);
        }
    for (auto k : visible.keys())
        if (!keep.contains(k))
            delete visible.take(k);
    auto distance = [&](const QJsonArray &t) {
        return (QPoint(t[0].toInt() + span / 2, t[1].toInt() + span / 2) - rect.center())
            .manhattanLength();
    };
    std::sort(todo.begin(), todo.end(), [&](auto a, auto b) { return distance(a) < distance(b); });
    sendNext();
}
static void place(RasterView *view, QJsonArray tile, const QPixmap &pix) {
    auto key = tileKey(tile);
    if (view->visible.contains(key))
        return;
    auto piece = view->scene.addPixmap(pix);
    piece->setShapeMode(QGraphicsPixmapItem::BoundingRectShape);
    piece->setPos(tile[0].toInt(), tile[1].toInt());
    piece->setTransform(QTransform::fromScale(double(tile[2].toInt()) / pix.width(),
                                              double(tile[3].toInt()) / pix.height()));
    piece->setZValue(1);
    piece->setVisible(view->item->isVisible());
    piece->setOpacity(view->item->opacity());
    view->visible.insert(key, piece);
}
void RasterView::sendNext() {
    if (busy || worker.state() != QProcess::Running || !isVisible())
        return;
    QJsonObject req{{"id", generation}};
    if (!lockRequest.empty()) {
        req = std::exchange(lockRequest, {});
        req["id"] = generation;
    } else if (wantPixel) {
        wantPixel = false;
        req["pixel"] = QJsonArray{pixel.x(), pixel.y()};
    } else {
        while (!todo.isEmpty()) {
            auto tile = todo.takeFirst();
            requests++;
            if (auto p = lru.object(tileKey(tile))) {
                place(this, tile, *p);
                hits++;
                continue;
            }
            req["tile"] = tile;
            break;
        }
        if (!req.contains("tile"))
            return;
    }
    busy = true;
    worker.write(QJsonDocument(req).toJson(QJsonDocument::Compact) + "\n");
}
void RasterView::consume() {
    while (worker.canReadLine()) {
        auto o = QJsonDocument::fromJson(worker.readLine()).object();
        busy = false;
        if (o["id"].toInt() == generation || o.contains("token")) {
            if (o.contains("error")) {
                if (report)
                    report(o["error"].toString());
            } else if (o.contains("pixel")) {
                auto a = o["pixel"].toArray();
                if (sample && (o.contains("token") || QPoint(a[0].toInt(), a[1].toInt()) == pixel))
                    sample(o);
                if (!o.contains("token") && report && a[0].toInt() == pixel.x() &&
                    a[1].toInt() == pixel.y()) {
                    auto xy = o["xy"].toArray();
                    report(QString("像素 %1,%2   原值 %3   %4  %5")
                               .arg(pixel.x())
                               .arg(pixel.y())
                               .arg(o["value"].toVariant().toStringList().join(", "))
                               .arg(src->crs)
                               .arg(src->crs.isEmpty() ? ""
                                                       : QString("%1, %2")
                                                             .arg(xy[0].toDouble(), 0, 'f', 3)
                                                             .arg(xy[1].toDouble(), 0, 'f', 3)));
                }
            } else {
                int w = o["cols"].toInt(), h = o["rows"].toInt();
                QFile f(temp.filePath("tile"));
                if (f.open(QFile::ReadOnly) && w > 0 && w <= 256 && h > 0 && h <= 256 &&
                    f.size() == w * h * 4) {
                    auto bytes = f.readAll();
                    auto pix = QPixmap::fromImage(
                        QImage((const uchar *)bytes.constData(), w, h, w * 4, QImage::Format_RGBA8888)
                            .copy());
                    auto tile = o["tile"].toArray();
                    place(this, tile, pix);
                    if (o["hit"].toBool())
                        hits++;
                    lru.insert(tileKey(tile), new QPixmap(pix), qMax(1, w * h / 256));
                }
            }
        }
        sendNext();
    }
}
} // namespace minevision
