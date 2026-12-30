#include "window.h"
namespace minevision {
void CatalogTree::dropEvent(QDropEvent *e) {
    auto t = itemAt(e->position().toPoint());
    if (t && !t->data(0, Qt::UserRole).toString().isEmpty())
        t = t->parent();
    QStringList paths;
    for (auto u : e->mimeData()->urls())
        if (u.isLocalFile())
            paths << u.toLocalFile();
    QString folder = t ? t->data(0, Qt::UserRole + 1).toString() : "";
    e->setDropAction(Qt::CopyAction);
    e->accept();
    if (dropped)
        dropped(folder, paths);
}
void Window::eraseResource(QString key) {
    if (auto j = indexing.take(key))
        j->cancel = true;
    for (int i = 0; i < 4; i++)
        clearDetail(i, key);
    if (auto j = pending.take(key))
        j->cancel = true;
    for (auto &l : project.layers)
        if (l.source == key)
            for (auto v : views)
                v->remove(l.id);
    for (int i = tabs->count() - 1; i > 0; i--)
        if (auto r = dynamic_cast<RasterView *>(tabs->widget(i)); r && r->src->id == key)
            delete r;
    project.layers.removeIf([key](auto &l) { return l.source == key; });
    for (auto j = project.marks.size(); j-- > 0;)
        if (!project.find(project.marks.at(j).toObject()["layer"].toString()))
            project.marks.removeAt(j);
    meshes.remove(key);
    project.data.remove(key);
    undo.clear();
    if (!layer())
        current.clear();
    if (meshes.empty())
        project.located = false;
}
void Window::catalog() {
    tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    tree->setDragDropMode(QAbstractItemView::DragDrop);
    tree->setDefaultDropAction(Qt::CopyAction);
    tree->setDragEnabled(true);
    tree->setAcceptDrops(true);
    auto folderKey = [](auto item) { return item->data(0, Qt::UserRole + 1).toString(); };
    tree->dropped = [=, this](QString dest, QStringList paths) {
        if (!paths.empty()) {
            auto f = project.folder(dest);
            wizard(paths, dest, f ? f->role : QString());
            return;
        }
        for (auto item : tree->selectedItems()) {
            auto id = item->data(0, Qt::UserRole).toString();
            if (!project.move(id.isEmpty() ? folderKey(item) : id, dest))
                console->log("无效目录或循环引用", "项目", "WARNING");
        }
        if (auto f = project.folder(dest))
            f->expanded = true;
        updateTitle();
        QTimer::singleShot(0, this, [this] { drawCatalog(); });
    };
    connect(tree, &QTreeWidget::itemExpanded, this, [=, this](auto t) {
        if (auto f = project.folder(folderKey(t)))
            f->expanded = true;
    });
    connect(tree, &QTreeWidget::itemCollapsed, this, [=, this](auto t) {
        if (auto f = project.folder(folderKey(t)))
            f->expanded = false;
    });
    connect(tree, &QTreeWidget::itemClicked, this, [this](auto t, int) {
        auto id = t->data(0, Qt::UserRole).toString();
        for (auto &l : project.layers)
            if (l.source == id) {
                select(l.id);
                break;
            }
    });
    connect(tree, &QTreeWidget::itemChanged, this, [this](auto t, int) {
        auto id = t->data(0, Qt::UserRole).toString();
        if (id.isEmpty())
            return;
        bool visible = t->checkState(0) == Qt::Checked;
        for (auto &l : project.layers)
            if (l.source == id && !l.locked) {
                l.visible = visible;
                l.visibility.fill(-1);
            }
        if (visible && project.data.contains(id) && project.data[id]->state == "待加载")
            QTimer::singleShot(0, this, [this, id] {
                if (auto d = project.data.value(id))
                    importFile(d->path, id);
            });
        updateTitle();
        if (!tree->property("sync").toBool()) {
            tree->setProperty("sync", true);
            QTimer::singleShot(0, this, [this] {
                tree->setProperty("sync", false);
                refreshTrees();
                inspect();
                apply();
            });
        }
    });
    connect(tree, &QWidget::customContextMenuRequested, this, [=, this](QPoint pos) {
        auto t = tree->itemAt(pos);
        QString id = t ? t->data(0, Qt::UserRole).toString() : "";
        auto d = project.data.value(id);
        auto parent = d ? d->parent : t ? folderKey(t) : QString();
        auto f = project.folder(parent);
        auto type = f ? f->role : QString();
        QStringList refs;
        for (auto item : tree->selectedItems()) {
            auto k = item->data(0, Qt::UserRole).toString();
            if (!k.isEmpty())
                refs << k;
        }
        if (!id.isEmpty() && !refs.contains(id))
            refs = {id};
        QMenu m;
        m.addAction("导入到此目录…", [=, this] { wizard({}, parent, type); });
        m.addAction("新建子文件夹", [=, this] {
            auto s = QInputDialog::getText(this, "目录", "名称").trimmed();
            if (s.isEmpty())
                return;
            project.folders.append({uid(), parent, s, {}, true});
            if (auto p = project.folder(parent))
                p->expanded = true;
            drawCatalog();
            updateTitle();
        });
        m.addAction("重命名", [=, this] {
            auto s = QInputDialog::getText(this, "重命名", "名称").trimmed();
            if (s.isEmpty())
                return;
            if (d)
                d->name = s;
            else if (auto p = project.folder(parent))
                p->name = s;
            else
                project.name = s;
            drawCatalog();
            updateTitle();
        });
        if (d) {
            m.addSeparator();
            m.addAction("查看属性 / 定位", [=, this] {
                for (auto &l : project.layers)
                    if (l.source == id) {
                        select(l.id);
                        actions["聚焦"]->trigger();
                        return;
                    }
                addLayer(id);
            });
            m.addAction("添加场景引用", [=, this] { addLayer(id); });
            if (d->meta["provider"] == "laspy")
                m.addAction("重建空间索引", [this, d] { buildIndex(d, true); });
            if (!d->cache.isEmpty())
                m.addAction("清理此资源缓存…", [this, d] {
                    if (!console->running.empty()) {
                        status->setText("请等待任务结束后清理");
                        return;
                    }
                    if (QMessageBox::question(
                            this, "缓存",
                            "清除该资源的预览、空间索引和瓦片？将关闭该资源的影像视图。") !=
                        QMessageBox::Yes)
                        return;
                    for (int i = tabs->count() - 1; i > 0; --i)
                        if (auto r = dynamic_cast<RasterView *>(tabs->widget(i)); r && r->src == d)
                            delete r;
                    for (int i = 0; i < 4; i++)
                        clearDetail(i, d->id);
                    QDir dir(d->cache);
                    if (QFileInfo(d->cache).isSymLink() ||
                        !QRegularExpression("^[0-9a-f]{64}$").match(dir.dirName()).hasMatch())
                        return;
                    int removed = 0;
                    for (auto file : dir.entryInfoList(QDir::Files | QDir::NoSymLinks)) {
                        if (QRegularExpression(
                                "^(preview|cells[.]bin|nodes[.]bin|grid[.]json|t[0-9_]+[.]rgba)$")
                                .match(file.fileName())
                                .hasMatch() &&
                            QFile::remove(file.absoluteFilePath()))
                            removed++;
                    }
                    d->indexState.clear();
                    d->meta.remove("indexBytes");
                    apply();
                    inspect();
                    status->setText(QString("已清理 %1 个缓存文件").arg(removed));
                });
            m.addAction("重新加载 / 重试", [=, this] { importFile(d->path, id); });
            m.addAction("采集与来源…", [=, this] {
                QDialog dlg(this);
                auto form = new QFormLayout(&dlg);
                QMap<QString, QLineEdit *> fields;
                for (QString key : {"矿区", "测区", "采集时间", "传感器", "型号", "航次", "批次",
                                    "原始资源ID", "派生成果ID", "高程基准"}) {
                    auto edit = new QLineEdit(d->survey[key].toString());
                    fields[key] = edit;
                    form->addRow(key, edit);
                }
                auto ok = new QPushButton("保存");
                form->addRow(ok);
                connect(ok, &QPushButton::clicked, &dlg, &QDialog::accept);
                if (dlg.exec()) {
                    for (auto k : fields.keys())
                        d->survey[k] = fields[k]->text();
                    updateTitle();
                    inspect();
                }
            });
            if (d->path != "sample:mine") {
                m.addAction("指定资源 CRS…", [=, this] {
                    bool ok = false;
                    auto crs = QInputDialog::getText(
                        this, "空间参考", "仅赋值，不重投影。留空恢复源 CRS。", QLineEdit::Normal,
                        d->options.value("crs").toString(), &ok);
                    if (ok && !indexing.contains(id) && !pending.contains(id)) {
                        d->options["crs"] = crs.trimmed();
                        importFile(d->path, id);
                        updateTitle();
                    }
                });
                m.addAction("重新关联…", [=, this] {
                    auto path = QFileDialog::getOpenFileName(this, "选择源文件");
                    if (!path.isEmpty()) {
                        importFile(path, id);
                        updateTitle();
                    }
                });
                m.addAction("打开所在文件夹", [d] {
                    QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(d->path).absolutePath()));
                });
            }
            m.addAction("移除所选引用（保留磁盘文件）", [=, this] {
                for (auto k : refs)
                    eraseResource(k);
                refreshTrees();
                inspect();
                apply();
                updateTitle();
            });
        }
        m.addSeparator();
        m.addAction("展开全部", tree, &QTreeWidget::expandAll);
        m.addAction("折叠全部", tree, &QTreeWidget::collapseAll);
        m.addAction(hideEmpty ? "显示空目录" : "隐藏空目录", [this] {
            hideEmpty = !hideEmpty;
            drawCatalog();
        });
        m.exec(tree->viewport()->mapToGlobal(pos));
    });
}
void Window::drawCatalog() {
    QSignalBlocker guard(tree);
    tree->clear();
    auto top = new QTreeWidgetItem(tree, {project.name + QString("  (%1)").arg(project.data.size())});
    top->setIcon(0, icon("logo"));
    top->setExpanded(true);
    QMap<QString, QTreeWidgetItem *> nodes;
    nodes[""] = top;
    for (auto &f : project.folders) {
        auto t = new QTreeWidgetItem(QStringList{f.name});
        nodes[f.id] = t;
        t->setData(0, Qt::UserRole + 1, f.id);
        t->setToolTip(0, f.name);
        t->setIcon(0, icon("folder"));
        t->setFlags(t->flags() | Qt::ItemIsAutoTristate | Qt::ItemIsUserCheckable);
    }
    for (auto &f : project.folders)
        nodes[f.parent]->addChild(nodes[f.id]);
    auto data = project.data.values();
    std::stable_sort(data.begin(), data.end(), [](auto a, auto b) { return a->order < b->order; });
    QMap<QString, int> counts;
    for (auto d : data) {
        auto parent = nodes.value(d->parent, top);
        QString tags = d->name + " " + d->state + " " + d->type + " " + d->format + " " + d->indexState +
                       " " + d->survey["采集时间"].toString();
        for (auto t = parent; t; t = t->parent())
            tags += " " + t->text(0);
        if (!tags.contains(filter, Qt::CaseInsensitive))
            continue;
        auto item =
            new QTreeWidgetItem(parent, {d->name + (d->state == "就绪" ? "" : " · " + d->state)});
        item->setData(0, Qt::UserRole, d->id);
        item->setToolTip(0, d->path + "\n" + d->type + "  " + d->state + "  " + d->indexState + "\n" +
                                d->error);
        item->setIcon(0, icon(d->kind == "网格"   ? "mesh"
                              : d->kind == "矢量" ? "layers"
                              : d->image.isNull() ? "cloud"
                                                  : "image"));
        bool visible = false;
        for (auto &l : project.layers)
            if (l.source == d->id && l.visible)
                visible = true;
        item->setCheckState(0, visible ? Qt::Checked : Qt::Unchecked);
        for (auto t = parent; t && t != top; t = t->parent())
            counts[t->data(0, Qt::UserRole + 1).toString()]++;
    }
    for (auto &f : project.folders) {
        auto t = nodes[f.id];
        int n = counts[f.id];
        t->setExpanded(f.expanded || !filter.isEmpty());
        if (n)
            t->setText(0, f.name + QString("  (%1)").arg(n));
        else
            t->setHidden(hideEmpty ||
                         (!filter.isEmpty() && !f.name.contains(filter, Qt::CaseInsensitive)));
        if (!n)
            t->setFlags(t->flags() & ~Qt::ItemIsUserCheckable);
    }
}
} // namespace minevision
