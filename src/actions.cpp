#include "window.h"
#include <vtkCamera.h>
#include <vtkVersion.h>
namespace minevision {
void Window::menus() {
    QMenu *m = nullptr;
    auto menu = [&](QString title) {
        m = menuBar()->addMenu(title);
        m->setToolTipsVisible(true);
    };
    auto add = [&](QString text, std::function<void()> fn = {}, QString key = {}, QString svg = {}) {
        auto a = m->addAction(icon(svg), text);
        actions[text] = a;
        if (!svg.isEmpty())
            a->setProperty("svg", svg);
        if (!key.isEmpty())
            a->setShortcut(QKeySequence(key));
        if (fn) {
            connect(a, &QAction::triggered, this, fn);
            a->setToolTip(text + (key.isEmpty() ? QString() : "   " + key));
        } else {
            a->setEnabled(false);
            a->setToolTip("功能已预留，尚未实现");
            a->setStatusTip(a->toolTip());
        }
        return a;
    };
    auto reserved = [&](QString s) {
        for (auto t : s.split(" "))
            add(t);
    };
    menu("文件(&F)");
    add(
        "新建项目",
        [this] {
            auto n = QInputDialog::getText(this, "新建项目", "项目名称");
            if (!n.trimmed().isEmpty() && confirm()) {
                Project p;
                p.name = n;
                reset(p);
                updateTitle();
            }
        },
        "Ctrl+N", "new");
    add("打开项目", [this] { open(); }, "Ctrl+O", "open");
    add("保存项目", [this] { save(); }, "Ctrl+S", "save");
    add("项目另存为", [this] { save(true); }, "Ctrl+Shift+S");
    auto fileMenu = m;
    m = m->addMenu("导入");
    m->setToolTipsVisible(true);
    add("导入数据", [this] { wizard(); }, "Ctrl+I", "import")->setText("智能导入…");
    add("导入文件夹", [this] {
        auto dir = QFileDialog::getExistingDirectory(this, "扫描文件夹 / 数据集根目录");
        if (!dir.isEmpty())
            wizard({dir});
    });
    auto scanOption = [this, m](QString title, QString key, bool fallback) {
        auto item = m->addAction(title);
        item->setCheckable(true);
        item->setChecked(settings.value(key, fallback).toBool());
        connect(item, &QAction::toggled, this, [this, key](bool on) { settings.setValue(key, on); });
    };
    scanOption("递归扫描子目录", "scanRecursive", true);
    scanOption("包含隐藏文件", "scanHidden", false);
    auto imports = m->addMenu("最近导入 · 主文件");
    connect(imports, &QMenu::aboutToShow, this, [this, imports] {
        imports->clear();
        for (auto path : settings.value("recentImports").toStringList())
            imports->addAction(path, [this, path] { wizard({path}); });
        if (imports->isEmpty())
            imports->addAction("暂无记录")->setEnabled(false);
    });
    for (QString group : {"无人机影像", "激光点云", "栅格数据", "DOM", "DEM", "DSM", "矢量数据",
                          "三维模型", "相机参数", "GNSS", "IMU", "POS", "控制点", "AI 数据"}) {
        auto a = add("导入" + group, [this, group] { wizard({}, {}, group); });
        if (group == "相机参数") {
            a->setEnabled(false);
            a->setToolTip("暂未提供相机格式适配器");
        }
    }
    m = fileMenu;
    add("模拟示例数据", [this] { importFile("sample:mine"); });
    add("导出数据", {}, {}, "export");
    auto history = m->addMenu("最近打开");
    connect(history, &QMenu::aboutToShow, this, [this, history] { recent(history); });
    add("关闭项目", [this] {
        if (confirm())
            reset({});
    });
    add("退出", [this] { close(); }, "Alt+F4");
    menu("编辑(&E)");
    auto u = add(
             "撤销", [this] { undo.undo(); }, "Ctrl+Z", "undo"),
         r = add("重做", [this] { undo.redo(); }, "Ctrl+Y", "redo");
    u->setEnabled(false);
    r->setEnabled(false);
    connect(&undo, &QUndoStack::canUndoChanged, u, &QAction::setEnabled);
    connect(&undo, &QUndoStack::canRedoChanged, r, &QAction::setEnabled);
    add(
        "重命名",
        [this] {
            if (!layer() || layer()->locked)
                return;
            auto l = *layer();
            auto s = QInputDialog::getText(this, "重命名", "名称", QLineEdit::Normal, l.name);
            if (!s.isEmpty()) {
                l.name = s;
                change(l);
            }
        },
        "F2");
    add(
        "删除场景对象",
        [this] {
            if (querying)
                removeMark();
            else
                removeLayers();
        },
        "Delete", "delete");
    add("全选", [this] { layers->selectAll(); }, "Ctrl+A");
    add("取消选择", [this] {
        layers->clearSelection();
        select({});
    });
    menu("视图(&V)");
    for (auto d : docks)
        m->addAction(d->toggleViewAction());
    for (int i : {0, 1, 2, 3, 4}) {
        auto a = add(console->tabText(i), [this, i] {
            docks["控制台"]->show();
            console->setCurrentIndex(i);
        });
        if (i == 3) {
            a->setEnabled(false);
            a->setToolTip("功能已预留，尚未实现");
        }
    }
    m->addSeparator();
    int index = 0;
    for (QString name : {"单视图", "左右双视图", "上下双视图", "四视图"}) {
        int i = index++;
        add(
            name,
            [this, i] {
                previous = -1;
                arrange(i);
                updateTitle();
            },
            {}, QStringList{"one", "two", "vertical", "four"}[i]);
    }
    add(
        "最大化当前视口",
        [this] {
            if (tabs->currentIndex() > 0) {
                bool show = !docks["属性"]->isVisible();
                for (auto d : docks)
                    d->setVisible(show);
                return;
            }
            previous = previous < 0 ? project.layout : -1;
            showPanes();
        },
        {}, "max");
    add("同步相机", [this] {
        sync = !sync;
        for (auto &p : panes) {
            p.group = sync ? 1 : 0;
            p.link->setText(sync ? "A" : "独立");
        }
        if (sync)
            changedCamera();
    })->setCheckable(true);
    auto parent = m;
    m = m->addMenu("标准视角");
    index = 0;
    for (QString name : {"前视", "后视", "左视", "右视", "顶视", "底视", "等轴测"}) {
        int i = index++;
        add(name, [this, i] {
            if (!view()->detail.empty()) {
                clearDetail(active);
                apply();
            }
            view()->orient(i);
            changedCamera();
        });
    }
    m = parent;
    for (QString s : {"正交投影", "透视投影"})
        add(s, [this, s] {
            view()->renderer->GetActiveCamera()->SetParallelProjection(s == "正交投影");
            if (!view()->detail.empty()) {
                clearDetail(active);
                apply();
            }
            view()->fit();
            changedCamera();
        });
    for (QString s : {"坐标轴", "方向立方体", "背景网格"}) {
        auto a = add(s, [this, s] {
            for (auto v : views) {
                bool &b = s == "坐标轴" ? v->axes : s == "方向立方体" ? v->cube : v->grid;
                b = !b;
                v->render();
            }
        });
        a->setCheckable(true);
        a->setChecked(s != "背景网格");
    }
    add("全屏", [this] { isFullScreen() ? showMaximized() : showFullScreen(); }, "F11");
    add("保存布局", [this] {
        settings.setValue("state", saveState());
        console->log("已保存布局");
    });
    add("恢复默认布局", [this] {
        settings.remove("state");
        resetLayout();
        order = {0, 1, 2, 3};
        arrange(0);
    });
    auto ws = m->addMenu("工作空间");
    for (QString s : {"数据浏览", "多视图分析", "成果展示", "影像分析", "三维重建", "多源融合",
                      "AI实验室", "工程测量"})
        ws->addAction(s, [this, s] { workspace(s); });
    m = m->addMenu("导航");
    auto tools = new QActionGroup(this);
    for (QString s : {"选择", "平移", "旋转"}) {
        auto a = add(
            s,
            [this, s] {
                queryMode(false);
                for (auto v : views)
                    v->tool = s;
            },
            s == "选择" ? "Esc" : "",
            s == "平移"   ? "pan"
            : s == "选择" ? "select"
                          : "rotate");
        a->setCheckable(true);
        tools->addAction(a);
        a->setChecked(s == "选择");
    }
    for (QString s : {"放大", "缩小"})
        add(
            s,
            [this, s] {
                double f = s == "放大" ? 1.2 : 1 / 1.2;
                if (auto r = image()) {
                    r->adaptive = false;
                    r->scale(f, f);
                    r->changed();
                } else
                    view()->zoom(f);
            },
            {}, s == "放大" ? "plus" : "minus");
    add(
        "适应窗口",
        [this] {
            if (image())
                image()->fit();
            else {
                if (!view()->detail.empty()) {
                    clearDetail(active);
                    apply();
                }
                view()->fit();
                changedCamera();
            }
        },
        {}, "fit");
    add(
        "聚焦",
        [this] {
            if (layer())
                raster(current);
            if (image())
                image()->fit();
            else {
                if (!view()->detail.empty()) {
                    clearDetail(active);
                    apply();
                }
                view()->fit(current);
                changedCamera();
            }
        },
        "F");
    add(
        "重置相机",
        [this] {
            if (!view()->detail.empty()) {
                clearDetail(active);
                apply();
            }
            view()->orient();
            changedCamera();
        },
        "R");
    menu("点云(&P)");
    add("点云信息", [this] {
        docks["属性"]->show();
        inspect();
    });
    reserved("点云滤波 降采样 法向量估计 曲率计算 点云配准");
    add("点云裁剪", {}, {}, "crop");
    add("属性表", [this] { attributes(); });
    add("符号系统", [this] { symbology(); });
    menu("影像(&I)");
    add("原始像素 1:1", [this] {
        if (auto r = image()) {
            r->adaptive = false;
            r->oneToOne();
        } else
            status->setText("请先打开影像标签");
    });
    reserved("波段管理 影像增强 裁剪 重投影 特征提取 同名点匹配");
    menu("三维重建(&R)");
    reserved("相机参数管理 特征提取 SfM重建 MVS重建 AI三维重建 稠密点云生成 表面重建 纹理映射");
    menu("多源融合(&M)");
    reserved("空间配准 影像点云投影 点云赋色 几何引导重建 多模态特征融合");
    menu("AI 分析(&A)");
    reserved("模型管理 数据集管理 语义分割 实例分割 目标检测 深度估计 特征空间可视化 模型推理");
    menu("工程测量(&S)");
    add("坐标查询", [this] { queryMode(true); }, "Q");
    add("跨视口指针", [this] {
        linkedPointer = !linkedPointer;
        redrawMarks();
    })->setCheckable(true);
    actions["跨视口指针"]->setChecked(true);
    add("吸附半径",
        [this] { snapRadius = QInputDialog::getInt(this, "拾取", "半径（像素）", snapRadius, 1, 40); });
    add(
        "复制查询",
        [this] {
            if (!project.marks.empty())
                QApplication::clipboard()->setText(project.marks.last().toObject()["text"].toString());
        },
        "Ctrl+C")
        ->setEnabled(false);
    add("删除末个标记", [this] { removeMark(); });
    add("导出查询", [this] { savePoints(); });
    add("距离测量", {}, {}, "measure");
    reserved("面积测量 断面分析 坡度分析 台阶边坡提取 工程参数计算 土石方量计算");
    menu("实验室(&L)");
    reserved("新建实验 实验管理 算法对比 消融实验 精度评价 统计分析 科研绘图 导出实验报告");
    menu("工具(&T)");
    add("坐标系统管理", [this] { spatialReference(); });
    add("Python 环境设置", [this] { preferences(); });
    add("源数据统计（Python）", [this] {
        QJsonArray resources;
        for (auto d : project.data)
            if (d->state == "就绪" && (d->provider == "laspy" || d->provider == "GDAL"))
                resources.append(QJsonObject{{"id", d->id},
                                             {"path", d->path},
                                             {"type", d->type},
                                             {"crs", d->crs},
                                             {"provider", d->provider},
                                             {"options", d->options}});
        if (resources.empty()) {
            status->setText("请先载入 LAS、LAZ 或地理栅格");
            return;
        }
        docks["控制台"]->show();
        console->demo(settings.value("python", defaultPython()).toString(), 1000, {},
                      {{"resources", resources}, {"projectId", project.id}, {"targetCRS", project.crs}});
    });
    add("计算相对高程（Python）", [this] { relativeHeight(); });
    add("Python 接口测试", [this] { python(); });
    reserved("插件管理 计算设备管理");
    add("系统设置", [this] { preferences(); }, {}, "settings");
    menu("帮助(&H)");
    add("格式能力矩阵", [this] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(root() + "/docs/v0.2/07_多源数据格式支持矩阵.md"));
    });
    add("软件使用说明", [this] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(root() + "/docs/v0.2/17_软件使用手册.md"));
    });
    add("快捷键", [this] {
        QStringList list;
        for (auto a : actions)
            if (!a->shortcut().isEmpty())
                list << a->text() + "    " + a->shortcut().toString();
        QMessageBox::information(this, "快捷键", list.join("\n"));
    });
    add("环境诊断", [this] {
        QMessageBox::information(this, "环境诊断",
                                 QString("Qt %1   VTK %2\nOpenGL %3.%4\n%5")
                                     .arg(qVersion(), VTK_VERSION)
                                     .arg(view()->format().majorVersion())
                                     .arg(view()->format().minorVersion())
                                     .arg(root()));
    });
    add("关于矿境 MineVision Studio", [this] {
        QMessageBox::about(this, "矿境 MineVision Studio",
                           "矿山三维智能感知与分析平台\nV2.0.0   ·   Qt 6 / VTK");
    });
    auto bar = addToolBar("快捷工具");
    bar->setObjectName("main");
    bar->setMovable(false);
    bar->setIconSize({24, 24});
    for (QString s :
         {"打开项目", "保存项目", "|",      "撤销",       "重做",       "|",        "选择",
          "平移",     "旋转",     "放大",   "缩小",       "适应窗口",   "点云裁剪", "|",
          "坐标查询", "*",        "单视图", "左右双视图", "上下双视图", "四视图",   "最大化当前视口"}) {
        if (s == "|")
            bar->addSeparator();
        else if (s == "*") {
            auto w = new QWidget;
            w->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
            bar->addWidget(w);
        } else
            bar->addAction(actions[s]);
    }
}
} // namespace minevision
