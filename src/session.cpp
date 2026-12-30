#include "window.h"
#include "budget.h"
#include "cache.h"
namespace minevision {
void Window::importFile(QString path, QString existing, QString folder, QString type,
                        QJsonObject options) {
    const bool restoring = !existing.isEmpty();
    auto record = project.data.value(existing);
    if (restoring && !record)
        return;
    if (!record) {
        for (auto d : project.data)
            if (d->path.compare(path, Qt::CaseInsensitive) == 0 &&
                d->options.value("subLayer").toString() == options.value("subLayer").toString()) {
                console->log("重复引用，已跳过 " + path, "数据", "WARNING");
                return;
            }
        record = std::make_shared<Data>();
        record->path = path;
        record->name = QFileInfo(path).completeBaseName();
        record->type = type.isEmpty() ? infer(path) : type;
        record->parent = project.folder(folder) ? folder : project.target(record->type);
        record->options = options;
        record->order = project.data.size();
        project.data.insert(record->id, record);
    }
    if (pending.contains(record->id) || indexing.contains(record->id)) {
        status->setText("请先取消或等待当前任务");
        return;
    }
    if (!restoring && path != "sample:mine")
        updateTitle();
    auto key = record->id;
    record->state = "读取中";
    record->error.clear();
    if (!restoring) {
        for (auto f = project.folder(record->parent); f; f = project.folder(f->parent))
            f->expanded = true;
    }
    drawCatalog();
    auto job = std::make_shared<Job>();
    job->limit = settings.value("limit", 1000000).toInt();
    job->python = settings.value("python", defaultPython()).toString();
    job->root = root();
    job->options = record->options;
    job->options["type"] = record->type;
    job->options["targetCRS"] = project.crs;
    job->limit = std::clamp(job->limit, 1000, 15000000);
    job->cache = settings.value("cache").toString();
    if (QStringList{"las", "laz"}.contains(QFileInfo(path).suffix().toLower()))
        job->limit = std::min(300000, job->limit);
    DisplayBudget room(*this);
    room.reserveDetail(*this);
    const int workers = std::clamp(console->pool.maxThreadCount(), 1, 4);
    const qint64 capacity =
        std::min({room.cpu / DisplayBudget::pointCpu, room.freeRam / DisplayBudget::pointCpu,
                  room.gpu / (4 * DisplayBudget::pointGpu)}) /
        workers;
    if (capacity < 1000) {
        record->state = "预算不足";
        drawCatalog();
        console->log("已达到数据预算，请关闭项目或提高预算", "性能", "WARNING");
        return;
    }
    job->limit = int(std::min<qint64>(job->limit, capacity));
    if (!existing.isEmpty() && !project.data.contains(existing))
        return;
    pending[key] = job;
    const auto cacheRevision = ++PreviewStore::revision;
    QSet<QString> inUse;
    for (const auto &entry : std::as_const(project.data))
        inUse.insert(QFileInfo(entry->path).absoluteFilePath().toCaseFolded());
    const auto diskLimit =
        DisplayBudget::MiB * std::clamp(settings.value("previewDisk", 2048).toInt(), 16, 65536);
    auto eviction = std::make_shared<PreviewStore::Result>();
    auto result = std::make_shared<Source>();
    int generation = epoch;
    bool restore = !existing.isEmpty();
    if (restore)
        remaining++;
    auto last = [this, restore] {
        if (restore && !--remaining) {
            lodTimer.start(260);
            apply();
            for (int i = 0; i < 4; i++)
                if (i < project.cameras.size())
                    views[i]->restore(views[i]->camera());
            refreshTrees();
            inspect();
        }
    };
    console->start(
        path == "sample:mine" ? "生成模拟示例数据" : QFileInfo(path).fileName(), job,
        [=] {
            *result = load(path, job);
            const auto &resource = **result;
            auto ext = QFileInfo(path).suffix().toLower();
            if (!job->cancel && !resource.cache.isEmpty() && job->options.value("cache").toBool(true) &&
                job->options.value("dataset").toString().isEmpty() && ext != "obj" && ext != "vrt") {
                *eviction = PreviewStore(job->cache)
                                .update(diskLimit, inUse, resource.cache, path,
                                        !resource.meta.value("cacheHit").toBool(true), cacheRevision);
            }
            return QString();
        },
        [=, this](QString err) {
            if (generation != epoch)
                return;
            pending.remove(key);
            if (eviction->removed > 0 || eviction->bytes > diskLimit)
                console->log(QString("预览缓存回收 %1，保留 %2。活动资源及未验证文件不清理。")
                                 .arg(QLocale().formattedDataSize(eviction->removed),
                                      QLocale().formattedDataSize(eviction->bytes)),
                             "缓存");
            if (project.data.value(key) != record) {
                last();
                return;
            }
            if (!err.isEmpty()) {
                record->state = job->cancel ? "已取消" : QFileInfo::exists(path) ? "失败" : "缺失";
                record->error = err;
                drawCatalog();
                status->setText("读取失败或已取消，详见输出日志");
                last();
                return;
            }
            auto d = *result;
            DisplayBudget remainingBudget(*this);
            remainingBudget.reserveDetail(*this);
            int copies = 0;
            for (const auto &l : std::as_const(project.layers))
                copies += l.source == key;
            if (DisplayBudget::bytes(*d) > remainingBudget.cpu ||
                DisplayBudget::video(*d, 4 * std::max(1, copies)) > remainingBudget.gpu) {
                record->state = "预算不足";
                drawCatalog();
                console->log("预估内存或显存超过预算，已跳过 " + record->name, "性能", "WARNING");
                last();
                return;
            }
            d->id = key;
            d->parent = record->parent;
            d->type = record->type;
            d->options = record->options;
            d->survey = record->survey;
            d->created = record->created;
            d->order = record->order;
            if (path != "sample:mine")
                d->name = record->name;
            d->format = QFileInfo(path).suffix().toUpper();
            d->modified = QFileInfo(path).lastModified().toUTC().toString(Qt::ISODateWithMs);
            d->kind = d->meta["kind"].toString(d->image.isNull() ? "点云" : "影像");
            d->provider = d->meta["provider"].toString(path == "sample:mine" ? "模拟" : "Qt");
            if (!d->meta.contains("originalCRS"))
                d->meta["originalCRS"] = d->crs;
            if (d->meta.contains("operation"))
                console->log(d->meta["sourceCRS"].toString() + " → " + d->crs +
                                 " · 已动态转换，保留源 Z，垂直基准未统一",
                             "空间参考", "WARNING");
            bool reopen = tabs->currentIndex() > 0 && image() && image()->src->id == key;
            auto tabKey = reopen ? image()->key : QString();
            if (project.autoCrs && project.crs.isEmpty() && d->meta["reliableHorizontal"].toBool() &&
                path != "sample:mine") {
                project.crs = d->crs;
                console->log("工程采用首个已识别水平参考 " + d->crs, "空间参考");
            }
            if (!d->points.empty()) {
                if (!restore && path != "sample:mine" && project.file.isEmpty() &&
                    project.name == "台阶矿坑 · 模拟示例" &&
                    std::any_of(project.data.cbegin(), project.data.cend(),
                                [](auto x) { return x->path == "sample:mine"; })) {
                    for (auto sample : project.data.values())
                        if (sample->path == "sample:mine")
                            eraseResource(sample->id);
                    project.located = false;
                    current.clear();
                }
                if (!project.crs.isEmpty() && d->crs != project.crs && path != "sample:mine") {
                    if (project.autoCrs && job->options["targetCRS"].toString().isEmpty() &&
                        !d->crs.isEmpty()) {
                        importFile(path, key);
                        last();
                        return;
                    }
                    record->state = "坐标冲突";
                    record->error = "项目与资源 CRS 不一致，请核实后在资源上指定";
                    drawCatalog();
                    last();
                    return;
                }
                for (auto other : project.data)
                    if (other->id != key && !other->points.empty() &&
                        (other->crs != d->crs || d->crs.isEmpty())) {
                        record->state = "坐标冲突";
                        drawCatalog();
                        console->log("坐标系不同或未知，未叠加。请新建空项目导入。", "坐标", "WARNING");
                        status->setText("坐标系不兼容，请新建项目");
                        last();
                        return;
                    }
                if (!project.located) {
                    project.origin = d->center();
                    project.located = true;
                }
                meshes[d->id] = minevision::geometry(d, project.origin);
                console->log(QString("%1   %2 / %3 点   预览 CPU 记录 %4 MiB")
                                 .arg(d->name)
                                 .arg(d->points.size())
                                 .arg(d->count)
                                 .arg(d->points.size() * sizeof(Point) / 1048576),
                             "点云");
            }
            for (int i = 0; i < 4; i++)
                clearDetail(i, key);
            if (restore) {
                for (auto &l : project.layers)
                    if (l.source == key)
                        for (auto v : views)
                            v->remove(l.id);
                for (int i = tabs->count() - 1; i > 0; i--)
                    if (auto r = dynamic_cast<RasterView *>(tabs->widget(i)); r && r->src->id == key)
                        delete r;
                if (d->points.empty())
                    meshes.remove(key);
            }
            project.data[d->id] = d;
            if (reopen)
                raster(tabKey);
            else if (restore && layer() && layer()->source == key && !d->image.isNull())
                raster(current);
            if (d->meta["provider"] == "laspy" && d->count > qint64(d->points.size()) &&
                d->options.value("cache").toBool(true))
                buildIndex(d);
            if (restore &&
                std::none_of(project.layers.begin(), project.layers.end(),
                             [key](const auto &l) { return l.source == key; }) &&
                record->state == "读取中" && record->meta.isEmpty())
                addLayer(key);
            if (!restore) {
                bool starter = project.layers.empty() && path == "sample:mine" && !dirty;
                addLayer(d->id);
                if (!d->points.empty() && meshes.size() == 1) {
                    for (int i = 0; i < 4; ++i) {
                        views[i]->orient(panes[i].kind->currentIndex() == 1 ? 4 : 6);
                    }
                    if (starter) {
                        project.name = "台阶矿坑 · 模拟示例";
                        refreshTrees();
                        updateTitle(false);
                    } else if (path != "sample:mine" && project.name == "台阶矿坑 · 模拟示例") {
                        project.name = "未命名项目";
                        refreshTrees();
                        updateTitle();
                    }
                }
            } else {
                for (auto &l : project.layers)
                    if (l.source == existing) {
                        for (auto &s : l.style)
                            if (s.mode == 7 ? !d->scalars.contains(s.symbol["field"].toString())
                                            : !d->supports(s.mode)) {
                                if (s.mode == 7)
                                    console->log("字段未恢复，请重新计算 " +
                                                     s.symbol["field"].toString(),
                                                 "符号", "WARNING");
                                s.mode = d->supports(2) ? 2 : 1;
                            }
                        if (current.isEmpty())
                            current = l.id;
                    }
            }
            last();
        });
}
bool Window::confirm() {
    if (!dirty)
        return true;
    auto ans = QMessageBox::question(this, "未保存修改", "保存当前项目的修改？",
                                     QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    return ans == QMessageBox::Discard || (ans == QMessageBox::Save && save());
}
void remember(QSettings &s, QString path) {
    auto list = s.value("recent").toStringList();
    list.removeAll(path);
    list.prepend(path);
    s.setValue("recent", list.mid(0, 10));
}
bool Window::save(bool copy) {
    if (remaining) {
        console->log("等待工程恢复完成后再保存", "工程", "WARNING");
        return false;
    }
    QString path = project.file;
    if (path.isEmpty() || copy) {
        path = QFileDialog::getSaveFileName(this, "保存工程", project.name + ".mvsproj",
                                            "MineVision (*.mvsproj)");
        if (path.isEmpty())
            return false;
        if (!path.endsWith(".mvsproj", Qt::CaseInsensitive))
            path += ".mvsproj";
    }
    checkpoint();
    project.cameras = {};
    for (auto v : views)
        project.cameras.append(v->camera());
    if (!project.save(path)) {
        QMessageBox::warning(this, "保存失败", path);
        return false;
    }
    project.file = path;
    remember(settings, path);
    updateTitle(false);
    console->log("已保存 " + path, "工程");
    return true;
}
void Window::reset(Project p) {
    ++PreviewStore::revision;
    ++epoch;
    queryMode(false);
    for (int i = console->count() - 1; i >= 0; --i)
        if (console->widget(i)->property("attributeLayer").isValid())
            delete console->widget(i);
    pending.clear();
    indexing.clear();
    lodTimer.stop();
    for (int i = 0; i < 4; i++)
        clearDetail(i);
    remaining = 0;
    console->stop();
    undo.clear();
    current.clear();
    tabs->setCurrentIndex(0);
    while (tabs->count() > 1)
        delete tabs->widget(1);
    for (auto v : views)
        for (auto key : v->actors.keys())
            v->remove(key);
    meshes.clear();
    current.clear();
    project = std::move(p);
    previous = -1;
    active = 0;
    for (auto dock : docks)
        dock->setVisible(project.workspace != "成果展示");
    restorePanes();
    arrange(project.layout);
    refreshTrees();
    updateTitle(false);
    status->setText("就绪");
}
void Window::open(QString file) {
    if (file.isEmpty())
        file = QFileDialog::getOpenFileName(this, "打开工程", {}, "MineVision (*.mvsproj)");
    if (file.isEmpty())
        return;
    try {
        auto p = Project::read(file);
        if (!confirm())
            return;
        bool needs = false, moved = false;
        for (auto d : p.data)
            if (d->path != "sample:mine") {
                if (!QFileInfo::exists(d->path)) {
                    auto path =
                        QFileDialog::getOpenFileName(this, "缺失，请重新定位或取消跳过 " + d->path);
                    if (path.isEmpty()) {
                        d->state = "缺失";
                        continue;
                    }
                    d->path = path;
                    moved = true;
                }
                if (QFileInfo::exists(d->path))
                    needs = true;
            }
        bool allow =
            !needs || QMessageBox::question(
                          this, "数据适配器",
                          "使用本机设置中的 Python 和内置读取器读取外部数据？拒绝将只恢复引用。") ==
                          QMessageBox::Yes;
        reset(p);
        remember(settings, file);
        if (moved)
            updateTitle();
        for (auto d : p.data) {
            if (d->state == "缺失")
                continue;
            if (!allow && d->path != "sample:mine")
                continue;
            if (d->path == "sample:mine" ||
                std::any_of(project.layers.begin(), project.layers.end(),
                            [d](const auto &l) { return l.source == d->id && l.anyVisible(); }))
                importFile(d->path, d->id);
        }
    } catch (QString &e) {
        QMessageBox::warning(this, "打开失败", e);
    }
}
void Window::recent(QMenu *m) {
    m->clear();
    for (auto path : settings.value("recent").toStringList())
        m->addAction(path, [this, path] { open(path); });
}
void Window::closeEvent(QCloseEvent *e) {
    if (!testing && !confirm()) {
        e->ignore();
        return;
    }
    ++epoch;
    console->stop();
    if (!testing)
        settings.setValue("state", saveState());
    e->accept();
}
void Window::dragEnterEvent(QDragEnterEvent *e) {
    if (e->mimeData()->hasUrls())
        e->acceptProposedAction();
}
void Window::dropEvent(QDropEvent *e) {
    QStringList paths;
    for (auto url : e->mimeData()->urls())
        if (url.isLocalFile()) {
            auto path = url.toLocalFile();
            if (path.endsWith(".mvsproj")) {
                open(path);
                return;
            }
            paths << path;
        }
    if (!paths.empty())
        wizard(paths);
}
} // namespace minevision
