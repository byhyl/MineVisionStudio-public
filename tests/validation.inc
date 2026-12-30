int validateReal(Window &w, QString dir) {
    QFile log(dir + "/real-gui.txt");
    if (!log.open(QFile::WriteOnly))
        return 70;
    QTextStream out(&log);
    auto paths = qEnvironmentVariable("MVS_INPUTS").split(';');
    if (paths.size() != 3)
        return 71;
    auto until = [](auto fn, int ms = 60000) {
        QElapsedTimer t;
        t.start();
        do {
            QTest::qWait(60);
            if (fn())
                return true;
        } while (t.elapsed() < ms);
        return false;
    };
    auto snap = [&](QString name) {
        QTest::qWait(200);
        out << name << " " << w.grab().save(dir + "/" + name + ".png") << Qt::endl;
    };
    QStringList roles = {"DOM", "DEM", "激光点云"};
    w.reset({});
    w.project.name = "ExampleDataset";
    for (int k = 0; k < 3; k++) {
        QTimer::singleShot(380, &w, [&, k] {
            if (auto dlg = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
                if (!k)
                    dlg->grab().save(dir + "/wizard.png");
                dlg->accept();
            }
        });
        auto folder = w.project.target(roles[k]);
        QTreeWidgetItemIterator it(w.tree);
        while (*it && (*it)->data(0, Qt::UserRole + 1).toString() != folder)
            ++it;
        if (!*it)
            return 89;
        for (auto parent = (*it)->parent(); parent; parent = parent->parent())
            parent->setExpanded(true);
        w.tree->scrollToItem(*it);
        w.setProperty("testFiles", QStringList{paths[k]});
        QTimer::singleShot(60, &w, [] {
            if (auto menu = qobject_cast<QMenu *>(QApplication::activePopupWidget())) {
                auto first = menu->actions().first();
                menu->close();
                first->trigger();
            }
        });
        w.tree->customContextMenuRequested(w.tree->visualItemRect(*it).center());
        if (w.property("testFiles").isValid())
            return 90;
        out << "context menu " << roles[k] << Qt::endl;
        if (!until([&] { return w.pending.empty(); }))
            return 72;
        out << w.console->output->toPlainText().right(350) << Qt::endl;
        if (!w.layer())
            return 73;
        auto d = w.project.data[w.layer()->source];
        out << d->path << " " << d->parent << " " << d->state << Qt::endl;
        if (d->parent != w.project.target(roles[k]))
            return 74;
        if (k < 2) {
            auto r = w.image();
            if (!r)
                return 75;
            auto ready = [&] {
                return !r->settle.isActive() && !r->busy && r->todo.empty() && !r->visible.empty();
            };
            if (!until(ready, 12000)) {
                out << w.status->text() << Qt::endl;
                return 76;
            }
            snap(roles[k] + "-overview");
            QElapsedTimer t;
            t.start();
            for (int z = 0; z < 16; z++) {
                r->scale(1.12, 1.12);
                r->changed();
            }
            r->oneToOne();
            r->centerOn(r->scene.sceneRect().center());
            r->changed();
            if (!until(ready, 15000) || r->level != 0)
                return 77;
            out << "1:1 ms " << t.elapsed() << " tiles " << r->visible.size() << Qt::endl;
            r->viewport()->setMouseTracking(false);
            r->hover.stop();
            w.status->clear();
            r->pixel = QPoint(d->meta["width"].toInt() / 2, d->meta["height"].toInt() / 2);
            r->wantPixel = true;
            r->sendNext();
            if (!until(
                    [&] {
                        return w.status->text().contains(QStringLiteral("原值 ") + qEnvironmentVariable(k == 0 ? "MVS_DOM_CENTER" : "MVS_DEM_CENTER"));
                    },
                    3000))
                return 78;
            out << w.status->text() << Qt::endl;
            snap(roles[k] + "-native");
            w.queryMode(true);
            const auto expected = r->pixel;
            // At native scale mapFromScene rounds half-pixels toward the next cell.
            auto click = r->mapFromScene(QPointF(expected));
            auto scenePoint = r->mapToScene(click);
            if (QPoint(int(scenePoint.x()), int(scenePoint.y())) != expected)
                return 111;
            QTest::mouseClick(r->viewport(), Qt::LeftButton, {}, click);
            if (!until([&] { return !w.project.marks.empty(); }, 3000))
                return 109;
            auto m = w.project.marks.last().toObject();
            out << "pixel lock " << m["text"].toString().simplified() << Qt::endl;
            if (m["pixel"].toArray() != QJsonArray{expected.x(), expected.y()} ||
                (k == 0 && !m["z"].isNull()) ||
                (k == 1 && (!m["z"].isDouble() || std::abs(m["z"].toDouble() - qEnvironmentVariable("MVS_DEM_CENTER").toDouble()) > .01)))
                return 110;
            snap(roles[k] + "-query");
            w.queryMode(false);
            w.removeMark();
        } else {
            auto v = w.view();
            snap("cloud-overview");
            w.console->setCurrentIndex(1);
            snap("tasks");
            if (!until([&] { return w.indexing.empty(); }, 160000) || d->indexState != "就绪") {
                out << d->error << Qt::endl;
                return 79;
            }
            w.console->setCurrentIndex(0);
            v->orient(4);
            v->zoom(25);
            QElapsedTimer t;
            t.start();
            if (!until([&] { return v->detail.contains(d->id); }, 20000)) {
                out << w.status->text() << w.console->output->toPlainText().right(450) << Qt::endl;
                return 80;
            }
            out << "refine ms " << t.elapsed() << " "
                << QJsonDocument(v->detail[d->id]->meta).toJson(QJsonDocument::Compact) << Qt::endl;
            snap("cloud-local");
            auto box = v->rect().adjusted(100, 100, -100, -100);
            QTest::mousePress(v, Qt::LeftButton, Qt::ShiftModifier, box.topLeft());
            QTest::mouseMove(v, box.bottomRight(), 30);
            QTest::mouseRelease(v, Qt::LeftButton, Qt::ShiftModifier, box.bottomRight());
            QTest::qWait(100);
            if (!until([&] { return v->requests.empty(); }) || !v->detail[d->id]->meta["exact"].toBool())
                return 81;
            if (!w.status->text().contains("局部原始点") || v->detail[d->id]->points.size() >= 254440)
                return 91;
            out << "ROI " << w.status->text() << Qt::endl;
            snap("cloud-ROI");
            w.queryMode(true);
            t.restart();
            auto center = v->rect().center();
            w.pointAt(0, center, true);
            w.pointAt(0, center + QPoint(2, 0), true);
            if (!until([&] { return w.console->running.empty(); }, 15000) ||
                w.project.marks.size() != 1 ||
                !w.project.marks.first().toObject()["type"].toString().startsWith("索引回查")) {
                out << "precise failure " << w.status->text() << Qt::endl;
                return 106;
            }
            out << "T26 T27 precise ms " << t.elapsed() << " "
                << QJsonDocument(w.project.marks).toJson(QJsonDocument::Compact) << Qt::endl;
            snap("precise");
            w.queryMode(false);
            w.removeMark();
            w.console->setCurrentIndex(4);
            snap("performance");
            w.console->setCurrentIndex(0);
        }
    }
    w.hideEmpty = true;
    auto id = w.layer()->source;
    auto dest = w.project.target("机载激光点云");
    QTreeWidgetItemIterator node(w.tree);
    while (*node && (*node)->data(0, Qt::UserRole).toString() != id)
        ++node;
    if (!*node)
        return 82;
    w.tree->clearSelection();
    (*node)->setSelected(true);
    w.tree->dropped(dest, {});
    if (w.project.data[id]->parent != dest)
        return 82;
    w.resizeDocks({w.docks["项目管理"]}, {410}, Qt::Vertical);
    w.resizeDocks({w.docks["项目管理"]}, {342}, Qt::Horizontal);
    w.project.folder(dest)->expanded = true;
    w.refreshTrees();
    snap("tree");
    w.project.file = dir + "/check.mvsproj";
    if (!w.save())
        return 83;
    out << "saved" << Qt::endl;
    QTimer::singleShot(300, &w, [&] {
        if (auto dlg = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            out << dlg->text() << Qt::endl;
            if (auto yes = dlg->button(QMessageBox::Yes))
                yes->click();
            else
                dlg->reject();
        }
    });

    w.open(w.project.file);
    out << "opened" << Qt::endl;
    if (!until([&] { return w.console->running.empty(); }) || w.project.layers.size() != 3 ||
        !w.project.data.contains(id) || w.project.data[id]->parent != dest)
        return 84;
    for (auto d : w.project.data)
        if (d->state != "就绪")
            return 85;
    if (!until([&] { return !w.lodTimer.isActive() && w.console->running.empty(); }))
        return 86;
    snap("restore");
    w.actions["源数据统计（Python）"]->trigger();
    if (!until([&] { return w.console->running.empty(); }))
        return 87;
    out << w.console->python->toPlainText() << Qt::endl;
    if (!w.console->python->toPlainText().contains("81471473"))
        return 88;
    snap("source-stats");
    w.arrange(3);
    for (auto &l : w.project.layers) {
        auto source = w.project.data.value(l.source);
        if (source->type == "DOM")
            w.panes[1].imageId = l.id;
        if (source->type == "DEM")
            w.panes[2].imageId = l.id;
        if (source->type == "激光点云") {
            w.select(l.id);
            l.style[0].mode = 2;
            l.style[3].mode = 0;
        }
    }
    for (int j : {1, 2})
        w.panes[j].kind->setCurrentIndex(3);
    w.activatePane(0);
    w.views[3]->restore(w.views[0]->camera());
    w.apply();
    if (!until(
            [&] {
                for (int i : {1, 2})
                    if (!w.panes[i].r || w.panes[i].r->visible.empty())
                        return false;
                return true;
            },
            15000))
        return 107;
    if (!until([&] { return w.console->running.empty() && !w.lodTimer.isActive(); }, 20000))
        return 108;
    snap("real-mixed");
    out << w.console->output->toPlainText() << Qt::endl << "PASS" << Qt::endl;
    return 0;
}
