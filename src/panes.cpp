#include "window.h"
#include <vtkCamera.h>

namespace minevision {
namespace {
struct Caption : QToolButton {
    std::function<void()> maximize;
    void mouseDoubleClickEvent(QMouseEvent *) override { maximize(); }
};
QString label(int i) { return QString(QChar('A' + i)); }
QString groupName(int n) { return n ? label(n - 1) : QString("独立"); }
QTransform affine(Source d) {
    auto a = d->meta["geo"].toArray();
    if (a.size() != 6 || d->crs.isEmpty() || !d->meta.value("affineValid").toBool())
        return QTransform(0, 0, 0, 0, 0, 0);
    return QTransform(a[0].toDouble(), a[3].toDouble(), a[1].toDouble(), a[4].toDouble(),
                      a[2].toDouble(), a[5].toDouble());
}
} // namespace
void Window::initPanes() {
    grid->addWidget(rows, 0, 0);
    auto remember = [this](QSplitter *s, QString name) {
        connect(s, &QSplitter::splitterMoved, this, [this, s, name] {
            auto a = s->sizes();
            if (a.size() == 2 && a[0] > 0 && a[1] > 0) {
                project.workspaceState[name + QString::number(project.layout)] = QJsonArray{a[0], a[1]};
                updateTitle();
            }
        });
    };
    remember(rows, "rows");
    rows->setChildrenCollapsible(false);
    for (auto &r : line) {
        r = new QSplitter;
        rows->addWidget(r);
        r->setChildrenCollapsible(false);
    }
    remember(line[0], "upper");
    remember(line[1], "lower");
    for (int i = 0; i < 4; i++) {
        auto &p = panes[i];
        p.panel = new QWidget;
        line[i / 2]->addWidget(p.panel);
        auto box = new QVBoxLayout(p.panel);
        box->setContentsMargins(1, 1, 1, 1);
        box->setSpacing(0);
        auto bar = new QHBoxLayout;
        bar->setContentsMargins(1, 0, 1, 0);
        bar->setSpacing(1);
        box->addLayout(bar);
        auto name = new Caption;
        p.title = name;
        name->setText(label(i));
        name->setToolTip("激活视口 · 双击最大化或恢复");
        bar->addWidget(name);
        connect(name, &QToolButton::pressed, this, [this, i] { activatePane(i); });
        name->maximize = [this, i] {
            activatePane(i);
            actions["最大化当前视口"]->trigger();
        };
        p.kind = new QComboBox;
        p.kind->addItems({"三维场景", "二维地图", "原始影像", "正射影像", "点云", "三维模型"});
        p.kind->setToolTip("视口类型 · 地图使用正交俯视");
        bar->addWidget(p.kind);
        auto button = [&](QString text, QString tip) {
            auto b = new QToolButton;
            b->setText(text);
            b->setToolTip(tip);
            bar->addWidget(b);
            connect(b, &QToolButton::pressed, this, [this, i] { activatePane(i); });
            return b;
        };
        auto popup = [&](QToolButton *b, std::function<void(QMenu &)> build) {
            auto m = new QMenu(b);
            b->setMenu(m);
            b->setPopupMode(QToolButton::InstantPopup);
            connect(m, &QMenu::aboutToShow, this, [=, this] {
                activatePane(i);
                m->clear();
                build(*m);
            });
        };
        popup(button("图层", "设置当前视口内容"), [this, i](QMenu &m) {
            auto &p = panes[i];
            bool raster = p.kind->currentIndex() == 2 || p.kind->currentIndex() == 3;
            for (auto &l : project.layers) {
                auto d = project.data.value(l.source);
                if (!d || (!d->image.isNull()) != raster)
                    continue;
                auto a = m.addAction(l.name, [this, i, id = l.id, raster] {
                    if (auto ptr = project.find(id)) {
                        auto x = *ptr;
                        if (raster) {
                            panes[i].imageId = id;
                            x.visibility[i] = 1;
                        } else
                            x.visibility[i] = !x.shown(i);
                        if (auto d = project.data.value(x.source); d->state == "待加载")
                            importFile(d->path, d->id);
                        current = id;
                        change(x);
                    }
                });
                a->setCheckable(true);
                a->setChecked(l.shown(i) && (!raster || p.imageId == l.id));
                a->setEnabled(!l.locked);
            }
            m.addSeparator();
            if (layer() && !layer()->locked) {
                for (int k = 0; k < 3; k++)
                    m.addAction(
                        QStringList{"选中图层在全部显示", "仅本窗显示选中图层", "选中图层恢复默认"}[k],
                        [this, i, k] {
                            if (!layer())
                                return;
                            auto l = *layer();
                            l.visibility.fill(k == 2 ? -1 : k == 0);
                            if (k == 1)
                                l.visibility[i] = 1;
                            change(l);
                        });
                auto target = m.addMenu("选中图层显示于");
                for (int j = 0; j < 4; j++)
                    target->addAction(label(j), [this, j] {
                        if (layer()) {
                            auto l = *layer();
                            l.visibility[j] = 1;
                            change(l);
                        }
                    });
            }
            m.addAction("本窗恢复工程显隐", [this, i] {
                for (auto &l : project.layers)
                    if (!l.locked)
                        l.visibility[i] = -1;
                refreshTrees();
                apply();
                updateTitle();
            });
        });
        auto style = p.symbol = button("符号", "当前图层符号系统");
        connect(style, &QToolButton::clicked, this, [this] {
            if (auto a = actions.value("符号系统"))
                a->trigger();
            else
                docks["属性"]->show();
        });
        p.link = button("独立", "相机联动组与接收方式");
        popup(p.link, [this, i](QMenu &m) {
            auto &p = panes[i];
            for (int j = 0; j <= 4; j++) {
                auto a = m.addAction(groupName(j), [this, i, j] {
                    auto &p = panes[i];
                    p.group = j;
                    p.link->setText(groupName(j));
                    updateTitle();
                });
                a->setCheckable(true);
                a->setChecked(p.group == j);
            }
            m.addSeparator();
            for (int j = 1; j <= 5; j++) {
                auto a = m.addAction(
                    QStringList{"完全同步", "中心同步", "方向同步", "比例同步", "地理范围"}[j - 1],
                    [this, i, j] {
                        panes[i].mode = j;
                        updateTitle();
                    });
                a->setCheckable(true);
                a->setChecked(p.mode == j);
            }
        });
        bar->addStretch();
        auto fit = button("适应", "显示全部数据");
        connect(fit, &QToolButton::clicked, this, [this] { actions["适应窗口"]->trigger(); });
        popup(button("⋯", "投影、视角、复制与交换"), [this, i](QMenu &m) {
            m.addAction(actions["最大化当前视口"]);
            m.addAction("适应选中图层", [this] {
                if (image())
                    image()->fit();
                else {
                    view()->fit(current);
                    changedCamera();
                }
            });
            if (image())
                m.addAction(actions["原始像素 1:1"]);
            else if (panes[i].kind->currentIndex() != 1)
                for (auto name :
                     {"前视", "后视", "左视", "右视", "顶视", "等轴测", "正交投影", "透视投影"})
                    m.addAction(actions[name]);
            auto copy = m.addMenu("复制配置到"), swap = m.addMenu("交换位置");
            for (int j = 0; j < 4; j++)
                if (j != i) {
                    copy->addAction(label(j), [this, i, j] {
                        auto &p = panes[i], &q = panes[j];
                        q.imageId = p.imageId;
                        q.group = p.group;
                        q.mode = p.mode;
                        q.link->setText(groupName(q.group));
                        for (auto &l : project.layers)
                            if (!l.locked) {
                                l.style[j] = l.style[i];
                                l.visibility[j] = l.visibility[i];
                            }
                        q.kind->setCurrentIndex(p.kind->currentIndex());
                        activatePane(i);
                        views[j]->restore(views[i]->camera());
                        apply();
                        if (q.r && p.r) {
                            q.r->adaptive = false;
                            q.r->setTransform(p.r->transform());
                            q.r->centerOn(p.r->mapToScene(p.r->viewport()->rect().center()));
                            q.r->changed();
                        }
                        refreshTrees();
                        updateTitle();
                    });
                    swap->addAction(label(j), [this, i, j] {
                        std::iter_swap(std::find(order.begin(), order.end(), i),
                                       std::find(order.begin(), order.end(), j));
                        arrange(project.layout);
                        updateTitle();
                    });
                }
        });
        p.stack = new QStackedWidget;
        p.stack->setMinimumSize(90, 80);
        p.stack->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
        box->addWidget(p.stack, 1);
        p.stack->addWidget(views[i]);
        auto empty = new QLabel("从图层菜单选择影像，或先导入数据");
        empty->setAlignment(Qt::AlignCenter);
        empty->setWordWrap(true);
        p.stack->addWidget(empty);
        connect(p.kind, &QComboBox::currentIndexChanged, this, [this, i, style](int k) {
            activatePane(i);
            style->setVisible(k != 2 && k != 3);
            clearDetail(i);
            apply();
            if (k == 1) {
                views[i]->renderer->GetActiveCamera()->ParallelProjectionOn();
                views[i]->orient(4);
            }
            updateTitle();
        });
    }
    showPanes();
}
void Window::activatePane(int i) {
    if (i == active && !panes[i].title->styleSheet().isEmpty())
        return;
    int old = active;
    active = i;
    for (int j = 0; j < 4; j++) {
        auto &p = panes[j];
        p.title->setStyleSheet(j == i ? "background:#0969da;color:white;font-weight:bold" : "");
        p.panel->setObjectName("pane");
        p.panel->setStyleSheet(j == i ? "#pane{border:1px solid #379bff}" : "");
    }
    if (old != i) {
        refreshTrees();
        inspect();
    }
}
void Window::arrange(int mode) {
    tabs->setCurrentIndex(0);
    project.layout = mode;
    previous = -1;
    showPanes();
}
void Window::showPanes() {
    int mode = project.layout, n = mode == 0 ? 1 : mode == 3 ? 4 : 2;
    if (std::find(order.begin(), order.begin() + n, active) == order.begin() + n)
        active = order[0];
    line[0]->setOrientation(mode == 2 ? Qt::Vertical : Qt::Horizontal);
    for (int k = 0; k < 4; k++) {
        int i = order[k];
        auto &p = panes[i];
        if (line[k / 2]->widget(k % 2) != p.panel)
            line[k / 2]->insertWidget(k % 2, p.panel);
        bool visible = k < n && (previous < 0 || i == active);
        p.panel->setVisible(visible);
        if (!visible)
            clearDetail(i);
    }
    for (auto r : line)
        r->setVisible(!r->widget(0)->isHidden() || !r->widget(1)->isHidden());
    if (previous < 0) {
        auto size = [&](QSplitter *s, QString name) {
            auto a = project.workspaceState.value(name + QString::number(mode)).toArray();
            s->setSizes(
                {std::clamp(a.at(0).toInt(1000), 1, 32000), std::clamp(a.at(1).toInt(1000), 1, 32000)});
        };
        if (mode == 3) {
            size(rows, "rows");
            size(line[1], "lower");
        }
        if (mode)
            size(line[0], "upper");
    }
    activatePane(active);
    apply();
    inspect();
    lodTimer.start(260);
    QTimer::singleShot(40, this, [this] {
        for (auto v : views)
            v->render();
    });
}
void Window::updatePane(int i) {
    auto &p = panes[i];
    int k = p.kind->currentIndex();
    auto v = views[i];
    v->setProperty("map", k == 1);
    bool raster = k == 2 || k == 3;
    p.symbol->setVisible(!raster);
    auto valid = [&](Layer *l) { return l && l->shown(i) && !project.data[l->source]->image.isNull(); };
    auto l = project.find(p.imageId);
    bool waiting = l && l->shown(i) && project.data[l->source]->image.isNull() &&
                   QStringList{"待加载", "读取中"}.contains(project.data[l->source]->state);
    if (waiting)
        l = nullptr;
    else if (!valid(l)) {
        l = nullptr;
        for (auto &x : project.layers)
            if (valid(&x)) {
                l = &x;
                break;
            }
    }
    if (p.r && (!raster || !l || p.r->key != l->id || p.r->src != project.data[l->source])) {
        delete p.r;
        p.r = nullptr;
    }
    if (!raster || !l) {
        p.stack->setCurrentIndex(raster ? 1 : 0);
        return;
    }
    if (!p.r) {
        p.imageId = l->id;
        auto r = p.r = new RasterView(project.data[l->source], l->id);
        attachQuery(r, i);
        p.stack->addWidget(r);
        p.stack->setCurrentWidget(r);
        r->activate = [this, i] { activatePane(i); };
        r->moved = [this, i] {
            if (active == i)
                changedCamera();
        };
        r->report = [this, i](QString s) {
            if (active == i)
                status->setText(s);
        };
        auto a = p.rasterCamera;
        if (a.size() == 3 && a[0].toDouble() > 0 && a[0].toDouble() < 128) {
            r->adaptive = false;
            r->scale(a[0].toDouble(), a[0].toDouble());
            r->centerOn(a[1].toDouble(), a[2].toDouble());
            p.rasterCamera = {};
        } else
            r->fit();
    }
    p.r->item->setOpacity(l->style[i].opacity * .01);
    for (auto t : p.r->visible)
        t->setOpacity(p.r->item->opacity());
}
void Window::checkpoint() {
    QJsonArray a, ids;
    for (auto i : order)
        ids.append(i);
    for (auto &p : panes) {
        if (p.r) {
            auto xy = p.r->mapToScene(p.r->viewport()->rect().center());
            p.rasterCamera = {p.r->transform().m11(), xy.x(), xy.y()};
        }
        a.append(QJsonObject{{"kind", p.kind->currentIndex()},
                             {"group", p.group},
                             {"mode", p.mode},
                             {"image", p.imageId},
                             {"pixel", p.rasterCamera}});
    }
    auto &state = project.workspaceState;
    state["panes"] = a;
    state["order"] = ids;
    state["active"] = active;
    state["sync"] = sync;
}
void Window::restorePanes() {
    auto o = project.workspaceState;
    previous = -1;
    queued = false;
    redraw.clear();
    sync = o["sync"].toBool();
    actions["同步相机"]->setChecked(sync);
    active = qBound(0, o["active"].toInt(), 3);
    QSet<int> used;
    for (int i = 0; i < 4; i++) {
        auto &p = panes[i];
        delete p.r;
        p.r = nullptr;
        int j = o["order"].toArray().at(i).toInt(i);
        order[i] = j;
        if (j >= 0 && j < 4)
            used.insert(j);
        auto v = o["panes"].toArray().at(i).toObject();
        QSignalBlocker b(p.kind);
        p.kind->setCurrentIndex(qBound(0, v["kind"].toInt(), 5));
        p.group = qBound(0, v["group"].toInt(), 4);
        p.mode = qBound(1, v["mode"].toInt(1), 5);
        p.imageId = v["image"].toString();
        p.rasterCamera = v["pixel"].toArray();
        p.link->setText(groupName(p.group));
        if (i < project.cameras.size())
            views[i]->restore(project.cameras[i].toArray(), false);
    }
    if (used.size() != 4)
        order = {0, 1, 2, 3};
}
void Window::changedCamera() {
    if (distributing || tabs->currentIndex() != 0)
        return;
    QScopedValueRollback<bool> guard(distributing, true);
    auto &src = panes[active];
    auto a = view()->camera();
    QPointF center(a[3].toDouble() + project.origin[0], a[4].toDouble() + project.origin[1]);
    double half = a[9].toDouble();
    if (!a[10].toInt())
        half = view()->renderer->GetActiveCamera()->GetDistance() *
               std::tan(qDegreesToRadians(a[11].toDouble() / 2));
    auto crs = project.crs;
    if (crs.isEmpty())
        for (auto d : project.data)
            if (!d->points.empty()) {
                crs = d->crs;
                break;
            }
    if (src.r) {
        auto r = src.r;
        auto t = affine(r->src);
        if (src.kind->currentIndex() == 2 || !t.isInvertible()) {
            status->setText("原始影像或空间参考缺失，未联动");
            return;
        }
        crs = r->src->crs;
        center = t.map(r->mapToScene(r->viewport()->rect().center()));
        half = r->viewport()->height() * .5 * std::hypot(t.m21(), t.m22()) / r->transform().m11();
    }
    ++revision;
    auto camera = view()->renderer->GetActiveCamera();
    auto rot = camera->GetOrientationWXYZ();
    auto theta = qDegreesToRadians(rot[0]) * .5;
    auto clip = camera->GetClippingRange();
    auto state = QJsonObject{{"revision", qint64(revision)},
                             {"source", active},
                             {"utcMs", QDateTime::currentMSecsSinceEpoch()},
                             {"center", QJsonArray{center.x(), center.y()}},
                             {"crs", crs},
                             {"extent", half * 2}};
    if (!src.r) {
        state["camera"] = a;
        state["clip"] = QJsonArray{clip[0], clip[1]};
        state["quaternion"] = QJsonArray{std::cos(theta), rot[1] * std::sin(theta),
                                         rot[2] * std::sin(theta), rot[3] * std::sin(theta)};
    }
    canvas->setProperty("cameraState", state);
    for (int j = 0; j < 4; j++) {
        auto &dst = panes[j];
        auto v = views[j];
        if (j != active && (!src.group || dst.group != src.group))
            continue;
        int mode = dst.mode;
        bool position = mode == 1 || mode == 2 || mode == 5, scale = mode == 1 || mode == 4 || mode == 5;
        if (j != active) {
            if (dst.r) {
                auto r = dst.r;
                auto t = affine(r->src);
                if (mode == 3 || dst.kind->currentIndex() == 2 || !t.isInvertible() ||
                    crs != r->src->crs)
                    continue;
                auto pixel =
                    position ? t.inverted().map(center) : r->mapToScene(r->viewport()->rect().center());
                r->adaptive = false;
                if (scale && half > 0) {
                    double factor = r->viewport()->height() * .5 * std::hypot(t.m21(), t.m22()) / half;
                    if (factor > 0 && std::isfinite(factor))
                        r->setTransform(QTransform::fromScale(factor, factor));
                }
                r->centerOn(pixel);
                r->changed();
            } else {
                if (src.r) {
                    bool match = false;
                    for (auto d : project.data)
                        if (!d->points.empty() && crs == d->crs)
                            match = true;
                    if (!match || mode == 3)
                        continue;
                }
                bool map = dst.kind->currentIndex() == 1;
                auto b = v->camera();
                const bool full = mode == 1 && !map && !src.r && src.kind->currentIndex() != 1;
                if (full) {
                    // Preserve the source basis exactly. SetViewUp would normalize it a second time.
                    auto camera = v->renderer->GetActiveCamera();
                    camera->DeepCopy(view()->renderer->GetActiveCamera());
                    camera->Modified();
                } else {
                    double dist = v->renderer->GetActiveCamera()->GetDistance();
                    bool direction =
                        (mode == 1 || mode == 3) && !map && !src.r && src.kind->currentIndex() != 1;
                    if (scale && b[10].toInt())
                        b[9] = half;
                    else if (scale)
                        dist = half / std::tan(qDegreesToRadians(b[11].toDouble() * .5));
                    auto c =
                        direction ? view()->renderer->GetActiveCamera() : v->renderer->GetActiveCamera();
                    for (int k = 0; k < 3; k++) {
                        double target = b[k + 3].toDouble();
                        if (position)
                            target = k < 2   ? (k ? center.y() : center.x()) - project.origin[k]
                                     : src.r ? target
                                             : a[5].toDouble();
                        b[k + 3] = target;
                        b[k] = target - c->GetDirectionOfProjection()[k] * dist;
                        if (direction)
                            b[k + 6] = a[k + 6];
                    }
                }
                if (!full)
                    v->restore(b, false);
            }
        }
        dst.revision = revision;
        redraw.insert(j);
    }
    lodTimer.start(260);
    if (!dirty)
        updateTitle();
    if (queued)
        return;
    queued = true;
    QTimer::singleShot(0, this, [this] {
        queued = false;
        auto pendingFrames = std::exchange(redraw, {});
        bool rebuild = false;
        for (int i : pendingFrames) {
            auto v = views[i];
            rebuild |= !v->detail.empty();
            clearDetail(i);
        }
        if (rebuild)
            apply();
        else
            for (int i : pendingFrames)
                if (i != active)
                    views[i]->render();
    });
}
} // namespace minevision
