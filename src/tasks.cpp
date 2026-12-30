#include "window.h"
#include <windows.h>
#include <psapi.h>
namespace minevision {
QString root() {
    auto p = QCoreApplication::applicationDirPath();
    return QFileInfo::exists(p + "/resources") ? p : QDir(p).absoluteFilePath("../../..");
}
QString defaultPython() { return QDir::homePath() + "/anaconda3/envs/mvs-python/python.exe"; }
qint64 memory(bool peak) {
    PROCESS_MEMORY_COUNTERS m{};
    if (!GetProcessMemoryInfo(GetCurrentProcess(), &m, sizeof m))
        return -1;
    return (peak ? m.PeakWorkingSetSize : m.WorkingSetSize) / 1048576;
}
Console::Console() {
    auto w = new QWidget;
    auto h = new QHBoxLayout(w);
    h->setContentsMargins(3, 1, 3, 1);
    output->setReadOnly(true);
    output->setMaximumBlockCount(2000);
    h->addWidget(output, 1);
    auto tools = new QVBoxLayout;
    h->addLayout(tools);
    level->addItems({"全部", "INFO", "DEBUG", "WARNING", "ERROR"});
    tools->addWidget(level);
    search->setPlaceholderText("搜索日志");
    search->setMaximumWidth(115);
    tools->addWidget(search);
    auto filter = [this] {
        output->clear();
        for (auto &s : lines)
            if (s.contains(search->text(), Qt::CaseInsensitive) &&
                (!level->currentIndex() || s.contains("[" + level->currentText() + "]")))
                output->appendPlainText(s);
    };
    connect(level, &QComboBox::currentIndexChanged, this, filter);
    connect(search, &QLineEdit::textChanged, this, filter);
    auto button = [&](QString t, auto fn) {
        auto b = new QPushButton(t);
        tools->addWidget(b);
        connect(b, &QPushButton::clicked, this, fn);
    };
    button("清空显示", [this] {
        lines.clear();
        output->clear();
    });
    button("导出日志", [this] {
        auto path = QFileDialog::getSaveFileName(this, "导出日志", "output.log");
        if (path.isEmpty())
            return;
        QSaveFile f(path);
        auto b = output->toPlainText().toUtf8();
        if (!f.open(QFile::WriteOnly) || f.write(b) != b.size() || !f.commit())
            log("导出失败", "日志", "ERROR");
    });
    tools->setSpacing(1);
    tools->addStretch();
    addTab(w, "输出日志");
    jobs->setHeaderLabels({"任务", "提交", "用时 / s", "进度", "状态", "操作", "详情", "剩余 / s"});
    jobs->setColumnWidth(0, 240);
    jobs->setContextMenuPolicy(Qt::ActionsContextMenu);
    jobs->addAction("清除已结束任务", [this] {
        for (int i = jobs->topLevelItemCount() - 1; i >= 0; --i)
            if (!running.contains(jobs->topLevelItem(i)))
                delete jobs->takeTopLevelItem(i);
    });
    jobs->addAction("取消全部运行任务", [this] { stop(); });
    jobs->setToolTip("右键可清除已结束任务或取消全部运行任务");
    addTab(jobs, "任务中心");
    python->setReadOnly(true);
    addTab(python, "Python 控制台");
    addTab(new QWidget, "实验记录");
    setTabEnabled(3, false);
    setTabToolTip(3, "功能已预留，尚未实现");
    addTab(performance, "性能监控");
    pool.setMaxThreadCount(2);
}
void Console::log(QString text, QString module, QString severity) {
    auto line = QDateTime::currentDateTime().toString("[yyyy-MM-dd HH:mm:ss] ") + "[" + severity +
                "]  " + module + "   " + text;
    lines << line;
    if (lines.size() > 2000)
        lines.removeFirst();
    if ((!level->currentIndex() || severity == level->currentText()) &&
        line.contains(search->text(), Qt::CaseInsensitive))
        output->appendPlainText(line);
    auto dir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    QDir().mkpath(dir);
    QFile f(dir + "/studio.log");
    if (f.size() > 4000000) {
        QFile::remove(dir + "/studio.old.log");
        f.rename(dir + "/studio.old.log");
        f.setFileName(dir + "/studio.log");
    }
    if (f.open(QFile::Append))
        f.write((line + "\n").toUtf8());
}
void Console::stop() {
    for (auto j : running)
        j->cancel = true;
}
Console::~Console() {
    stop();
    pool.waitForDone();
}
void Console::start(QString name, Work job, std::function<QString()> work,
                    std::function<void(QString)> done) {
    auto row = new QTreeWidgetItem(
        jobs, {name, QTime::currentTime().toString(), "0", "—", "Pending", "", "", "—"});
    running[row] = job;
    auto cancel = new QPushButton("取消");
    jobs->setItemWidget(row, 5, cancel);
    connect(cancel, &QPushButton::clicked, this, [job] { job->cancel = true; });
    auto watcher = new QFutureWatcher<QString>(this);
    auto timer = new QTimer(watcher);
    QElapsedTimer clock;
    clock.start();
    connect(timer, &QTimer::timeout, this, [=] {
        row->setText(2, QString::number(clock.elapsed() / 1000., 'f', 1));
        const int value = job->progress.load();
        row->setText(3, value >= 0 && value <= 100 ? QString::number(value) + "%" : "—");
        row->setText(4, job->cancel ? "取消中" : value == -1 ? "Pending" : "Running");
        row->setText(7, value > 0 && value < 100
                            ? QString::number(clock.elapsed() * .001 * (100 - value) / value, 'f', 1)
                            : "—");
    });
    log("开始 " + name, "任务");
    timer->start(120);
    connect(watcher, &QFutureWatcher<QString>::finished, this, [=, this] {
        timer->stop();
        cancel->setEnabled(false);
        auto error = watcher->result();
        watcher->deleteLater();
        running.remove(row);
        if (job->cancel)
            error = "已取消";
        QString state = job->cancel ? "Cancelled" : error.isEmpty() ? "Completed" : "Failed";
        row->setText(4, state);
        row->setText(2, QString::number(clock.elapsed() / 1000., 'f', 2));
        row->setText(6, error);
        row->setToolTip(6, error);
        row->setText(7, "—");
        if (error.isEmpty())
            row->setText(3, "100%");
        log(name + "  " + state + "  " + QString::number(clock.elapsed()) + " ms  " + error, "任务",
            error.isEmpty() ? "INFO"
            : job->cancel   ? "WARNING"
                            : "ERROR");
        done(error);
    });
    job->progress = -1;
    watcher->setFuture(QtConcurrent::run(&pool, [job, work]() -> QString {
        try {
            if (job->cancel)
                return "取消";
            job->progress = -2; // Running, no determinate progress supplied yet.
            return work();
        } catch (QString &e) {
            return e;
        } catch (std::exception &e) {
            return QString::fromUtf8(e.what());
        } catch (...) {
            return "未知异常";
        }
    }));
}
void Console::demo(QString interpreter, int count, QString file, QJsonObject context) {
    setCurrentIndex(2);
    auto job = std::make_shared<Job>();
    auto script = root() + "/python/examples/demo_algorithm/";
    auto path =
        QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/runs/" + uid();
    auto say = [this](QString s) {
        QMetaObject::invokeMethod(this, [this, s] { python->appendPlainText(s); }, Qt::QueuedConnection);
    };
    start(
        "Python 接口测试", job,
        [=]() -> QString {
            QFile manifest(script + "manifest.json");
            if (!manifest.open(QFile::ReadOnly))
                return "未找到 manifest";
            auto m = QJsonDocument::fromJson(manifest.readAll()).object();
            if (m["id"] != "minevision.demo" || m["schemaVersion"] != 1 || m["entry"] != "main.py" ||
                m["runtime"] != "python")
                return "无效 manifest";
            if (!QDir().mkpath(path))
                return "结果目录不可用";
            QProcess p;
            p.setWorkingDirectory(path);
            p.start(interpreter, {"-I", "-B", "-X", "utf8", script + "main.py"});
            if (!p.waitForStarted())
                return p.errorString();
            p.write(
                QJsonDocument(QJsonObject{{"sample_size", count}, {"input", file}, {"context", context}})
                    .toJson(QJsonDocument::Compact) +
                "\n");
            p.closeWriteChannel();
            bool result = false;
            QElapsedTimer time;
            time.start();
            do {
                p.waitForReadyRead(50);
                while (p.canReadLine()) {
                    auto line = p.readLine().trimmed();
                    say(QString::fromUtf8(line));
                    auto event = QJsonDocument::fromJson(line).object();
                    if (event["type"] == "progress")
                        job->progress = event["value"].toInt();
                    if (event["type"] == "result" && event["path"] == "result.json")
                        result = true;
                }
                if (job->cancel || time.elapsed() > 30000) {
                    p.kill();
                    p.waitForFinished();
                    return "取消或超时";
                }
            } while (p.state() != QProcess::NotRunning);
            auto err = p.readAllStandardError();
            if (!err.isEmpty())
                say(QString::fromUtf8(err));
            if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0)
                return "Python 异常退出 " + QString::number(p.exitCode());
            QFile report(path + "/result.json");
            if (!result || QFileInfo(report).isSymLink() || !report.open(QFile::ReadOnly) ||
                report.size() > 65536)
                return "结果无效";
            auto b = report.readAll();
            if (!QJsonDocument::fromJson(b).isObject())
                return "JSON 损坏";
            say(QString::fromUtf8(b) + "\n" + report.fileName());
            return {};
        },
        [this](QString e) { python->appendPlainText(e.isEmpty() ? "接口测试完成" : e); });
}
} // namespace minevision
