// End-to-end checks execute against the installed GUI, including event delivery and swapped frames.
int verifyV2(Window &w, QString dir) {
    QFile log(dir + "/gui-2.txt");
    if (!log.open(QFile::WriteOnly))
        return 101;
    QTextStream out(&log);
    int failed = 0;
    auto check = [&](QString name, bool ok) {
        out << name << " " << (ok ? "PASS" : "FAIL") << Qt::endl;
        if (!ok)
            ++failed;
        return ok;
    };
    auto settle = [&]() {
        QElapsedTimer t;
        t.start();
        do {
            QTest::qWait(60);
        } while (!w.console->running.empty() && t.elapsed() < 60000);
    };
    auto snap = [&](QString name, QWidget *target = nullptr) {
        QTest::qWait(180);
        check(name, (target ? target : &w)->grab().save(dir + "/" + name + ".png"));
    };
    auto v = w.view();
    auto d = simulate(100000, std::make_shared<Job>());
    d->fields = true;
    for (auto &p : d->points) {
        p.intensity = quint16((p.xyz[2] - 400) * 20);
        p.classification = quint8(std::floor(p.xyz[2] / 22)) % 8;
    }
    w.project.origin = d->center();
    w.project.located = true;
    w.project.data[d->id] = d;
    w.meshes[d->id] = geometry(d, w.project.origin);
    w.addLayer(d->id);
    auto id = w.current;
    w.arrange(1);
    QTest::qWait(150);
    check("T01", w.views[1]->isVisible() && !w.views[2]->isVisible());
    w.arrange(2);
    QTest::qWait(120);
    check("T01 vertical", w.panes[1].panel->y() > w.panes[0].panel->y());
    w.arrange(3);
    QTest::qWait(150);
    check("T02", w.views[3]->isVisible());
    for (auto a : w.views)
        a->orient();
    w.actions["同步相机"]->trigger();
    for (int j = 0; j < 4; j++) {
        w.layer()->style[j].size = 3;
        w.layer()->style[j].ramp = j + 1;
    }
    w.apply();
    snap("02_four_fields");
    check("T05", w.views[0]->legend.isEmpty() && !w.views[1]->legend.isEmpty() &&
                     !w.views[2]->legend.isEmpty() && !w.views[3]->legend.isEmpty());
    for (int mode : {0, 1, 3}) {
        w.arrange(mode);
        QTest::qWait(220);
        int count = mode == 3 ? 4 : mode + 1;
        QList<double> samples;
        QElapsedTimer series;
        series.start();
        for (int step = 0; step < 30; step++) {
            QEventLoop loop;
            QTimer timeout;
            timeout.setSingleShot(true);
            QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
            QSet<int> swapped;
            for (int k = 0; k < count; k++)
                QObject::connect(w.views[k], &QOpenGLWidget::frameSwapped, &loop, [&, k] {
                    swapped.insert(k);
                    if (swapped.size() == count)
                        loop.quit();
                });
            QElapsedTimer frame;
            frame.start();
            v->renderer->GetActiveCamera()->Azimuth(.5);
            v->render();
            w.changedCamera();
            timeout.start(2500);
            loop.exec();
            if (swapped.size() != count) {
                check("frame timeout", false);
                break;
            }
            samples << frame.nsecsElapsed() * 1e-6;
        }
        if (samples.size() == 30) {
            auto ms = series.nsecsElapsed() * 1e-6;
            std::sort(samples.begin(), samples.end());
            out << "perf views " << count << " px " << v->width() << "x" << v->height() << " dpr "
                << v->devicePixelRatioF() << " fps " << 30000. / ms << " p50 " << samples[14] << " p95 "
                << samples[28] << " p99 " << samples[29] << " rss " << memory() << Qt::endl;
        }
    }
    auto previous = v->camera();
    auto c = v->rect().center();
    auto other = w.views[1];
    auto pixels = other->grabFramebuffer();
    QTest::mousePress(v, Qt::LeftButton, {}, c);
    bool equal = true;
    quint64 before = w.revision;
    QElapsedTimer t;
    t.start();
    for (int k = 1; k <= 12; k++) {
        QTest::mouseMove(v, c + QPoint(k * 4, k * 2), 12);
        QTest::qWait(5);
        if (v->camera() != other->camera())
            out << "delta " << k << " " << QJsonDocument(v->camera()).toJson(QJsonDocument::Compact)
                << " vs " << QJsonDocument(other->camera()).toJson(QJsonDocument::Compact) << Qt::endl;
        equal &= v->camera() == other->camera() && w.panes[0].revision == w.panes[1].revision;
    }
    out << "drag ms " << t.elapsed() << " revision " << before << " -> " << w.revision << Qt::endl;
    out << "match " << equal << " moved " << (v->camera() != previous) << " pixel "
        << (other->grabFramebuffer() != pixels) << Qt::endl;
    check("T06 before release", equal && w.revision >= before + 8 && v->camera() != previous &&
                                    other->grabFramebuffer() != pixels);
    QTest::mouseRelease(v, Qt::LeftButton, {}, c + QPoint(48, 24));
    previous = v->camera();
    for (int k = 0; k < 5; k++) {
        QWheelEvent e(c, v->mapToGlobal(c), {}, QPoint(0, 120), Qt::NoButton, {}, Qt::NoScrollPhase,
                      false);
        QApplication::sendEvent(v, &e);
        QTest::qWait(20);
    }
    check("T07", v->camera() != previous && v->camera() == other->camera());
    w.actions["同步相机"]->trigger();
    previous = other->camera();
    v->zoom(1.1);
    check("T08", previous == other->camera() && previous != v->camera());
    w.panes[0].group = w.panes[1].group = 1;
    w.panes[2].group = w.panes[3].group = 2;
    for (auto &p : w.panes)
        p.link->setText(p.group == 1 ? "A" : "B");
    previous = w.views[2]->camera();
    v->zoom(.9);
    check("T09", v->camera() == other->camera() && previous == w.views[2]->camera());
    snap("03_groups");
    w.actions["最大化当前视口"]->trigger();
    bool solo = !other->isVisible();
    w.actions["最大化当前视口"]->trigger();
    check("T10", solo && other->isVisible() && w.views[3]->isVisible());
    w.layer()->visibility[1] = 0;
    w.apply();
    check("T04", !other->actors[id]->GetVisibility() && v->actors[id]->GetVisibility());
    w.layer()->visibility[1] = 1;
    auto poly = w.meshes[d->id].GetPointer();
    w.layer()->style[0].mode = 2;
    w.apply();
    t.restart();
    w.layer()->style[0].ramp = 12;
    w.apply();
    auto elapsed = t.elapsed();
    out << "quad ramp CPU submit ms " << elapsed << Qt::endl;
    check("T20 geometry identity T21",
          poly == w.meshes[d->id].GetPointer() && w.layer()->style[1].ramp != w.layer()->style[0].ramp);
    auto modal = [&](QString name, int ms, bool accept = false) {
        QTimer::singleShot(ms, &w, [&, name, accept] {
            if (auto box = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
                check(name, box->grab().save(dir + "/" + name + ".png"));
                if (accept)
                    box->accept();
                else
                    box->reject();
            }
        });
    };
    QTest::qWait(150);
    auto initialLegend = v->legendRect;
    auto drag = initialLegend.center();
    auto delta = QPoint(36, 21);
    auto fixedCamera = v->camera();
    QTest::mousePress(v, Qt::LeftButton, {}, drag);
    QTest::mouseRelease(v, Qt::LeftButton, {}, drag + delta);
    QTest::qWait(120);
    check("T22 legend drag",
          !initialLegend.isEmpty() && initialLegend.translated(delta) == v->legendRect &&
              v->camera() == fixedCamera && w.layer()->style[0].symbol["legendX"] == v->legendRect.x());
    modal("04_05_symbology", 650);
    w.symbology();
    w.arrange(0);
    QTest::qWait(180);
    v->orient();
    check("T11", !other->isVisible() && v->isVisible() && w.meshes.size() == 1);
    w.actions["坐标查询"]->trigger();
    c = v->rect().center();
    for (int k = 0; k < 6; k++) {
        QPoint at = c + QPoint(5 - k, 0);
        QMouseEvent e(QEvent::MouseMove, at, v->mapToGlobal(at), Qt::NoButton, Qt::NoButton, {});
        QApplication::sendEvent(v, &e);
        QTest::qWait(9);
    }
    QTest::qWait(90);
    out << "hover " << v->hasMouseTracking() << " " << w.status->text() << Qt::endl;
    check("T23", w.querying && !w.hoverPoint.empty());
    t.restart();
    QTest::mouseClick(v, Qt::LeftButton, {}, c);
    out << "pick ms " << t.elapsed() << Qt::endl;
    check("T24", w.project.marks.size() == 1);
    auto marks = w.project.marks;
    v->renderer->GetActiveCamera()->Azimuth(12);
    v->render();
    w.changedCamera();
    snap("06_pick");
    check("T25", !marks.empty() && w.project.marks == marks);
    w.arrange(1);
    QTest::qWait(150);
    other->restore(v->camera());
    auto pointerImage = [&] {
        QImage img(other->size(), QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::transparent);
        QPainter p(&img);
        other->overlay(p);
        p.end();
        return img;
    };
    w.linkedPointer = false;
    auto hidden = pointerImage();
    w.linkedPointer = true;
    check("T28 projected cross", hidden != pointerImage());
    snap("06_linked");
    w.arrange(0);
    w.actions["复制查询"]->trigger();
    auto csv = dir + "/" + uid() + ".csv";
    w.savePoints(csv);
    settle();
    check("T30", QFileInfo(csv).size() > 50 && QApplication::clipboard()->text().contains("X "));
    w.pointAt(0, QPoint(2, 2), false);
    check("T29", w.hoverPoint.empty());
    w.actions["选择"]->trigger();
    w.relativeHeight();
    settle();
    auto values = d->scalars.value("相对高程 · Python");
    bool valid = values.size() == d->count;
    for (int k = 0; k < values.size(); k++)
        valid &= std::abs(values[k] - (d->points[k].xyz[2] - d->low[2])) < 1.e-8;
    check("J full scalar ID", valid && w.layer()->style[0].mode == 7);
    snap("15_python");
    w.importFile(root() + "/resources/samples/模拟高程.png");
    settle();
    w.arrange(3);
    w.panes[2].kind->setCurrentIndex(2);
    w.panes[3].kind->setCurrentIndex(1);
    w.activatePane(0);
    w.select(id);
    check("T03", w.panes[2].r && w.panes[2].r->isVisible() && v->isVisible());
    snap("01_mixed");
    w.project.file = dir + "/v2.mvsproj";
    if (!w.save())
        return 102;
    auto saved = Project::read(w.project.file);
    w.reset(saved);
    check("T12 settings", w.panes[2].kind->currentIndex() == 2 && w.panes[2].group == 2 &&
                              w.project.layout == 3 && w.project.marks == marks &&
                              w.project.find(id)->style[0].ramp == 2);
    w.reset({});
    modal("07_crs", 1800);
    w.spatialReference();
    QTemporaryDir tmp;
    QFile f(tmp.filePath("矿区 样例.geojson"));
    if (!f.open(QFile::WriteOnly))
        return 103;
    f.write(
        R"({"type":"FeatureCollection","features":[{"type":"Feature","id":45,"properties":{"采区":"北区","编号":9007199254740993},"geometry":{"type":"Polygon","coordinates":[[[117,30],[117.01,30],[117.01,30.01],[117,30.01],[117,30]],[[117.002,30.002],[117.003,30.002],[117.003,30.003],[117.002,30.002]]]}}]})");
    f.close();
    w.project.crs = "EPSG:32650";
    w.importFile(f.fileName());
    settle();
    if (check("T41 projection", w.layer() && w.project.data.first()->meta.contains("operation"))) {
        w.panes[0].kind->setCurrentIndex(1);
        w.attributes(1);
        w.resizeDocks({w.docks["控制台"]}, {250}, Qt::Vertical);
        QTest::qWait(1300);
        auto table = w.console->currentWidget()->findChild<QTableView *>();
        check("T51", table && table->model()->rowCount() == 1 &&
                         table->selectionModel()->selectedRows().size() == 1);
        snap("09_vector");
        w.console->setCurrentIndex(1);
        snap("13_jobs");
        w.console->setCurrentIndex(4);
        snap("14_perf");
        auto polygon = w.project.data.first();
        QFile csvControl(tmp.filePath("投影 控制.csv"));
        if (!csvControl.open(QIODevice::WriteOnly))
            return 106;
        csvControl.write("x,y\n500000,3318785.3525812062\n500400,3319185.3525812062\n");
        csvControl.close();
        w.importFile(csvControl.fileName(), {}, {}, "控制点", {{"crs", "EPSG:32650"}});
        settle();
        bool aligned = false;
        for (auto source : w.project.data)
            if (source != polygon && !source->points.empty() && !polygon->points.empty()) {
                auto a = source->points.front().xyz;
                auto b = polygon->points.front().xyz;
                out << "alignment dx dy " << a[0] - b[0] << " " << a[1] - b[1] << Qt::endl;
                aligned = source->crs == polygon->crs && std::hypot(a[0] - b[0], a[1] - b[1]) < 1.e-5;
            }
        check("T41 two sources", aligned && w.project.layers.size() == 2);
        if (aligned) {
            v->fit();
            snap("08_alignment");
        }
    }
    w.reset({});
    auto folder = tmp.filePath("多期 航测");
    if (!QDir().mkpath(folder + "/一期") || !QDir().mkpath(folder + "/cache"))
        return 107;
    QStringList photos;
    for (int k = 0; k < 3; k++) {
        auto path = folder + QString("/一期/航片 %1.jpg").arg(k);
        if (!QImage(root() + "/resources/samples/模拟高程.png").save(path))
            return 104;
        photos << path;
    }
    for (int k = 3; k < 1002; k++)
        if (!QFile::copy(photos.first(), folder + QString("/一期/航片 %1.jpg").arg(k)))
            return 108;
    if (!QFile::copy(photos.first(), folder + "/cache/ignore.jpg"))
        return 109;
    w.wizard({folder});
    w.console->stop();
    settle();
    check("T64 scan cancel", w.project.data.isEmpty() && w.console->running.empty());
    QTimer acceptScan;
    QObject::connect(&acceptScan, &QTimer::timeout, &w, [&] {
        if (auto box = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
            acceptScan.stop();
            check("10_import", box->grab().save(dir + "/10_import.png"));
            box->accept();
        }
    });
    acceptScan.start(700);
    w.wizard({folder, folder, photos.first()});
    settle();
    QTest::qWait(300);
    if (check("G photo grouping",
              w.project.data.size() == 1 && w.project.data.first()->meta["dataset"] == "photos")) {
        check("T55 T57 T62 T63 scan retry", w.project.data.first()->meta["fileCount"] == 1002 &&
                                                w.project.data.first()->meta["missingGPS"] == 1002);
        if (auto dlg = w.findChild<QDialog *>("dataset-" + w.project.data.firstKey())) {
            snap("11_photos", dlg);
            dlg->close();
        }
    }
    w.reset({});
    out << w.console->output->toPlainText() << Qt::endl << "failures " << failed << Qt::endl;
    return failed ? 105 : 0;
}
