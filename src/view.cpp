#include "view.h"
#include "ramps.h"
#include <vtkDoubleArray.h>
#include <QVTKInteractor.h>
#include <vtkAutoInit.h>
#include <vtkCamera.h>
#include <vtkFloatArray.h>
#include <vtkInteractorStyleTrackballCamera.h>
#include <vtkLookupTable.h>
#include <vtkMatrix4x4.h>
#include <vtkOutlineFilter.h>
#include <vtkPointData.h>
#include <vtkPointPicker.h>
#include <vtkPolyDataMapper.h>
#include <vtkProperty.h>
#include <vtkUnsignedCharArray.h>
#include <vtkUnsignedShortArray.h>
VTK_MODULE_INIT(vtkRenderingOpenGL2)
VTK_MODULE_INIT(vtkInteractionStyle)
VTK_MODULE_INIT(vtkRenderingFreeType)
namespace minevision {
Geometry geometry(Source d, Vec origin) {
    auto poly = Geometry::New();
    vtkNew<vtkPoints> pts;
    vtkNew<vtkCellArray> cells;
    vtkNew<vtkUnsignedCharArray> rgb, cls;
    vtkNew<vtkUnsignedShortArray> intensity;
    vtkNew<vtkDoubleArray> z;
    rgb->SetNumberOfComponents(3);
    rgb->SetName("RGB");
    z->SetName("Z");
    intensity->SetName("I");
    cls->SetName("Class");
    vtkIdType n = d->points.size();
    pts->SetNumberOfPoints(n);
    cells->AllocateExact(n, n);
    for (vtkIdType i = 0; i < n; i++) {
        auto &p = d->points[i];
        pts->SetPoint(i, p.xyz[0] - origin[0], p.xyz[1] - origin[1], p.xyz[2] - origin[2]);
        cells->InsertNextCell(1, &i);
        if (d->rgb)
            rgb->InsertNextTypedTuple(p.rgb);
        z->InsertNextValue(p.xyz[2]);
        if (d->fields) {
            intensity->InsertNextValue(p.intensity);
            cls->InsertNextValue(p.classification);
        }
    }
    poly->SetPoints(pts);
    if (d->faces.isEmpty())
        poly->SetVerts(cells);
    auto topology = [](const QVector<quint32> &ids, int size) {
        auto cells = vtkSmartPointer<vtkCellArray>::New();
        for (int i = 0; i < ids.size(); i += size) {
            cells->InsertNextCell(size);
            for (int j = 0; j < size; j++)
                cells->InsertCellPoint(ids[i + j]);
        }
        return cells;
    };
    if (!d->faces.isEmpty())
        poly->SetPolys(topology(d->faces, 3));
    if (!d->edges.isEmpty())
        poly->SetLines(topology(d->edges, 2));
    auto pd = poly->GetPointData();
    if (d->supports(2))
        pd->AddArray(z);
    if (d->rgb)
        pd->AddArray(rgb);
    if (d->fields) {
        if (d->supports(3))
            pd->AddArray(intensity);
        if (d->supports(4))
            pd->AddArray(cls);
    }
    return poly;
}
struct Overlay : QWidget {
    View *v;
    Overlay(View *p) : QWidget(p), v(p) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        v->draw(p);
        if (v->overlay)
            v->overlay(p);
    }
};
View::View() {
    setRenderWindow(win);
    win->AddRenderer(renderer);
    win->SetMultiSamples(0);
    renderer->SetBackground(.015, .019, .026);
    vtkNew<vtkInteractorStyleTrackballCamera> style;
    interactor()->SetInteractorStyle(style);
    renderer->GetActiveCamera()->ParallelProjectionOn();
    hud = new Overlay(this);
    connect(this, &QOpenGLWidget::frameSwapped, this, [this] {
        frames++;
        if (hud->geometry() != rect())
            hud->setGeometry(rect());
    });
    setMinimumSize(90, 80);
}
void View::render() {
    if (isVisible() && isValid()) {
        win->Render();
        hud->setGeometry(rect());
        hud->update();
    }
}
void View::remove(QString id) {
    if (actors.contains(id)) {
        renderer->RemoveActor(actors.take(id));
        renderer->RemoveActor(boxes.take(id));
    }
}
void View::updateLayer(const Layer &l, const Style &s, Source d, Geometry g) {
    if (!g)
        return;
    auto &a = actors[l.id];
    auto &b = boxes[l.id];
    if (a && vtkPolyDataMapper::SafeDownCast(a->GetMapper())->GetInput() != g.GetPointer()) {
        renderer->RemoveActor(a);
        renderer->RemoveActor(b);
        a = nullptr;
    }
    if (!a) {
        a = vtkSmartPointer<vtkActor>::New();
        vtkNew<vtkPolyDataMapper> map;
        map->SetInputData(g);
        a->SetMapper(map);
        renderer->AddActor(a);
        vtkNew<vtkOutlineFilter> outline;
        outline->SetInputData(g);
        vtkNew<vtkPolyDataMapper> om;
        om->SetInputConnection(outline->GetOutputPort());
        b = vtkSmartPointer<vtkActor>::New();
        b->SetMapper(om);
        b->PickableOff();
        b->GetProperty()->SetColor(.25, .65, 1);
        renderer->AddActor(b);
    }
    unit = d->unit;
    auto map = vtkPolyDataMapper::SafeDownCast(a->GetMapper());
    auto prop = a->GetProperty();
    prop->SetLighting(!d->faces.empty());
    prop->SetLineWidth(2);
    prop->SetPointSize(s.size * devicePixelRatioF());
    prop->SetOpacity(s.opacity * .01);
    prop->SetColor(s.color.redF(), s.color.greenF(), s.color.blueF());
    a->SetVisibility(l.visible);
    b->SetVisibility(l.visible && s.box);
    if (!l.visible)
        return;
    const auto key = s.symbol["field"].toString();
    QByteArray name =
        QStringList{"RGB", "", "Z", "I", "Class", "X", "Y"}.value(s.mode, "custom/" + key).toUtf8();
    auto pd = g->GetPointData();
    auto arr = pd->GetArray(name.constData());
    if (!arr && s.mode >= 5) {
        auto data = refined.value(d->id) == g ? detail.value(d->id, d) : d;
        auto column = data->scalars.value(key);
        auto n = g->GetNumberOfPoints();
        if ((s.mode == 7 && column.size() == n) || (s.mode != 7 && data->points.size() == n)) {
            vtkNew<vtkDoubleArray> scalar;
            scalar->SetName(name.constData());
            scalar->SetNumberOfValues(n);
            for (vtkIdType j = 0; j < n; ++j) {
                double v = s.mode == 7 ? column.at(j) : data->points[j].xyz[s.mode - 5];
                scalar->SetValue(j, std::isfinite(v) ? v : NAN);
            }
            pd->AddArray(scalar);
            arr = scalar;
        }
    }
    map->SetScalarVisibility(arr != nullptr);
    if (arr) {
        map->SetScalarModeToUsePointFieldData();
        map->SelectColorArray(name.constData());
        map->SetInterpolateScalarsBeforeMapping(s.mode >= 2 && s.mode != 4);
        if (!s.mode)
            map->SetColorModeToDirectScalars();
        else {
            vtkNew<vtkLookupTable> lut;
            auto stats = symbol::sample(*d, s);
            if (symbol::axis(s.mode) < 0 && s.mode != 4 && s.symbol["stretch"].toInt() == 0) {
                auto r = arr->GetFiniteRange();
                if (r[0] <= r[1]) {
                    stats.min = r[0];
                    stats.max = r[1];
                }
            }
            symbol::Transfer tf(stats, s);
            int count = tf.classes ? 256 : 1024;
            lut->SetNumberOfTableValues(count);
            double hi = tf.hi > tf.lo ? tf.hi : tf.lo + std::max(1., std::abs(tf.lo) * 1e-12);
            lut->SetRange(tf.lo, hi);
            lut->Build();
            for (int j = 0; j < count; ++j) {
                QColor color =
                    tf.color(tf.classes ? double(j) : std::lerp(tf.lo, tf.hi, double(j) / (count - 1)));
                lut->SetTableValue(j, color.redF(), color.greenF(), color.blueF());
            }
            auto nan = tf.invalid, out = tf.outside, below = tf.method == 4 ? nan : out;
            lut->SetNanColor(nan.redF(), nan.greenF(), nan.blueF(), 1.);
            lut->SetBelowRangeColor(below.redF(), below.greenF(), below.blueF(), 1.);
            lut->SetAboveRangeColor(out.redF(), out.greenF(), out.blueF(), 1.);
            lut->UseBelowRangeColorOn();
            lut->UseAboveRangeColorOn();
            lut->BuildSpecialColors();
            map->SetLookupTable(lut);
            map->SetColorModeToMapScalars();
            map->SetScalarRange(tf.lo, hi);
            if (l.id == selected && s.symbol["legend"].toBool(true)) {
                int digits = std::clamp(s.symbol["digits"].toInt(2), 0, 10);
                legend = symbol::field(s) + "  " + QString::number(tf.lo, 'f', digits) + " – " +
                         QString::number(tf.hi, 'f', digits);
                if (symbol::axis(s.mode) >= 0)
                    legend += " " + d->unit;
                setProperty("legendStyle", s.symbol);
                QVariantList ids;
                if (tf.classes)
                    for (auto v : stats.values)
                        if (ids.isEmpty() || ids.last().toInt() != int(v))
                            ids << int(v);
                setProperty("legendClasses", ids);
            }
        }
    }
}
void View::fit(QString id) {
    if (actors.contains(id))
        renderer->ResetCamera(actors[id]->GetBounds());
    else
        renderer->ResetCamera();
    auto c = renderer->GetActiveCamera();
    if (c->GetParallelProjection() && !actors.empty()) {
        // 按相机平面上的各点投影做保守抽样，避免细长窗口裁掉两侧。
        double half = 0;
        auto mat = c->GetViewTransformMatrix();
        for (auto a : actors) {
            if (!a->GetVisibility() || (!id.isEmpty() && a != actors.value(id)))
                continue;
            auto poly = vtkPolyDataMapper::SafeDownCast(a->GetMapper())->GetInput();
            for (vtkIdType i = 0; i < poly->GetNumberOfPoints();
                 i += std::max<vtkIdType>(1, poly->GetNumberOfPoints() / 30000)) {
                double q[4] = {0, 0, 0, 1};
                poly->GetPoint(i, q);
                mat->MultiplyPoint(q, q);
                half =
                    std::max({half, std::abs(q[1]), std::abs(q[0]) * height() / std::max(width(), 1)});
            }
        }
        if (half > 0)
            c->SetParallelScale(half * 1.07);
    }
    renderer->ResetCameraClippingRange();
    render();
}
void View::orient(int side) {
    static double dir[][3] = {{0, -1, 0}, {0, 1, 0},  {-1, 0, 0},    {1, 0, 0},
                              {0, 0, 1},  {0, 0, -1}, {.34, -1, .78}};
    auto c = renderer->GetActiveCamera();
    c->SetFocalPoint(0, 0, 0);
    c->SetPosition(dir[side]);
    if (side == 4 || side == 5)
        c->SetViewUp(0, 1, 0);
    else
        c->SetViewUp(0, 0, 1);
    c->OrthogonalizeViewUp();
    fit();
}
void View::zoom(double f) {
    renderer->GetActiveCamera()->Zoom(f);
    render();
    if (changed)
        changed();
}
QJsonArray View::camera() {
    auto c = renderer->GetActiveCamera();
    QJsonArray a;
    for (auto v : {c->GetPosition(), c->GetFocalPoint(), c->GetViewUp()})
        for (int i = 0; i < 3; i++)
            a.append(v[i]);
    a.append(c->GetParallelScale());
    a.append(c->GetParallelProjection());
    a.append(c->GetViewAngle());
    return a;
}
void View::restore(QJsonArray a, bool paint) {
    if (a.size() != 12 || a[9].toDouble() <= 0 || a[11].toDouble() <= 0)
        return;
    auto c = renderer->GetActiveCamera();
    c->SetPosition(a[0].toDouble(), a[1].toDouble(), a[2].toDouble());
    c->SetFocalPoint(a[3].toDouble(), a[4].toDouble(), a[5].toDouble());
    c->SetViewUp(a[6].toDouble(), a[7].toDouble(), a[8].toDouble());
    c->SetParallelScale(a[9].toDouble());
    c->SetParallelProjection(a[10].toInt());
    c->SetViewAngle(a[11].toDouble());
    renderer->ResetCameraClippingRange();
    if (paint)
        render();
}
void View::pick(QPoint pos, bool center) {
    vtkNew<vtkPointPicker> p;
    p->SetTolerance(.005);
    auto dpi = devicePixelRatioF();
    if (!p->Pick(pos.x() * dpi, (height() - 1 - pos.y()) * dpi, 0, renderer))
        return;
    for (auto it = actors.begin(); it != actors.end(); ++it)
        if (it.value() == p->GetActor()) {
            if (center) {
                renderer->GetActiveCamera()->SetFocalPoint(p->GetPickPosition());
                renderer->ResetCameraClippingRange();
                render();
            }
            picked(it.key(), p->GetPointId());
            return;
        }
}
void View::mousePressEvent(QMouseEvent *e) {
    activate();
    press = e->pos();
    movingLegend.clear();
    if (e->button() == Qt::LeftButton && !e->modifiers() && !legend.isEmpty() &&
        legendRect.contains(press)) {
        movingLegend = selected;
        legendOffset = press - legendRect.topLeft();
        return;
    }
    if (e->button() == Qt::LeftButton && e->modifiers().testFlag(Qt::ShiftModifier)) {
        if (!band)
            band = new QRubberBand(QRubberBand::Rectangle, this);
        band->setGeometry(QRect(press, QSize()));
        band->show();
        return;
    }
    if (e->button() == Qt::RightButton) {
        popup(e->globalPosition().toPoint());
        return;
    }
    if ((tool == "平移" || property("map").toBool()) && e->button() == Qt::LeftButton) {
        QMouseEvent pan(e->type(), e->position(), e->globalPosition(), Qt::MiddleButton,
                        Qt::MiddleButton, e->modifiers());
        QVTKOpenGLNativeWidget::mousePressEvent(&pan);
    } else
        QVTKOpenGLNativeWidget::mousePressEvent(e);
}
void View::dragLegend(QPoint pos) {
    if (movingLegend != selected || legend.isEmpty())
        return;
    auto style = property("legendStyle").toJsonObject();
    auto at = pos - legendOffset;
    at.setX(std::clamp(at.x(), 0, std::max(0, width() - legendRect.width())));
    at.setY(std::clamp(at.y(), 0, std::max(0, height() - legendRect.height())));
    style["legendX"] = at.x();
    style["legendY"] = at.y();
    setProperty("legendStyle", style);
    if (legendMoved)
        legendMoved(selected, at);
    hud->update();
}
void View::mouseMoveEvent(QMouseEvent *e) {
    if (!movingLegend.isEmpty()) {
        if (e->buttons() & Qt::LeftButton) {
            dragLegend(e->pos());
            return;
        }
        movingLegend.clear();
    }
    if (band && band->isVisible()) {
        band->setGeometry(QRect(press, e->pos()).normalized());
        return;
    }
    QVTKOpenGLNativeWidget::mouseMoveEvent(e);
    if (!e->buttons() && tool == "查询")
        locate(e->pos(), false, false);
    if (e->buttons()) {
        changed();
        hud->update();
    }
}
void View::mouseReleaseEvent(QMouseEvent *e) {
    if (!movingLegend.isEmpty() && e->button() == Qt::LeftButton) {
        dragLegend(e->pos());
        movingLegend.clear();
        return;
    }
    if (band && band->isVisible()) {
        band->hide();
        if (region)
            region(band->geometry().intersected(rect()));
        return;
    }
    if (e->button() == Qt::RightButton)
        return;
    if ((tool == "平移" || property("map").toBool()) && e->button() == Qt::LeftButton) {
        QMouseEvent pan(e->type(), e->position(), e->globalPosition(), Qt::MiddleButton, Qt::NoButton,
                        e->modifiers());
        QVTKOpenGLNativeWidget::mouseReleaseEvent(&pan);
    } else
        QVTKOpenGLNativeWidget::mouseReleaseEvent(e);
    if (tool == "查询" && e->button() == Qt::LeftButton && (press - e->pos()).manhattanLength() < 4) {
        locate(e->pos(), true, e->modifiers().testFlag(Qt::ControlModifier));
        return;
    }
    if ((press - e->pos()).manhattanLength() < 4 && e->button() == Qt::LeftButton && tool == "选择")
        pick(e->pos(), false);
    else
        changed();
    hud->update();
}
void View::mouseDoubleClickEvent(QMouseEvent *e) {
    pick(e->pos(), true);
    changed();
}
void View::wheelEvent(QWheelEvent *e) {
    activate();
    QVTKOpenGLNativeWidget::wheelEvent(e);
    changed();
    hud->update();
}
void View::draw(QPainter &p) {
    p.setRenderHint(QPainter::Antialiasing);
    auto c = renderer->GetActiveCamera();
    auto m = c->GetViewTransformMatrix();
    if (grid) {
        p.setPen(QColor(150, 170, 190, 45));
        for (int i = 0; i < width(); i += 48)
            p.drawLine(i, 0, i, height());
        for (int i = 0; i < height(); i += 48)
            p.drawLine(0, i, width(), i);
    }
    if (axes) {
        QPointF o(50, height() - 49);
        QColor colors[] = {"#ff5545", "#50dd71", "#269aff"};
        for (int i = 0; i < 3; i++) {
            auto end = o + QPointF(m->GetElement(0, i), -m->GetElement(1, i)) * 32;
            p.setPen(QPen(colors[i], 2));
            p.drawLine(o, end);
            p.drawEllipse(end, 2, 2);
            p.setPen(Qt::white);
            p.drawText(end + QPointF(4, -3), QString("XYZ").mid(i, 1));
        }
    }
    if (cube) {
        QPointF v[3];
        for (int i = 0; i < 3; i++)
            v[i] = QPointF(m->GetElement(0, i), -m->GetElement(1, i)) * 19;
        for (int i = 0; i < 3; i++) {
            auto a = v[(i + 1) % 3], b = v[(i + 2) % 3];
            bool front = m->GetElement(2, i) > 0;
            auto o = QPointF(width() - 46, 46) + v[i] * (front ? 1 : -1);
            p.setPen(Qt::white);
            p.setBrush(QColor::fromHsv(218, 32, 155 + i * 40));
            p.drawPolygon(QPolygonF{o - a - b, o + a - b, o + a + b, o - a + b});
            p.setPen(Qt::black);
            if (std::abs(m->GetElement(2, i)) > .32)
                p.drawText(QRectF(o - QPointF(14, 12), QSizeF(28, 24)), Qt::AlignCenter,
                           QString(front ? "右后上" : "左前下").mid(i, 1));
        }
    }
    p.setPen(Qt::white);
    if (c->GetParallelProjection() && !actors.empty() && height() > 0) {
        double step = 2 * c->GetParallelScale() / height(), base = pow(10, floor(log10(96 * step))),
               len = base * (96 * step / base >= 5   ? 5
                             : 96 * step / base >= 2 ? 2
                                                     : 1);
        int x = width() - 24, y = height() - 24, w = int(len / step);
        p.drawLine(x - w, y, x, y);
        for (int k : {x - w, x})
            p.drawLine(k, y - 5, k, y + 5);
        p.drawText(x - 120, y - 28, 130, 24, Qt::AlignRight, QString::number(len) + " " + unit);
    }
    legendRect = {};
    if (!legend.isEmpty() && actors.contains(selected)) {
        auto map = actors[selected]->GetMapper();
        if (map->GetScalarVisibility() && map->GetColorMode() == VTK_COLOR_MODE_MAP_SCALARS) {
            auto lut = map->GetLookupTable();
            auto r = map->GetScalarRange();
            p.save();
            auto style = property("legendStyle").toJsonObject();
            double scale = std::clamp(style["scale"].toDouble(1), .5, 2.);
            auto ids = property("legendClasses").toList();
            bool vertical = style["vertical"].toBool() && ids.isEmpty();
            int length = std::max(135, p.fontMetrics().horizontalAdvance(legend) + 16);
            QSize extent(qCeil(length * scale), qCeil((vertical ? 155 : 48) * scale));
            legendRect = QRect(
                QPoint(
                    std::clamp(style["legendX"].toInt(8), 0, std::max(0, width() - extent.width())),
                    std::clamp(style["legendY"].toInt(8), 0, std::max(0, height() - extent.height()))),
                extent);
            p.translate(legendRect.topLeft());
            p.scale(scale, scale);
            p.fillRect(0, 0, length, vertical ? 155 : 48, QColor(7, 13, 24, 175));
            if (!ids.isEmpty()) {
                int shown = std::min<int>(ids.size(), length / 32);
                for (int i = 0; i < shown; i++) {
                    double col[3];
                    lut->GetColor(ids[i].toInt(), col);
                    p.fillRect(6 + i * 32, 29, 9, 9, QColor::fromRgbF(col[0], col[1], col[2]));
                    p.drawText(17 + i * 32, 39, ids[i].toString());
                }
                if (shown < ids.size())
                    p.drawText(length - 14, 39, "…");
            } else
                for (int i = 0; i < 120; i++) {
                    double col[3];
                    lut->GetColor(r[0] + (r[1] - r[0]) * i / 119, col);
                    p.fillRect(vertical ? QRect(8, 145 - i, 10, 1) : QRect(8 + i, 29, 1, 9),
                               QColor::fromRgbF(col[0], col[1], col[2]));
                }
            p.drawText(8, 18, legend);
            p.restore();
        }
    }
}
} // namespace minevision
