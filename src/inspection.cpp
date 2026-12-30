#include "window.h"
#include "budget.h"
#include "ramps.h"
namespace minevision {
void Window::inspect() {
    if (auto old = properties->takeWidget())
        old->deleteLater();
    auto panel = new QWidget;
    auto col = new QVBoxLayout(panel);
    col->setContentsMargins(0, 0, 0, 0);
    col->setSpacing(1);
    properties->setWidget(panel);
    if (!layer()) {
        col->addWidget(new QLabel("   选择图层查看属性"));
        col->addStretch();
        return;
    }
    auto l = *layer();
    auto d = project.data[l.source];
    bool cloud = d->image.isNull();
    int i = cloud || tabs->currentIndex() == 0 ? active : 0;
    auto s = l.style[i];
    QString key = current;
    auto section = [&](QString name) {
        auto btn = new QToolButton;
        btn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        btn->setArrowType(Qt::DownArrow);
        btn->setText(name);
        btn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        btn->setStyleSheet("font-weight:600;background:palette(button);text-align:left");
        col->addWidget(btn);
        auto w = new QWidget;
        col->addWidget(w);
        connect(btn, &QToolButton::clicked, w, [w, btn] {
            w->setVisible(!w->isVisible());
            btn->setArrowType(w->isVisible() ? Qt::DownArrow : Qt::RightArrow);
        });
        auto f = new QFormLayout(w);
        f->setVerticalSpacing(7);
        f->setHorizontalSpacing(14);
        f->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        return f;
    };
    auto form = section("基本信息");
    auto info = [&](QString label, QString value) {
        auto t = new QLabel(value.isEmpty() ? "未知" : value);
        t->setTextFormat(Qt::PlainText);
        t->setTextInteractionFlags(Qt::TextSelectableByMouse);
        t->setToolTip(value);
        t->setMinimumWidth(85);
        t->setWordWrap(true);
        t->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        form->addRow(label, t);
    };
    auto name = new QLineEdit(l.name);
    name->setReadOnly(l.locked);
    form->addRow("图层名称", name);
    connect(name, &QLineEdit::editingFinished, this, [this, name, key] {
        if (auto ptr = project.find(key); ptr && !name->text().isEmpty() && ptr->name != name->text()) {
            auto x = *ptr;
            x.name = name->text();
            change(x);
        }
    });
    info("业务 / 载体", d->type + " · " + d->kind);
    info("格式 / 驱动", d->format + " · " + d->provider);
    info("读取状态", d->state);
    auto path = new QLineEdit(d->path);
    path->setReadOnly(true);
    path->setToolTip(d->path);
    form->addRow("数据路径", path);
    if (cloud) {
        info("原始点数", QLocale().toString(d->count));
        auto shown = s.mode == 7 ? d : view()->detail.value(d->id, d);
        info("驻留 / 提交", QString("%1 / %2")
                                .arg(d->points.size() + (shown == d ? 0 : shown->points.size()))
                                .arg(l.shown(i) ? shown->points.size() : 0));
        info("细节", shown == d ? (d->points.size() == d->count ? "全部" : "全局预览")
                                : (shown->meta["exact"].toBool() ? "局部原始点" : "视口抽样"));
        if (!d->indexState.isEmpty())
            info("空间索引",
                 d->indexState + " · " + QLocale().formattedDataSize(d->meta["indexBytes"].toInteger()));
        if (!d->points.empty())
            for (int k = 0; k < (d->supports(2) ? 3 : 2); k++)
                info(QString("范围 (%1)").arg("XYZ"[k]), QString("%1  ~  %2 %3")
                                                             .arg(d->low[k], 0, 'f', 3)
                                                             .arg(d->high[k], 0, 'f', 3)
                                                             .arg(d->unit));
        info("属性字段",
             QString(d->supports(2) ? "XYZ" : "XY · Z 未知") + (d->rgb ? " · RGB" : "") +
                 (d->supports(3) ? " · 强度" : "") + (d->supports(4) ? " · 分类" : "") +
                 (d->scalars.empty() ? QString() : QString(" · 另有 %1 个标量").arg(d->scalars.size())));
    } else {
        info("宽 × 高", QString("%1 × %2").arg(d->meta["width"].toInt()).arg(d->meta["height"].toInt()));
        info("波段", d->meta["bands"].toVariant().toString());
        info("像素类型", d->meta["dtype"].toString());
        info("分辨率", d->meta["res"].toString());
        if (d->provider == "GDAL") {
            info("层级", QString("0 到 %1 · 256 px").arg(d->meta["levels"].toInt()));
            info("NoData", d->meta["nodata"].toVariant().toString());
        }
    }
    info("坐标系", d->crs.isEmpty() ? "未知 · 禁止自动叠加" : d->crs);
    info("源 CRS", d->meta["sourceCRS"].toString(d->meta["originalCRS"].toString(d->crs)));
    info("空间参考状态",
         d->meta["referenceStatus"].toString(d->crs.isEmpty() ? "未知" : "垂直基准待核验"));
    info("源文件大小", d->bytes ? QLocale().formattedDataSize(d->bytes) : "内存示例");
    form = section(cloud ? QString("显示设置    /    视口 %1").arg(i + 1) : "显示设置");
    form->parentWidget()->setEnabled(!l.locked);
    auto edit = [this, i, key](auto change) {
        if (auto l = project.find(key); l && !l->locked) {
            change(l->style[i]);
            if (!refresh.isActive())
                refresh.start(25);
            updateTitle();
        }
    };
    if (cloud) {
        auto mode = new QComboBox;
        int k = 0;
        for (QString label : {"RGB", "统一颜色", "高程", "强度", "分类", "X", "Y"}) {
            if (d->supports(k))
                mode->addItem(label, k);
            ++k;
        }
        for (auto field : d->scalars.keys())
            mode->addItem(field, field);
        mode->setCurrentIndex(
            mode->findData(s.mode == 7 ? QVariant(s.symbol["field"].toString()) : QVariant(s.mode)));
        form->addRow("渲染模式", mode);
        connect(mode, &QComboBox::currentIndexChanged, panel, [mode, edit] {
            edit([&](Style &s) {
                s.mode =
                    mode->currentData().typeId() == QMetaType::QString ? 7 : mode->currentData().toInt();
                s.symbol["field"] = s.mode == 7 ? mode->currentText() : "";
                s.symbol["stretch"] = 0;
            });
        });
        auto size = new QSpinBox;
        size->setRange(1, 24);
        size->setValue(s.size);
        size->setSuffix(" px");
        form->addRow("点大小", size);
        connect(size, &QSpinBox::valueChanged, panel,
                [edit](int v) { edit([=](Style &s) { s.size = v; }); });
        auto palette = symbol::ramp(s);
        QPixmap preview(86, 14);
        QPainter brush(&preview);
        for (int x = 0; x < preview.width(); ++x)
            brush.fillRect(x, 0, 1, 14, palette.sample(x / 85., s.symbol["reverse"].toBool()));
        brush.end();
        auto ramp = new QPushButton(QIcon(preview), palette.name);
        ramp->setIconSize(preview.size());
        ramp->setToolTip("设置标量字段、色带、直方图拉伸和图例");
        form->addRow("符号系统", ramp);
        connect(ramp, &QPushButton::clicked, this, &Window::symbology);
        auto color = new QPushButton(s.color.name());
        form->addRow("统一颜色", color);
        connect(color, &QPushButton::clicked, panel, [edit, color] {
            auto c = QColorDialog::getColor(QColor(color->text()), color);
            if (c.isValid()) {
                color->setText(c.name());
                edit([c](Style &s) { s.color = c; });
            }
        });
    }
    if (!cloud && d->provider == "GDAL") {
        auto gray = new QCheckBox("高程使用灰度");
        gray->setChecked(d->options.value("gray").toBool());
        form->addRow(gray);
        QMap<QString, QDoubleSpinBox *> sliders;
        auto option = [&](QString k, QString label, double lo, double hi, double def) {
            auto spin = new QDoubleSpinBox;
            spin->setRange(lo, hi);
            spin->setSingleStep(.1);
            spin->setValue(d->options.value(k).toDouble(def));
            sliders[k] = spin;
            form->addRow(label, spin);
        };
        option("gamma", "Gamma", .1, 5, 1);
        option("brightness", "亮度", -1, 1, 0);
        option("contrast", "对比度", .1, 5, 1);
        auto btn = new QPushButton("应用到源的所有引用");
        form->addRow(btn);
        connect(btn, &QPushButton::clicked, panel, [=, this] {
            if (project.data.value(d->id) != d || pending.contains(d->id))
                return;
            for (auto k : sliders.keys())
                d->options[k] = sliders[k]->value();
            d->options["gray"] = gray->isChecked();
            importFile(d->path, d->id);
            updateTitle();
        });
    }
    auto alpha = new QSlider(Qt::Horizontal);
    alpha->setRange(0, 100);
    alpha->setValue(s.opacity);
    auto h = new QHBoxLayout;
    auto value = new QLabel(QString::number(s.opacity) + "%");
    h->addWidget(alpha);
    h->addWidget(value);
    form->addRow("不透明度", h);
    connect(alpha, &QSlider::valueChanged, panel, [edit, value](int v) {
        value->setText(QString::number(v) + "%");
        edit([v](Style &s) { s.opacity = v; });
    });
    if (cloud) {
        auto b = new QCheckBox("显示边界包围盒");
        b->setChecked(s.box);
        form->addRow(b);
        connect(b, &QCheckBox::toggled, panel,
                [edit](bool on) { edit([on](Style &s) { s.box = on; }); });
    }
    auto vis = new QCheckBox("当前视口显示图层");
    vis->setChecked(l.shown(i));
    form->addRow(vis);
    connect(vis, &QCheckBox::clicked, panel, [this, key, i](bool on) {
        if (auto p = project.find(key)) {
            if (tabs->currentIndex() == 0)
                p->visibility[i] = on;
            else
                p->visible = on;
            refreshTrees();
            apply();
            updateTitle();
        }
    });
    col->addStretch();
}
void Window::preferences() {
    QDialog dlg(this);
    dlg.setWindowTitle("系统设置");
    dlg.resize(560, 365);
    auto box = new QVBoxLayout(&dlg);
    auto t = new QTabWidget;
    box->addWidget(t);
    auto page = [&](QString name) {
        auto w = new QWidget;
        t->addTab(w, name);
        auto f = new QFormLayout(w);
        f->setVerticalSpacing(14);
        return f;
    };
    auto f = page("常规与显示");
    auto light = new QComboBox;
    light->addItems({"深色", "浅色"});
    light->setCurrentIndex(settings.value("light", false).toBool());
    f->addRow("界面主题", light);
    auto check = [&](QString text, QString key) {
        auto c = new QCheckBox(text);
        c->setChecked(settings.value(key, true).toBool());
        f->addRow(c);
        return c;
    };
    auto sample = check("启动时显示模拟示例数据", "sample"),
         restore = check("启动时恢复布局", "restore");
    auto spin = [&](QString text, QString key, int def, int lo, int hi) {
        auto s = new QSpinBox;
        s->setRange(lo, hi);
        s->setValue(settings.value(key, def).toInt());
        f->addRow(text, s);
        return s;
    };
    auto size = spin("默认点大小 (px)", "size", 2, 1, 24);
    f = page("性能");
    auto preset = new QComboBox;
    preset->addItems({"节能", "均衡", "高性能", "自定义"});
    preset->setCurrentIndex(settings.value("preset", settings.contains("budget") ? 3 : 1).toInt());
    f->addRow("性能模式", preset);
    auto limit = spin("每视口单源点预算", "limit", 1000000, 1000, 5000000);
    auto budget = spin("CPU 数据预算 (MiB)", "budget", DisplayBudget::defaultCpu(), 256, 8192);
    auto gpu = spin("GPU 预估预算 (MiB)", "gpuBudget", 1536, 128, 16384);
    const auto cap = DisplayBudget::gpuCeiling();
    auto hint = new QLabel(
        cap < 0 ? "DXGI 预算不可用，软上限 512 MiB"
                : QString("DXGI 预算的 75% 为 %1 MiB，取较低限额").arg(cap / DisplayBudget::MiB));
    hint->setWordWrap(true);
    f->addRow("GPU 准入上限", hint);
    auto cache = new QLineEdit(settings.value("cache").toString());
    cache->setPlaceholderText("留空使用本机应用缓存目录");
    f->addRow("缓存根目录", cache);
    auto disk = spin("预览磁盘缓存 (MiB)", "previewDisk", 2048, 16, 65536);
    disk->setToolTip("导入时回收已登记且不在当前工程中的旧预览包，保留索引和影像瓦片");
    auto workers = spin("后台并发任务", "workers", 2, 1, 4);
    connect(preset, &QComboBox::activated, &dlg, [=](int index) {
        if (index < 0 || index > 2)
            return;
        QSignalBlocker a(limit), b(budget), c(gpu), e(workers);
        limit->setValue(std::array{300000, 1000000, 3000000}[index]);
        budget->setValue(DisplayBudget::defaultCpu() * std::array{1, 2, 4}[index] / 2);
        gpu->setValue(std::array{512, 1536, 4096}[index]);
        workers->setValue(std::array{1, 2, 4}[index]);
    });
    for (auto box : {limit, budget, gpu, workers})
        connect(box, &QSpinBox::valueChanged, &dlg, [preset] { preset->setCurrentIndex(3); });
    f = page("Python 环境");
    auto py = new QLineEdit(settings.value("python", defaultPython()).toString());
    f->addRow("解释器", py);
    auto browse = new QPushButton("选择 python.exe");
    f->addRow(browse);
    connect(browse, &QPushButton::clicked, &dlg, [&] {
        auto p = QFileDialog::getOpenFileName(&dlg, "解释器", {}, "Python (python.exe)");
        if (!p.isEmpty())
            py->setText(p);
    });
    auto verify = new QPushButton("检测版本");
    f->addRow(verify);
    auto label = new QLabel;
    f->addRow(label);
    connect(verify, &QPushButton::clicked, &dlg, [&] {
        QProcess p;
        p.start(py->text(), {"-I", "--version"});
        if (p.waitForFinished(3000) && !p.exitCode())
            label->setText(p.readAllStandardOutput());
        else
            label->setText("解释器不可用");
    });
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    box->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec()) {
        settings.setValue("light", bool(light->currentIndex()));
        settings.setValue("python", py->text());
        settings.setValue("limit", limit->value());
        settings.setValue("cache", cache->text().trimmed());
        settings.setValue("budget", budget->value());
        settings.setValue("gpuBudget", gpu->value());
        settings.setValue("previewDisk", disk->value());
        settings.setValue("preset", preset->currentIndex());
        settings.setValue("workers", workers->value());
        settings.setValue("sample", sample->isChecked());
        settings.setValue("restore", restore->isChecked());
        settings.setValue("size", size->value());
        console->pool.setMaxThreadCount(workers->value());
        for (int i = 0; i < 4; ++i)
            clearDetail(i);
        apply();
        lodTimer.start(260);
        theme(light->currentIndex());
        refreshTrees();
        inspect();
    }
}
void Window::python() {
    bool ok = false;
    int n = QInputDialog::getInt(this, "Python 接口测试", "样本数量", 1000, 1, 100000, 1, &ok);
    if (!ok)
        return;
    auto path = QFileDialog::getOpenFileName(this, "可选输入文件 · 取消则统计整数序列");
    docks["控制台"]->show();
    console->demo(settings.value("python", defaultPython()).toString(), n, path);
}
} // namespace minevision
