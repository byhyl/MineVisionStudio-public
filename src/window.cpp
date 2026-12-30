#include "window.h"
#include <windows.h>
#include <dwmapi.h>
#include <vtkCamera.h>
namespace minevision {
QIcon icon(QString key) {
    if (key.isEmpty())
        return {};
    QFile f(root() + "/resources/icons/" + key + ".svg");
    if (!f.open(QFile::ReadOnly))
        return {};
    auto b = f.readAll();
    if (qApp->property("light").toBool())
        b.replace("#e6e9ef", "#203142");
    QPixmap p;
    p.loadFromData(b, "SVG");
    return QIcon(p);
}
void Window::theme(bool light) {
    qApp->setProperty("light", light);
    BOOL dark = !light;
    DwmSetWindowAttribute((HWND)winId(), 20, &dark, sizeof(dark));
    auto pal = QApplication::style()->standardPalette();
    if (!light) {
        pal.setColor(QPalette::Window, QColor("#191c22"));
        pal.setColor(QPalette::Base, QColor("#191c22"));
        pal.setColor(QPalette::Button, QColor("#292e38"));
        for (auto role : {QPalette::Text, QPalette::ButtonText, QPalette::WindowText})
            pal.setColor(role, QColor("#e6e9ef"));
    }
    pal.setColor(QPalette::Highlight, QColor("#0969da"));
    pal.setColor(QPalette::HighlightedText, Qt::white);
    qApp->setPalette(pal);
    QString css = R"(
 QWidget{color:@text;selection-background-color:#0969da;selection-color:white}
 QMainWindow,QDialog,QMenuBar,QMenu,QStatusBar,QTabWidget::pane,QScrollArea,QTreeView,QPlainTextEdit,QToolBar{background:@base}
 QMainWindow::separator{background:@edge;width:4px;height:4px}
 QMenuBar::item{padding:5px 10px} QMenu::item{padding:6px 25px}
 QMenuBar::item:selected,QMenu::item:selected,QToolButton:hover,QTreeView::item:hover,QPushButton:hover{background:@hover}
 QToolBar{spacing:9px;padding:1px 10px;border:1px solid @edge}
 QToolBar::separator{background:@edge;width:1px;margin:4px 7px}
 QToolButton{padding:3px 8px;border:1px solid transparent;border-radius:2px}
 QToolButton:checked,QToolButton:pressed,QTreeView::item:selected{background:#0969da;color:white}
 QDockWidget::title,QHeaderView::section,QLabel[section="true"]{background:@bar;padding:5px 10px;border:1px solid @edge;font-weight:600}
 QTreeView,QScrollArea,QPlainTextEdit,QTabWidget::pane{border:1px solid @edge}
 QCheckBox::indicator{width:14px;height:14px;border:1px solid #8691a1} QCheckBox::indicator:checked{background:#0969da;image:url(@check)} QTreeView::item{height:28px;padding-left:3px}
 QTabBar::tab{background:@bar;padding:5px 18px;border-right:1px solid @edge;border-bottom:2px solid transparent}
 QTabBar::tab:selected{background:#1053a2;color:white;border-bottom:2px solid #409eff}
 QLineEdit,QComboBox,QSpinBox,QDoubleSpinBox,QPushButton{background:@bar;border:1px solid @edge;padding:2px 5px;min-height:18px}
 QLineEdit:focus,QComboBox:focus{border-color:#409eff}
 QPlainTextEdit{font-family:'Cascadia Mono','Consolas','Microsoft YaHei UI';padding:6px}
 QWidget:disabled,QMenu::item:disabled{color:#737d8c}
 QStatusBar{border-top:1px solid @edge;min-height:27px}
 QToolTip{background:@bar;color:@text;border:1px solid @edge;padding:4px}
 )";
    css.replace("@check", QDir::cleanPath(root() + "/resources/icons/check.svg"))
        .replace("@text", light ? "#1c2837" : "#e6e9ef")
        .replace("@base", light ? "#f4f6f9" : "#191c22")
        .replace("@bar", light ? "#e4eaf2" : "#292e38")
        .replace("@edge", light ? "#bcc8d4" : "#424955")
        .replace("@hover", light ? "#d6e5f8" : "#343d4b");
    qApp->setStyleSheet(css);
    for (auto a : actions)
        if (a->property("svg").isValid())
            a->setIcon(icon(a->property("svg").toString()));
}
Window::Window(bool test) : testing(test) {
    resize(1500, 880);
    setAcceptDrops(true);
    setDockNestingEnabled(true);
    setWindowIcon(icon("logo"));
    theme(settings.value("light", false).toBool());
    setCorner(Qt::BottomLeftCorner, Qt::BottomDockWidgetArea);
    setCorner(Qt::BottomRightCorner, Qt::BottomDockWidgetArea);
    auto dock = [this](QString name, QWidget *w, Qt::DockWidgetArea area) {
        auto d = new QDockWidget(name, this);
        d->setObjectName(name);
        d->setWidget(w);
        addDockWidget(area, d);
        docks[name] = d;
    };
    auto projectPanel = new QWidget;
    auto layout = new QVBoxLayout(projectPanel);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(1);
    auto search = new QLineEdit;
    search->setPlaceholderText("搜索项目资源");
    search->setClearButtonEnabled(true);
    layout->addWidget(search);
    layout->addWidget(tree);
    connect(search, &QLineEdit::textChanged, this, [this](QString s) {
        filter = s;
        drawCatalog();
    });
    catalog();
    tree->setHeaderHidden(true);
    layers->setHeaderHidden(true);
    layers->setRootIsDecorated(false);
    layers->setColumnCount(2);
    layers->setColumnWidth(0, 38);
    layers->setSelectionMode(QAbstractItemView::ExtendedSelection);
    for (auto t : {static_cast<QTreeWidget *>(tree), layers}) {
        t->setIconSize(QSize(20, 20));
        t->setContextMenuPolicy(Qt::CustomContextMenu);
    }
    dock("项目管理", projectPanel, Qt::LeftDockWidgetArea);
    auto scene = new QWidget;
    auto box = new QVBoxLayout(scene);
    box->setContentsMargins(0, 0, 0, 0);
    box->setSpacing(0);
    auto bar = new QToolBar;
    bar->setIconSize({17, 17});
    box->addWidget(bar);
    box->addWidget(layers);
    dock("场景图层", scene, Qt::LeftDockWidgetArea);
    properties->setWidgetResizable(true);
    dock("属性", properties, Qt::RightDockWidgetArea);
    dock("控制台", console, Qt::BottomDockWidgetArea);
    setCentralWidget(tabs);
    tabs->addTab(canvas, "空间视图");
    tabs->setTabsClosable(true);
    tabs->tabBar()->setTabButton(0, QTabBar::RightSide, nullptr);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setSpacing(3);
    lodTimer.setSingleShot(true);
    connect(&lodTimer, &QTimer::timeout, this, [this] {
        for (int i = 0; i < 4; i++)
            if (views[i]->isVisible())
                refine(i);
    });
    for (int i = 0; i < 4; i++) {
        auto v = views[i] = new View;
        v->overlay = [this, i](QPainter &p) { overlay(i, p); };
        v->locate = [this, i](QPoint pos, bool click, bool multi) {
            if (click)
                pointTimer.stop();
            if (click)
                pointAt(i, pos, true, multi);
            else {
                pointTimer.disconnect(this);
                connect(&pointTimer, &QTimer::timeout, this, [this, i, pos] { pointAt(i, pos, false); });
                if (!pointTimer.isActive())
                    pointTimer.start(25);
            }
        };
        pointTimer.setSingleShot(true);
        v->region = [this, i](QRect r) {
            lodTimer.stop();
            refine(i, r);
        };
        v->legendMoved = [this, i](QString key, QPoint at) {
            if (auto l = project.find(key)) {
                auto &symbol = l->style[i].symbol;
                symbol["legendX"] = at.x();
                symbol["legendY"] = at.y();
                if (!dirty)
                    updateTitle();
            }
        };
        v->activate = [this, i] { activatePane(i); };
        v->changed = [this] { changedCamera(); };
        v->popup = [this](QPoint pos) {
            QMenu m;
            for (auto s : {"聚焦", "适应窗口", "重置相机", "正交投影", "透视投影"})
                m.addAction(actions[s]);
            m.exec(pos);
        };
        v->picked = [this](QString key, qint64 index) {
            select(key);
            if (!layer())
                return;
            auto base = project.data.value(layer()->source);
            if (base->provider == "Fiona") {
                attributes(index);
                status->setText("矢量顶点 " + QString::number(index));
                return;
            }
            auto d =
                layer()->style[active].mode == 7 ? base : view()->detail.value(layer()->source, base);
            if (index < 0 || size_t(index) >= d->points.size())
                return;
            auto &p = d->points[index];
            status->setText(
                QString("原始点 %1    X %2    Y %3    Z %4   %5")
                    .arg(p.index)
                    .arg(p.xyz[0], 0, 'f', 6)
                    .arg(p.xyz[1], 0, 'f', 6)
                    .arg(!base->supports(2) ? QString("未知") : QString::number(p.xyz[2], 'f', 6))
                    .arg(d->unit) +
                (d->supports(3) ? QString("  强度 %1").arg(p.intensity) : QString()) +
                (d->supports(4) ? QString("  分类 %1").arg(p.classification) : QString()));
        };
    }
    initPanes();
    connect(tabs, &QTabWidget::tabCloseRequested, this, [this](int i) {
        if (i > 0)
            delete tabs->widget(i);
    });
    connect(tabs, &QTabWidget::tabBarDoubleClicked, this, [this](int i) {
        if (i >= 0) {
            auto name =
                QInputDialog::getText(this, "标签", "视图名称", QLineEdit::Normal, tabs->tabText(i));
            if (!name.isEmpty())
                tabs->setTabText(i, name);
        }
    });
    connect(tabs, &QTabWidget::currentChanged, this, [this] {
        if (auto r = image())
            select(r->key);
        else if (tabs->currentIndex() == 0) {
            lodTimer.start(260);
            if (layer() && meshes.contains(layer()->source))
                return;
            for (auto &l : project.layers)
                if (l.visible && meshes.contains(l.source)) {
                    select(l.id);
                    break;
                }
        }
    });
    connect(layers, &QTreeWidget::itemClicked, this, [this](auto t, int col) {
        auto id = t->data(0, Qt::UserRole).toString();
        select(id);
        if (col && layer()) {
            auto d = project.data.value(layer()->source);
            if (d && d->state == "待加载")
                importFile(d->path, d->id);
            else
                raster(id);
        }
        if (!col && layer()) {
            auto l = *layer();
            l.visibility[active] = !l.shown(active);
            auto d = project.data.value(l.source);
            if (l.shown(active) && d && d->state == "待加载")
                importFile(d->path, d->id);
            change(l);
        }
    });
    connect(layers, &QTreeWidget::itemDoubleClicked, this,
            [this](auto, int) { actions["符号系统"]->trigger(); });
    connect(tree, &QTreeWidget::itemDoubleClicked, this, [this](auto t, int) {
        auto id = t->data(0, Qt::UserRole).toString();
        if (id.isEmpty())
            return;
        if (auto d = project.data.value(id); d && d->meta["dataset"] == "osgb") {
            browseDataset(d);
            return;
        }
        for (auto &l : project.layers)
            if (l.source == id) {
                select(l.id);
                actions["聚焦"]->trigger();
                return;
            }
        auto d = project.data.value(id);
        if (d && d->state != "就绪")
            importFile(d->path, id);
        else
            addLayer(id);
    });
    connect(layers, &QWidget::customContextMenuRequested, this, [this](QPoint p) {
        auto item = layers->itemAt(p);
        if (!item)
            return;
        select(item->data(0, Qt::UserRole).toString());
        if (!layer())
            return;
        QMenu m;
        m.addAction(actions["聚焦"]);
        if (project.data[layer()->source]->provider == "Fiona")
            m.addAction(actions["属性表"]);
        m.addAction(actions["符号系统"]);
        m.addAction(actions["重命名"]);
        m.addAction("创建共享图层实例", [this] {
            if (layer())
                addLayer(layer()->source);
        });
        m.addAction(layer()->locked ? "解锁" : "锁定", [this] {
            auto l = *layer();
            l.locked = !l.locked;
            change(l);
        });
        for (int step : {-1, 1})
            m.addAction(step < 0 ? "上移" : "下移", [this, step] {
                if (!layer() || layer()->locked)
                    return;
                auto i = layer() - project.layers.data();
                if (i + step >= 0 && i + step < project.layers.size()) {
                    project.layers.move(i, i + step);
                    refreshTrees();
                    updateTitle();
                }
            });
        m.addAction(actions["删除场景对象"]);
        m.exec(layers->viewport()->mapToGlobal(p));
    });
    refresh.setSingleShot(true);
    connect(&refresh, &QTimer::timeout, this, [this] { apply(); });
    menus();
    for (auto s : {"导入数据", "打开项目", "删除场景对象"})
        bar->addAction(actions[s]);
    status->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    statusBar()->addWidget(status, 1);
    statusBar()->addPermanentWidget(stats);
    status->setText("就绪    |    左键旋转   中键平移   滚轮缩放   单击拾取");
    auto perf = new QTimer(this);
    QElapsedTimer elapsed;
    elapsed.start();
    connect(perf, &QTimer::timeout, this, [this, elapsed]() mutable {
        auto ms = std::max<qint64>(elapsed.restart(), 1);
        auto v = view();
        qint64 n = 0;
        for (auto &l : project.layers)
            if (l.shown(active) && v->actors.contains(l.id) && v->actors[l.id]->GetVisibility())
                n += v->detail.value(l.source, project.data[l.source])->points.size();
        auto info = QString("视口 %1   |   %2   |   %3 点   |   %4 MiB   |   FPS  %5   ")
                        .arg(active + 1)
                        .arg(v->tool)
                        .arg(QLocale().toString(n))
                        .arg(memory())
                        .arg(v->frames > 1 ? QString::number(v->frames * 1000. / ms, 'f', 1) : "--");
        if (auto r = image())
            info = QString("L%1  ·  %2%  ·  %3 块  ·  命中 %4/%5  ·  %6 MiB")
                       .arg(r->level)
                       .arg(r->transform().m11() * 100, 0, 'f', 1)
                       .arg(r->visible.size())
                       .arg(r->hits)
                       .arg(r->requests)
                       .arg(memory());
        else if (layer())
            info += " / 源 " + QLocale().toString(project.data[layer()->source]->count);
        info += "   任务 " + QString::number(console->running.size());
        stats->setText(info);
        auto state = canvas->property("cameraState").toJsonObject();
        QString report = info + " 峰值工作集 " + QString::number(memory(true)) + " MiB";
        report += "\n联动版本  ";
        for (int j = 0; j < 4; j++)
            report += QString("%1 %2    ").arg(QChar('A' + j)).arg(panes[j].revision);
        if (!state.empty())
            report += QString("  来源 %1  ·  观察高度范围 %2")
                          .arg(QChar('A' + state["source"].toInt()))
                          .arg(state["extent"].toDouble());
        console->performance->setText(report + "\n当前 OpenGL 实际显存及 GPU 利用率不可用");
        for (auto w : views)
            w->frames = 0;
    });
    perf->start(1000);
    initial = saveState();
    refreshTrees();
    inspect();
    updateTitle(false);
    QTimer::singleShot(0, this, [this] {
        if (testing || !settings.value("restore", true).toBool() ||
            !restoreState(settings.value("state").toByteArray()))
            resetLayout();
        for (auto d : docks)
            if (d->isFloating() && !QGuiApplication::screenAt(d->frameGeometry().center()))
                d->setFloating(false);
        if (!testing && qApp->arguments().size() == 1 && settings.value("sample", true).toBool())
            importFile("sample:mine");
    });
}
Window::~Window() {
    console->stop();
    console->pool.waitForDone();
}
void Window::resetLayout() {
    restoreState(initial);
    for (auto d : docks) {
        d->show();
        d->setFloating(false);
    }
    resizeDocks({docks["项目管理"], docks["属性"]},
                {int(width() * .164), std::max(318, int(width() * .21))}, Qt::Horizontal);
    resizeDocks({docks["控制台"]}, {int(height() * .155)}, Qt::Vertical);
}
void Window::workspace(QString name) {
    project.workspace = name;
    for (auto d : docks)
        d->setVisible(name != "成果展示");
    arrange(name == "多视图分析" ? 3 : 0);
    updateTitle();
}
void Window::updateTitle(bool modified) {
    dirty = modified;
    setWindowTitle("矿境 MineVision Studio   —   " + project.name + (dirty ? " *" : ""));
}
void Window::refreshTrees() {
    drawCatalog();
    layers->clear();
    for (auto &l : project.layers) {
        auto t = new QTreeWidgetItem(layers, {"", l.name + (l.locked ? "  [锁定]" : "")});
        QString users;
        for (int i = 0; i < 4; i++)
            if (l.shown(i))
                users += QChar('A' + i);
        t->setToolTip(1, "显示方案 " + users + " · 工程默认" + (l.visible ? "显示" : "隐藏"));
        t->setIcon(0, icon(l.shown(active) ? "eye" : "hide"));
        t->setIcon(1, icon(project.data[l.source]->image.isNull() ? "cloud" : "image"));
        t->setData(0, Qt::UserRole, l.id);
        if (l.id == current)
            layers->setCurrentItem(t);
    }
}
void Window::select(QString id) {
    current = id;
    for (int i = 0; i < layers->topLevelItemCount(); i++) {
        auto t = layers->topLevelItem(i);
        if (t->data(0, Qt::UserRole) == id && !t->isSelected())
            layers->setCurrentItem(t);
    }
    inspect();
    apply();
}
void Window::change(Layer l) {
    auto old = project.find(l.id);
    if (!old || (old->locked && l.locked))
        return;
    struct Edit : QUndoCommand {
        Window *w;
        Layer before, after;
        Edit(Window *w, Layer a, Layer b) : w(w), before(a), after(b) {}
        void set(Layer l) {
            if (auto ptr = w->project.find(l.id)) {
                // 撤销名称、可见性和锁定时，保留后续在各视口独立编辑的样式。
                ptr->visible = l.visible;
                ptr->visibility = l.visibility;
                ptr->locked = l.locked;
                ptr->name = l.name;
                w->refreshTrees();
                w->apply();
                w->inspect();
                w->updateTitle();
            }
        }
        void redo() override { set(after); }
        void undo() override { set(before); }
    };
    undo.push(new Edit(this, *old, l));
}
void Window::apply() {
    for (int i = 0; i < 4; i++) {
        auto v = views[i];
        updatePane(i);
        v->selected = current;
        v->legend.clear();
        if (panes[i].panel->isHidden() || v->isHidden())
            continue;
        for (auto &l : project.layers) {
            auto d = project.data[l.source];
            auto s = l.style[i];
            auto instance = l;
            int kind = panes[i].kind->currentIndex();
            instance.visible = l.shown(i) && (kind != 4 || (!d->faces.size() && !d->edges.size())) &&
                               (kind != 5 || !d->faces.empty());
            auto g = meshes.value(l.source);
            v->updateLayer(instance, s, d, s.mode == 7 ? g : v->refined.value(l.source, g));
        }
        v->render();
    }
    for (int i = 1; i < tabs->count(); i++)
        if (auto r = dynamic_cast<RasterView *>(tabs->widget(i)))
            if (auto l = project.find(r->key)) {
                for (auto tile : r->visible) {
                    tile->setVisible(l->visible);
                    tile->setOpacity(l->style[0].opacity * .01);
                }
                r->item->setVisible(l->visible);
                r->item->setOpacity(l->style[0].opacity * .01);
            }
}
void Window::raster(QString key) {
    auto l = project.find(key);
    if (!l)
        return;
    auto d = project.data[l->source];
    if (d->meta["dataset"] == "photos") {
        browseDataset(d);
        return;
    }
    if (d->image.isNull()) {
        tabs->setCurrentIndex(0);
        return;
    }
    for (int i = 1; i < tabs->count(); i++)
        if (auto r = dynamic_cast<RasterView *>(tabs->widget(i)); r && r->key == key) {
            tabs->setCurrentIndex(i);
            return;
        }
    auto r = new RasterView(d, key);
    attachQuery(r, 4);
    r->report = [this](QString s) { status->setText(s); };
    tabs->setCurrentIndex(tabs->addTab(r, l->name));
    r->fit();
    apply();
}
void Window::addLayer(QString id) {
    auto d = project.data.value(id);
    if (!d || (!d->points.size() && d->image.isNull()))
        return;
    Layer l;
    l.source = id;
    l.name = d->name;
    for (int i = 0; i < 4; i++) {
        l.style[i].mode = i == 1 || !d->rgb ? 2 : i >= 2 && d->fields ? i + 1 : 0;
        if (!d->supports(l.style[i].mode))
            l.style[i].mode = d->supports(2) ? 2 : 1;
        l.style[i].size = settings.value("size", 2).toInt();
    }
    project.layers << l;
    current = l.id;
    refreshTrees();
    raster(current);
    select(current);
    updateTitle();
}
void Window::removeLayers() {
    for (auto t : layers->selectedItems()) {
        auto id = t->data(0, Qt::UserRole).toString();
        auto l = project.find(id);
        if (!l || l->locked)
            continue;
        for (auto v : views)
            v->remove(id);
        for (int i = tabs->count() - 1; i > 0; i--)
            if (auto r = dynamic_cast<RasterView *>(tabs->widget(i)); r && r->key == id)
                delete r;
        auto source = l->source;
        for (auto j = project.marks.size(); j-- > 0;)
            if (project.marks.at(j).toObject()["layer"] == id)
                project.marks.removeAt(j);
        project.layers.removeIf([id](auto &x) { return x.id == id; });
        if (std::none_of(project.layers.begin(), project.layers.end(),
                         [&](const Layer &x) { return source == x.source; }))
            for (int i = 0; i < 4; i++)
                clearDetail(i, source);
    }
    undo.clear();
    current.clear();
    refreshTrees();
    inspect();
    apply();
    updateTitle();
}
} // namespace minevision
