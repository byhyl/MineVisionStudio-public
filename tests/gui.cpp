#include "window.h"
#define QT_WIDGETS_LIB
#define QT_GUI_LIB
#include <QTest>
#include <vtkCamera.h>
using namespace minevision;
#include "v2gui.inc"
#include "measurement.inc"
#include "validation.inc"
int runGui(Window &w, QString dir, int n) {
    QDir().mkpath(dir);
    if(n==-2)return verifyV2(w,dir);
    if (qEnvironmentVariableIsSet("MVS_REOPEN")) {
        auto path = dir + "/check.mvsproj";
        if (!QFileInfo::exists(path))
            return 95;
        w.settings.setValue("cache", QFileInfo(dir).absoluteFilePath() + "/cache");
        QTimer::singleShot(160, &w, [] {
            if (auto box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                if (auto yes = box->button(QMessageBox::Yes))
                    yes->click();
                else
                    box->reject();
            }
        });
        w.open(path);
        QElapsedTimer t;
        t.start();
        do {
            QTest::qWait(100);
        } while ((!w.console->running.empty() || w.lodTimer.isActive()) && t.elapsed() < 60000);
        w.settings.remove("cache");
        if (!w.console->running.empty() || w.project.data.size() != 3 || w.project.layers.size() != 3)
            return 96;
        for (auto d : w.project.data) {
            auto role = d->type == "激光点云" ? QString("机载激光点云") : d->type;
            if (d->state != "就绪" || d->parent != w.project.target(role) ||
                !d->meta.value("cacheHit").toBool())
                return 97;
            if (d->type == "激光点云" &&
                (!d->meta.value("indexHit").toBool() || !w.view()->detail.contains(d->id)))
                return 98;
        }
        QFile log(dir + "/reopen.txt");
        if (!log.open(QFile::WriteOnly))
            return 99;
        log.write(w.console->output->toPlainText().toUtf8() + "\nreopen PASS\n");
        return w.grab().save(dir + "/reopen.png") ? 0 : 100;
    }
    if (qEnvironmentVariableIsSet("MVS_BENCH") || qEnvironmentVariableIsSet("MVS_REAL")) {
        w.settings.setValue("cache", QFileInfo(dir).absoluteFilePath() + "/cache");
        int rc = qEnvironmentVariableIsSet("MVS_REAL") ? validateReal(w, dir) : measure(w, dir);
        w.settings.remove("cache");
        return rc;
    }
    QFile log(dir + "/gui" + QString::number(n) + ".txt");
    if (!log.open(QFile::WriteOnly | QFile::Text))
        return 11;
    QTextStream out(&log);
    auto wait = [](int ms = 240) { QTest::qWait(ms); };
    auto snap = [&](QString name) {
        wait();
        auto img = w.grab();
        bool ok = img.save(dir + "/" + name + ".png");
        out << name << " " << ok << Qt::endl;
    };
    auto idle = [&] {
        for (int i = 0; i < 600 && !w.console->running.isEmpty(); i++)
            wait(50);
    };
    auto v = w.view();
    QElapsedTimer timer;
    timer.start();
    if (n) {
        if (n < 1 || n > 5000000)
            return 14;
        // 每个相机增量必须对应一次 Qt 交换帧，不能用 GPU 命令入队速率代替。
        auto swap = [&](View *target) {
            QEventLoop loop;
            bool swapped = false;
            auto connection = QObject::connect(target, &QOpenGLWidget::frameSwapped, &loop, [&] {
                swapped = true;
                loop.quit();
            });
            QTimer::singleShot(4000, &loop, &QEventLoop::quit);
            target->update();
            loop.exec();
            QObject::disconnect(connection);
            return swapped;
        };

        auto job = std::make_shared<Job>();
        auto d = simulate(n, job);
        auto ms = timer.elapsed();
        w.project.data[d->id] = d;
        w.meshes[d->id] = geometry(d, d->center());
        w.addLayer(d->id);
        v->orient();
        if (!swap(v))
            return 15;
        auto first = timer.elapsed();
        wait(400);
        auto mem = memory();
        auto baseline = v->grabFramebuffer();
        timer.restart();
        for (int i = 0; i < 40; i++) {
            v->renderer->GetActiveCamera()->Azimuth(1.5);
            v->render();
            if (!swap(v))
                return 16;
        }
        double fps = 40000. / std::max<qint64>(1, timer.elapsed());
        if (v->grabFramebuffer() == baseline)
            return 17;
        auto previousFrame = v->grabFramebuffer();
        int unique = 0;
        timer.restart();
        for (int frame = 0; frame < 40; ++frame) {
            v->renderer->GetActiveCamera()->Azimuth(-1.5);
            v->render();
            if (!swap(v))
                return 20;
            auto pixels = v->grabFramebuffer();
            if (!pixels.isNull() && pixels != previousFrame)
                ++unique;
            previousFrame = pixels;
        }
        double verifiedFps = unique * 1000.0 / std::max<qint64>(1, timer.elapsed());
        timer.restart();
        w.layer()->style[0].mode = 2;
        w.apply();
        if (!swap(v))
            return 18;
        auto mode = timer.elapsed();
        timer.restart();
        w.arrange(3);
        QCoreApplication::processEvents();
        for (auto a : w.views) {
            a->restore(v->camera());
            if (!swap(a))
                return 19;
        }
        out << "n,generate_ms,first_ms,rss_MiB,peak_MiB,fps,mode_ms,quad_ms,extra_MiB,changed,readback_"
               "fps\n"
            << n << "," << ms << "," << first << "," << mem << "," << memory(true) << "," << fps << ","
            << mode << "," << timer.elapsed() << "," << memory() - mem << "," << unique << ","
            << verifiedFps << Qt::endl;
        return 0;
    }
    w.project.name = "台阶矿坑 · 模拟示例";
    w.importFile("sample:mine");
    idle();
    wait();
    if (!w.layer())
        return 12;
    snap("01_软件主界面");
    auto pos = v->rect().center();
    auto before = v->camera();
    QTest::mouseClick(v, Qt::LeftButton, {}, pos);
    out << "pick " << w.status->text() << Qt::endl;
    for (auto btn : {Qt::LeftButton, Qt::MiddleButton}) {
        QTest::mousePress(v, btn, {}, pos);
        QTest::mouseMove(v, pos + QPoint(60, 32), 50);
        QTest::mouseRelease(v, btn, {}, pos + QPoint(60, 32));
        wait();
        out << "camera changed " << (v->camera() != before) << Qt::endl;
        before = v->camera();
    }
    v->zoom(1.1);
    w.layer()->style[0].mode = 2;
    w.layer()->style[0].size = 3;
    w.inspect();
    w.apply();
    snap("02_三维点云视图");
    auto id = w.current;
    auto l = *w.layer();
    l.visible = false;
    w.change(l);
    out << "hidden " << !v->actors[id]->GetVisibility() << Qt::endl;
    w.undo.undo();
    w.undo.redo();
    w.undo.undo();
    w.actions["透视投影"]->trigger();
    w.actions["顶视"]->trigger();
    w.actions["正交投影"]->trigger();
    v->orient();
    w.layer()->style[0].mode = 0;
    w.layer()->style[0].size = 2;
    for (auto a : w.views)
        a->restore(v->camera());
    w.arrange(1);
    wait();
    for (auto a : w.views)
        a->fit();
    snap("04_双视口布局");
    w.arrange(3);
    wait();
    for (int i = 0; i < 4; i++)
        w.views[i]->orient(i < 2 ? 6 : i == 2 ? 4 : 0);
    snap("05_四视口布局");
    w.arrange(0);
    wait();
    v->orient();
    w.layer()->style[0].box = true;
    w.layer()->style[0].opacity = 84;
    w.apply();
    w.inspect();
    snap("06_属性面板");
    w.layer()->style[0].box = false;
    w.layer()->style[0].opacity = 100;
    w.apply();
    w.importFile(root() + "/resources/samples/模拟高程.png");
    idle();
    snap("03_二维影像视图");
    w.tabs->setCurrentIndex(0);
    w.select(id);
    QTimer::singleShot(420, [&] {
        auto dialog = QApplication::activeModalWidget();
        if (dialog) {
            dialog->grab().save(dir + "/07_系统设置.png");
            dialog->close();
        }
    });
    w.preferences();
    w.console->demo(defaultPython(), 1000);
    idle();
    out << w.console->python->toPlainText() << Qt::endl;
    w.resizeDocks({w.docks["控制台"]}, {285}, Qt::Vertical);
    snap("08_Python接口测试");
    w.console->demo("Z:/missing/python.exe", 10);
    idle();
    w.console->demo(defaultPython(), 10);
    w.console->stop();
    idle();
    w.console->demo(defaultPython(), -2);
    idle();
    for (int i = 0; i < w.console->jobs->topLevelItemCount(); i++)
        out << w.console->jobs->topLevelItem(i)->text(4) << " ";
    out << Qt::endl;
    w.console->setCurrentIndex(0);
    w.theme(true);
    w.refreshTrees();
    w.resize(1366, 768);
    w.resetLayout();
    wait();
    v->fit();
    snap("09_浅色小屏");
    w.theme(false);
    w.docks["属性"]->setFloating(true);
    wait();
    w.resetLayout();
    wait();
    for (int i = 0; i < 3; i++) {
        for (auto name : {"多视图分析", "成果展示", "数据浏览"}) {
            w.workspace(name);
            wait(80);
        }
        out << "cycle " << i << " " << memory() << Qt::endl;
    }
    w.project.file = dir + "/测试 项目.mvsproj";
    if (!w.save())
        return 13;
    auto cam = v->camera();
    for (int i = 0; i < 3; i++) {
        QTimer::singleShot(100, &w, [] {
            if (auto box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                if (auto yes = box->button(QMessageBox::Yes))
                    yes->click();
        });
        w.open(w.project.file);
        idle();
        wait();
        out << "restore " << (cam == v->camera()) << " " << w.project.layers.size() << " " << memory()
            << Qt::endl;
    }
    w.importFile("sample:mine");
    w.reset({});
    auto fixtures = QDir(dir).absoluteFilePath("../../build/样例 数据/");
    if (QFileInfo::exists(fixtures + "test.laz")) {
        for (QString ext : {"laz", "las", "tif"}) {
            w.reset({});
            w.importFile(fixtures + "test." + ext);
            idle();
            if (!w.layer())
                return 25;
            auto source = w.project.data[w.layer()->source];
            if (ext == "tif") {
                if (!w.image() || source->crs.isEmpty())
                    return 26;
                out << "raster " << source->crs << " " << source->image.width() << Qt::endl;
            } else {
                if (!source->fields || source->points.size() != 10000)
                    return 27;
                w.layer()->style[0].mode = 3;
                w.apply();
                wait(100);
                w.layer()->style[0].mode = 4;
                w.apply();
                out << ext << " points " << source->count << " intensity "
                    << source->points.front().intensity << Qt::endl;
            }
            w.removeLayers();
            if (w.project.data.size() != 1 || !w.project.layers.isEmpty())
                return 28;
        }
    }
    w.reset({});
    auto good = root() + "/resources/samples/模拟高程.png";
    auto missing = dir + "/缺失 文件.png";
    w.importFile(missing);
    idle();
    if (w.project.data.size() != 1 || w.project.data.first()->state != "缺失")
        return 35;
    auto key = w.project.data.firstKey();
    w.importFile(good, key);
    idle();
    if (w.project.data.value(key)->state != "就绪" || w.project.layers.size() != 1)
        return 36;
    w.importFile(good);
    if (w.project.data.size() != 1)
        return 37;
    w.eraseResource(key);
    w.refreshTrees();
    if (!w.project.data.empty() || !QFileInfo::exists(good))
        return 38;
    w.importFile("sample:mine");
    w.eraseResource(w.project.data.firstKey());
    idle();
    if (!w.project.data.empty() || !w.project.layers.empty())
        return 39;
    out << "missing-relink duplicate remove-during-load PASS" << Qt::endl;
    QTemporaryDir temp;
    if (!temp.isValid())
        return 40;
    auto a = temp.filePath("目录 一/同名.png"), b = temp.filePath("目录 二/同名.png");
    for (auto path : {a, b}) {
        QDir().mkpath(QFileInfo(path).absolutePath());
        if (!QFile::copy(good, path))
            return 41;
    }
    auto dialog = [&](bool accept) {
        QTimer::singleShot(120, &w, [accept] {
            if (auto box = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
                if (accept)
                    box->accept();
                else
                    box->reject();
            }
        });
    };
    dialog(false);
    w.wizard({a});
    if (!w.project.data.empty())
        return 42;
    dialog(true);
    w.tree->dropped(w.project.target("DOM"), {a});
    idle();
    if (w.project.data.size() != 1 || w.project.data.first()->parent != w.project.target("DOM") ||
        w.project.data.first()->type != "DOM")
        return 43;
    auto first = w.project.data.first();
    w.setProperty("testFiles", QStringList{b});
    dialog(true);
    w.actions["导入DEM"]->trigger();
    idle();
    if (w.project.data.size() != 2 || !w.layer() || w.project.data[w.layer()->source]->type != "DEM")
        return 44;
    auto moved = temp.filePath("moved.png");
    if (!QFile::rename(a, moved))
        return 45;
    w.importFile(moved, first->id);
    idle();
    if (w.project.data.value(first->id)->path != moved)
        return 46;
    w.reset({});
    if (QFileInfo::exists(fixtures + "test.tif")) {
        dialog(true);
        w.wizard({moved, fixtures + "test.tif", fixtures + "test.las"});
        idle();
        if (w.project.layers.size() != 3)
            return 47;
        w.reset({});
    }
    out << "cancel-wizard drop-target menu same-name moved-source mixed-batch PASS" << Qt::endl;
    w.console->demo(defaultPython(), 100);
    wait(70);
    out << "finished" << Qt::endl;
    return 0;
}
