#include "window.h"
namespace minevision {
void Window::spatialReference() {
    QDialog dlg(this);
    dlg.setWindowTitle("空间参考 · 工程水平坐标系");
    dlg.resize(940, 610);
    auto panel = new QVBoxLayout(&dlg);
    auto bar = new QHBoxLayout;
    auto category = new QComboBox;
    category->addItems(
        {"全部", "常用", "收藏", "最近使用", "地理", "投影", "地心", "垂直", "复合", "工程", "自定义"});
    auto search = new QLineEdit;
    search->setPlaceholderText("EPSG、名称、中央经线、带号，如 CGCS2000 114E 或 北京54");
    bar->addWidget(category);
    bar->addWidget(search, 1);
    panel->addLayout(bar);
    auto split = new QSplitter;
    auto entries = new QListWidget;
    entries->setUniformItemSizes(true);
    auto info = new QPlainTextEdit;
    info->setReadOnly(true);
    split->addWidget(entries);
    split->addWidget(info);
    split->setSizes({440, 480});
    panel->addWidget(split, 1);
    auto tools = new QHBoxLayout;
    panel->addLayout(tools);
    auto button = [&](QString name) {
        auto b = new QPushButton(name);
        tools->addWidget(b);
        return b;
    };
    auto star = button("收藏 / 取消");
    auto load = button("导入 WKT / PROJJSON");
    auto wkt = button("导出 WKT2");
    auto json = button("导出 PROJJSON");
    tools->addStretch();
    auto vertical = new QComboBox;
    vertical->addItems({"未知", "椭球高", "正常高", "正高", "地方高程", "相对高程"});
    vertical->setCurrentText(project.vertical);
    tools->addWidget(new QLabel("目标高程基准"));
    tools->addWidget(vertical);
    panel->addWidget(new QLabel("水平输入顺序为东、北或经度、纬度。目标高程基准只作记录，Z "
                                "保持原值，禁止直接用于绝对高程分析。"));
    auto state = new QLabel("正在打开离线 EPSG 数据库…");
    state->setWordWrap(true);
    panel->addWidget(state);
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    auto apply = buttons->addButton("指定工程坐标系", QDialogButtonBox::ActionRole);
    auto automatic = buttons->addButton("采用首个可靠空间参考", QDialogButtonBox::ActionRole);
    auto clear = buttons->addButton("暂不设置", QDialogButtonBox::ActionRole);
    panel->addWidget(buttons);
    auto fav = settings.value("crs/favorites").toStringList();
    auto recent = settings.value("crs/recent").toStringList();
    auto custom = settings.value("crs/custom").toStringList();
    QJsonObject answer;
    QProcess worker;
    int revision = 0;
    auto enable = [&](bool ok) {
        for (auto b : {star, wkt, json})
            b->setEnabled(ok);
        apply->setEnabled(ok && answer["horizontal"].toBool());
    };
    auto request = [&](QJsonObject message) {
        enable(false);
        message["revision"] = ++revision;
        worker.write(QJsonDocument(message).toJson(QJsonDocument::Compact) + "\n");
    };
    enable(false);
    const QStringList common{"EPSG:4326", "EPSG:3857", "EPSG:4490", "EPSG:4214", "EPSG:4610"};
    auto filterEntries = [&] {
        auto query = search->text().toLower();
        query.replace("北京54", "beijing 1954")
            .replace("西安80", "xian 1980")
            .replace("中国大地坐标系2000", "cgcs2000")
            .replace("高斯", "gauss")
            .replace("中央经线", "cm ")
            .replace("带号", "zone ")
            .replace("°", "")
            .replace("wgs84", "wgs 84")
            .replace("网络墨卡托", "pseudo-mercator");
        auto tokens = query.split(' ', Qt::SkipEmptyParts);
        auto kind = category->currentText();
        for (int i = 0; i < entries->count(); ++i) {
            auto row = entries->item(i);
            auto key = row->data(Qt::UserRole).toString();
            bool show = kind == "全部" || kind == row->data(Qt::UserRole + 1).toString() ||
                        (kind == "收藏" && fav.contains(key)) ||
                        (kind == "最近使用" && recent.contains(key)) ||
                        (kind == "常用" && common.contains(key));
            for (auto &t : tokens)
                show &= row->text().contains(t, Qt::CaseInsensitive) ||
                        (key == "EPSG:4490" && t == "cgcs2000");
            row->setHidden(!show);
        }
    };
    connect(search, &QLineEdit::textChanged, &dlg, filterEntries);
    connect(category, &QComboBox::currentTextChanged, &dlg, filterEntries);
    auto insert = [&](QString key, QString title, QString kind) {
        auto row = new QListWidgetItem((key.startsWith("EPSG:") ? key : kind) + "   " + title, entries);
        row->setData(Qt::UserRole, key);
        row->setData(Qt::UserRole + 1, kind);
        row->setToolTip(row->text());
        return row;
    };
    connect(entries, &QListWidget::currentItemChanged, &dlg, [&](QListWidgetItem *row) {
        if (row)
            request({{"key", row->data(Qt::UserRole).toString()}});
    });
    connect(&worker, &QProcess::readyReadStandardOutput, &dlg, [&] {
        while (worker.canReadLine()) {
            auto r = QJsonDocument::fromJson(worker.readLine()).object();
            if (r["revision"].toInt() != revision)
                continue;
            if (r.contains("error")) {
                info->setPlainText(r["error"].toString());
                continue;
            }
            if (r.contains("entries")) {
                QListWidgetItem *currentRow = nullptr;
                for (auto value : r["entries"].toArray()) {
                    auto a = value.toArray();
                    auto key = a[0].toString();
                    auto row = insert(key, a[1].toString(), a[2].toString());
                    if (key == (project.crs.isEmpty() ? "EPSG:4326" : project.crs))
                        currentRow = row;
                }
                for (auto key : custom) {
                    auto row = insert(key, key.left(64), key.startsWith("ENGCRS") ? "工程" : "自定义");
                    if (key == project.crs)
                        currentRow = row;
                }
                state->setText(QString("PROJ %1  ·  %2 条定义  ·  当前工程 %3")
                                   .arg(r["version"].toString())
                                   .arg(entries->count())
                                   .arg(project.crs.isEmpty() ? "未指定" : project.crs.left(60)));
                filterEntries();
                entries->setCurrentItem(currentRow);
            } else {
                answer = r;
                info->setPlainText(r["summary"].toString() + "\n\nWKT2\n" + r["wkt"].toString());
                auto key = r["key"].toString();
                if (!key.startsWith("EPSG:") && !custom.contains(key)) {
                    custom.prepend(key);
                    settings.setValue("crs/custom", custom.mid(0, 30));
                    auto row =
                        insert(key, r["title"].toString(), key.startsWith("ENGCRS") ? "工程" : "自定义");
                    QSignalBlocker guard(entries);
                    entries->setCurrentItem(row);
                }
                star->setText(fav.contains(key) ? "取消收藏" : "收藏");
                enable(true);
            }
        }
    });
    connect(star, &QPushButton::clicked, &dlg, [&] {
        auto key = answer["key"].toString();
        if (!fav.removeAll(key))
            fav << key;
        settings.setValue("crs/favorites", fav);
        star->setText(fav.contains(key) ? "取消收藏" : "收藏");
        filterEntries();
    });
    connect(load, &QPushButton::clicked, &dlg, [&] {
        QFile f(QFileDialog::getOpenFileName(&dlg, "读取空间定义", {},
                                             "定义 (*.wkt *.prj *.json *.projjson)"));
        if (f.fileName().isEmpty())
            return;
        if (!f.open(QFile::ReadOnly) || f.size() > 262144) {
            state->setText("文件不可读或超过 256 KiB");
            return;
        }
        request({{"key", QString::fromUtf8(f.readAll()).trimmed()}});
    });
    for (auto b : {wkt, json})
        connect(b, &QPushButton::clicked, &dlg, [&, b] {
            QSaveFile f(
                QFileDialog::getSaveFileName(&dlg, "导出定义", b == wkt ? "crs.wkt" : "crs.json"));
            if (f.fileName().isEmpty())
                return;
            auto bytes = answer[b == wkt ? "wkt" : "projjson"].toString().toUtf8();
            if (!f.open(QFile::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit())
                state->setText("无法写入定义文件");
        });
    auto commit = [&](QString key, bool automaticMode = false) {
        if (!pending.empty()) {
            state->setText("请等待数据加载完成");
            return;
        }
        for (auto d : project.data)
            if (!d->points.empty() && d->path != "sample:mine" && d->crs != key) {
                state->setText("已有场景使用不同坐标，请在空工程中先设目标再导入。");
                return;
            }
        if (!key.isEmpty()) {
            recent.removeAll(key);
            recent.prepend(key);
            settings.setValue("crs/recent", recent.mid(0, 15));
        }
        project.crs = key;
        project.autoCrs = automaticMode;
        project.vertical = vertical->currentText();
        updateTitle();
        inspect();
        dlg.accept();
    };
    connect(apply, &QPushButton::clicked, &dlg, [&] { commit(answer["key"].toString()); });
    connect(clear, &QPushButton::clicked, &dlg, [&] { commit({}); });
    connect(automatic, &QPushButton::clicked, &dlg, [&] { commit({}, true); });
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    connect(&worker, &QProcess::errorOccurred, &dlg,
            [&] { state->setText("空间参考服务失败，请检查 Python 设置和 pyproj 安装。"); });
    connect(&worker, &QProcess::readyReadStandardError, &dlg, [&] {
        state->setText("空间参考服务诊断  " +
                       QString::fromUtf8(worker.readAllStandardError()).right(250));
    });
    worker.start(settings.value("python", defaultPython()).toString(),
                 {"-I", "-B", "-X", "utf8", root() + "/python/crs.py"});
    request({{"list", true}});
    dlg.exec();
    worker.disconnect(&dlg);
    worker.kill();
    worker.waitForFinished(1000);
}
} // namespace minevision
