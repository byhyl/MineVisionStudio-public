// 共用 V0.1/V0.2 基准。只读取环境变量给出的本地测试数据。
int measure(Window &w, QString dir) {
    QDir().mkpath(dir);
    QFile file(dir + "/frames.csv");
    if (!file.open(QFile::WriteOnly))
        return 91;
    QTextStream out(&file);
    out << "name,run,first_ms,loaded,width,height,rss,peak,fps,p95,p99,release_mib" << Qt::endl;
    auto paths = qEnvironmentVariable("MVS_INPUTS").split(';', Qt::SkipEmptyParts);
    for (auto path : paths)
        for (int i = 0; i < 3; i++) {
            w.reset({});
            QTest::qWait(200);
            QElapsedTimer timer;
            timer.start();
            w.importFile(path);
            while (!w.layer() && timer.elapsed() < 90000)
                QTest::qWait(10);
            if (!w.layer()) {
                out << path << ",failed" << Qt::endl;
                return 92;
            }
            w.grab();
            auto elapsed = timer.elapsed();
            auto d = w.project.data[w.layer()->source];
            auto size = d->image.size();
            auto points = d->points.size();
            auto rss = memory();
            QList<double> times;
            timer.restart();
            for (int k = 0; k < 40; k++) {
                QElapsedTimer t;
                t.start();
                if (auto r = w.image()) {
                    r->scale(1.005, 1.005);
                    r->viewport()->repaint();
                    r->viewport()->grab();
                } else {
                    w.view()->renderer->GetActiveCamera()->Azimuth(1);
                    w.view()->render();
                    w.view()->grabFramebuffer();
                }
                QCoreApplication::processEvents();
                times.append(t.nsecsElapsed() * 1e-6);
            }
            double fps = 40000. / qMax<qint64>(1, timer.elapsed());
            std::sort(times.begin(), times.end());
            auto peak = memory(true);
            while (!w.console->running.isEmpty() && timer.elapsed() < 120000)
                QTest::qWait(50);
            d.reset();
            w.reset({});
            QTest::qWait(300);
            out << QFileInfo(path).fileName() << "," << i << "," << elapsed << "," << points << ","
                << size.width() << "," << size.height() << "," << rss << "," << peak << "," << fps << ","
                << times[37] << "," << times[39] << "," << memory() << Qt::endl;
        }
    return 0;
}
