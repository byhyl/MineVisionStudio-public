#include "window.h"
namespace minevision {
static const QStringList extensions =
    QString("jpg jpeg png bmp tif tiff las laz xyz pts pcd ply img asc vrt shp geojson kml gpkg csv txt "
            "obj stl pos xlsx dxf glb osgb dng")
        .split(' ');
void Window::wizard(QStringList paths, QString parent, QString type) {
    if (parent.isEmpty() && tree->currentItem())
        parent = tree->currentItem()->data(0, Qt::UserRole + 1).toString();
    if (testing && paths.isEmpty() && property("testFiles").isValid()) {
        paths = property("testFiles").toStringList();
        setProperty("testFiles", QVariant());
        if (paths.empty())
            return;
    }
    if (paths.isEmpty()) {
        QStringList patterns;
        for (auto e : extensions)
            patterns << "*." + e;
        paths = QFileDialog::getOpenFileNames(
            this, "选择源数据 · " + type, {},
            "全部支持格式 (" + patterns.join(' ') +
                ");;点云 (*.las *.laz *.xyz *.pts *.pcd *.ply);;栅格 / 影像 (*.tif *.tiff *.img *.asc "
                "*.vrt *.png *.bmp *.jpg *.jpeg *.dng);;OSGB 目录索引 (*.osgb);;矢量 (*.geojson *.shp "
                "*.gpkg *.kml *.dxf);;三维模型 "
                "(*.obj *.stl *.ply *.glb);;测量表 (*.txt *.csv *.pos *.xlsx)");
        if (paths.empty())
            return;
    }
    if (std::any_of(paths.begin(), paths.end(), [](auto p) { return QFileInfo(p).isDir(); })) {
        auto result = std::make_shared<QStringList>();
        auto job = std::make_shared<Job>();
        int generation = epoch;
        const bool hidden = settings.value("scanHidden", false).toBool();
        const bool recursive = settings.value("scanRecursive", true).toBool();
        console->start(
            "递归扫描", job,
            [=]() -> QString {
                QSet<QString> seen;
                auto dirs = paths;
                while (!dirs.isEmpty()) {
                    auto p = dirs.takeLast();
                    QFileInfo info(p);
                    if (info.isSymLink() || info.isJunction() || !info.exists())
                        continue;
                    auto key = info.canonicalFilePath().toCaseFolded();
                    if (key.isEmpty() || seen.contains(key))
                        continue;
                    seen.insert(key);
                    if (QFileInfo(p).isFile()) {
                        result->append(p);
                        continue;
                    }
                    auto flags = QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks;
                    if (hidden)
                        flags |= QDir::Hidden;
                    QDirIterator it(p, flags);
                    while (it.hasNext()) {
                        if (job->cancel)
                            return "已取消";
                        auto path = it.next();
                        auto f = it.fileInfo();
                        if (f.isJunction() || f.fileName().startsWith("~"))
                            continue;
                        if (f.isDir()) {
                            if (recursive &&
                                !QStringList{"cache", "mvs-v2", "__pycache__", "temp", ".git"}.contains(
                                    f.fileName().toLower()))
                                dirs << path;
                            continue;
                        }
                        if (extensions.contains(f.suffix().toLower()))
                            result->append(path);
                    }
                }
                result->removeDuplicates();
                result->sort(Qt::CaseInsensitive);
                return result->empty() ? "无可读文件" : "";
            },
            [=, this](QString err) {
                if (generation == epoch && err.isEmpty())
                    wizard(*result, parent, type);
            });
        return;
    }
    QDialog dlg(this);
    dlg.setWindowTitle("多源数据导入中心   /   引用原始文件");
    dlg.resize(1060, 670);
    QVBoxLayout box(&dlg);
    auto bar = new QHBoxLayout;
    box.addLayout(bar);
    auto business = new QComboBox;
    business->addItem("逐项识别");
    business->addItems(types());
    for (auto &f : project.folders)
        if (!f.role.isEmpty() && business->findText(f.role) < 0)
            business->addItem(f.role);
    auto dest = new QComboBox;
    dest->addItem("按业务类型归档", "");
    for (auto &f : project.folders) {
        QString path = f.name;
        for (auto par = project.folder(f.parent); par; par = project.folder(par->parent))
            path = par->name + " / " + path;
        dest->addItem(path, f.id);
    }
    dest->setCurrentIndex(qMax(0, dest->findData(parent)));
    auto crs = new QLineEdit;
    crs->setPlaceholderText("留空读取源 CRS，指定不重投影");
    bar->addWidget(new QLabel("批量业务"));
    bar->addWidget(business);
    bar->addWidget(new QLabel("目标目录"));
    bar->addWidget(dest);
    bar->addWidget(crs, 1);
    auto strategy = new QHBoxLayout;
    box.addLayout(strategy);
    auto grouping = new QComboBox;
    grouping->addItems({"JPEG / DNG 合为航测任务", "含 TIFF 合为航测任务", "影像逐文件导入",
                        "按目录建航测任务", "按文件修改日期建任务"});
    auto clouds = new QCheckBox("LAS / LAZ 合为一层");
    auto mosaic = new QCheckBox("GeoTIFF 虚拟镶嵌");
    auto all = new QPushButton("全部勾选"), none = new QPushButton("全部取消");
    for (QWidget *w : QList<QWidget *>{grouping, clouds, mosaic, all, none})
        strategy->addWidget(w);
    connect(mosaic, &QCheckBox::toggled, &dlg, [=](bool on) {
        if (on && grouping->currentIndex() == 1)
            grouping->setCurrentIndex(0);
    });
    connect(grouping, &QComboBox::currentIndexChanged, &dlg, [=](int i) {
        if (i == 1)
            mosaic->setChecked(false);
    });
    auto rows = new QTableWidget(0, 5);
    rows->setHorizontalHeaderLabels(
        {"源文件 · 勾选导入", "格式", "业务类型（双击修改）", "大小 / 状态", "完整性初检"});
    rows->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    rows->setColumnWidth(1, 76);
    rows->setColumnWidth(2, 180);
    rows->setColumnWidth(3, 152);
    rows->setColumnWidth(4, 180);
    rows->setSelectionBehavior(QAbstractItemView::SelectRows);
    box.addWidget(rows, 1);
    QSet<QString> seen;
    for (auto d : project.data) {
        seen.insert(d->path.toLower());
        for (auto v : d->options.value("members").toArray())
            seen.insert(
                QDir::cleanPath(QFileInfo(d->path).dir().absoluteFilePath(v.toString())).toLower());
    }
    QMap<QString, QStringList> osgb;
    for (auto p : paths)
        if (p.endsWith(".osgb", Qt::CaseInsensitive)) {
            QDir dir = QFileInfo(p).absoluteDir();
            auto base = dir.absolutePath();
            for (int j = 0; j < 5; ++j) {
                if (dir.exists("metadata.xml")) {
                    base = dir.absolutePath();
                    break;
                }
                if (dir.dirName().compare("Data", Qt::CaseInsensitive) == 0) {
                    base = dir.absolutePath();
                    break;
                }
                if (!dir.cdUp())
                    break;
            }
            osgb[base] << QFileInfo(p).absoluteFilePath();
        }
    bool generic = type.isEmpty() || type == "原始数据" || type == "栅格数据" || type == "AI 数据" ||
                   type == "三维模型";
    for (auto path : paths) {
        QFileInfo info(path);
        auto ext = info.suffix().toLower();
        QStringList parts;
        bool texture = false;
        for (auto it = osgb.cbegin(); it != osgb.cend(); ++it) {
            if (ext == "osgb" && it.value().first() == info.absoluteFilePath())
                parts = it.value();
            if (QStringList{"jpg", "jpeg", "png", "bmp"}.contains(ext) &&
                info.absoluteFilePath().startsWith(it.key() + "/", Qt::CaseInsensitive))
                texture = true;
        }
        if (texture || (ext == "osgb" && parts.isEmpty()))
            continue;
        if (!extensions.contains(ext)) {
            console->log("不支持或属于附属文件 " + info.fileName(), "导入", "WARNING");
            continue;
        }
        auto file = new QTableWidgetItem(
            parts.isEmpty() ? info.fileName()
                            : QString("OSGB · %1 个节点（仅目录索引）").arg(parts.size()));
        file->setData(Qt::UserRole, parts);
        file->setToolTip(info.absoluteFilePath());
        bool duplicate = seen.contains(info.absoluteFilePath().toLower());
        QString health = "待解析";
        qint64 bytes = info.size();
        if (!parts.isEmpty()) {
            bytes = 0;
            for (auto &p : parts)
                bytes += QFileInfo(p).size();
            health = "未解码场景";
        }
        if (ext == "shp") {
            QStringList missing;
            for (QString s : {"shx", "dbf", "prj", "cpg"}) {
                QFileInfo part(info.dir(), info.completeBaseName() + "." + s);
                if (!part.exists())
                    missing << s;
                else
                    bytes += part.size();
            }
            health = missing.isEmpty() ? "附属文件齐全" : "缺 " + missing.join(",");
        }
        if (!info.isReadable() || info.size() <= 0)
            health = "不可读或空文件";
        file->setCheckState(duplicate || !info.isReadable() || info.size() <= 0 ? Qt::Unchecked
                                                                                : Qt::Checked);
        seen.insert(info.absoluteFilePath().toLower());
        int row = rows->rowCount();
        rows->insertRow(row);
        rows->setItem(row, 0, file);
        rows->setItem(row, 1, new QTableWidgetItem(ext.toUpper()));
        auto guess = generic ? infer(path) : type;
        if (ext == "osgb")
            guess = "实景三维模型";
        if (ext == "dng")
            guess = "无人机影像";
        if (ext == "ply" && generic) {
            QFile f(path);
            if (f.open(QFile::ReadOnly) && f.read(4096).contains("element face "))
                guess = "三角网格";
        }
        rows->setItem(row, 2, new QTableWidgetItem(guess));
        rows->setItem(row, 3,
                      new QTableWidgetItem(duplicate ? "已有引用" : QLocale().formattedDataSize(bytes)));
        file->setData(Qt::UserRole + 1, bytes);
        rows->setItem(row, 4, new QTableWidgetItem(health));
        for (int c = 0; c < 5; c++)
            rows->item(row, c)->setFlags(rows->item(row, c)->flags() & ~Qt::ItemIsEditable);
    }
    if (!rows->rowCount())
        return;
    auto summary = new QLabel;
    box.addWidget(summary);
    auto tally = [=] {
        qint64 bytes = 0;
        int count = 0;
        for (int i = 0; i < rows->rowCount(); ++i) {
            auto f = rows->item(i, 0);
            if (f->checkState() == Qt::Checked) {
                bytes += f->data(Qt::UserRole + 1).toLongLong();
                count += qMax(1, int(f->data(Qt::UserRole).toStringList().size()));
            }
        }
        summary->setText(
            QString("已选 %1 个主文件 · %2（含已识别 SHP 附件） · CRS 与高程基准在后台读取后核验")
                .arg(count)
                .arg(QLocale().formattedDataSize(bytes)));
    };
    tally();
    connect(rows, &QTableWidget::itemChanged, &dlg, tally);
    for (auto b : {all, none})
        connect(b, &QPushButton::clicked, &dlg, [=] {
            QSignalBlocker block(rows);
            for (int i = 0; i < rows->rowCount(); ++i)
                rows->item(i, 0)->setCheckState(b == all ? Qt::Checked : Qt::Unchecked);
            tally();
        });
    connect(business, &QComboBox::activated, &dlg, [&](int index) {
        for (int i = 0; i < rows->rowCount(); i++)
            if (rows->item(i, 0)->checkState() == Qt::Checked)
                rows->item(i, 2)->setText(index ? business->currentText()
                                                : infer(rows->item(i, 0)->toolTip()));
    });
    connect(rows, &QTableWidget::cellDoubleClicked, &dlg, [&](int row, int col) {
        if (col == 2) {
            auto t = QInputDialog::getItem(&dlg, "业务类型", "用途", types(), 0, false);
            if (!t.isEmpty())
                rows->item(row, 2)->setText(t);
        }
    });
    auto preview = new QPlainTextEdit;
    preview->setReadOnly(true);
    preview->setMaximumHeight(106);
    box.addWidget(preview);
    auto form = new QFormLayout;
    box.addLayout(form);
    auto mapping = new QHBoxLayout;
    auto encoding = new QComboBox;
    encoding->addItems({"utf-8-sig", "gb18030", "utf-16"});
    auto sep = new QComboBox;
    sep->addItems({"自动", ",", "空白", "Tab", ";"});
    auto skip = new QSpinBox;
    skip->setRange(0, 999);
    skip->setPrefix("跳过行 ");
    auto fields = new QLineEdit;
    fields->setPlaceholderText("列号从 1 开始 · X,Y,Z,R,G,B,强度,分类（例 2,3,4）");
    for (QWidget *w : QList<QWidget *>{encoding, sep, skip, fields})
        mapping->addWidget(w);
    form->addRow("文本字段", mapping);
    auto bands = new QLineEdit;
    bands->setPlaceholderText("可选，输入单波段序号或 R,G,B 波段号，如 3,2,1");
    form->addRow("栅格波段", bands);
    auto subLayer = new QComboBox;
    subLayer->setEditable(true);
    subLayer->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    QHash<QString, QString> chosen;
    auto updateChoices = [&] {
        QSignalBlocker guard(subLayer);
        subLayer->clear();
        int row = rows->currentRow();
        if (row < 0)
            return;
        auto file = rows->item(row, 0);
        subLayer->setEnabled(rows->item(row, 1)->text() == "GPKG");
        subLayer->addItems(file->data(Qt::UserRole + 2).toStringList());
        if (chosen.contains(file->toolTip()))
            subLayer->setEditText(chosen[file->toolTip()]);
    };
    connect(subLayer, &QComboBox::currentTextChanged, &dlg, [&](QString selected) {
        int i = rows->currentRow();
        if (i >= 0)
            chosen[rows->item(i, 0)->toolTip()] = selected.trimmed();
    });
    connect(rows, &QTableWidget::currentCellChanged, &dlg, updateChoices);
    subLayer->lineEdit()->setPlaceholderText("可选 · 输入 GeoPackage 子图层原名");
    auto vectorOptions = new QHBoxLayout;
    auto vectorEncoding = new QComboBox;
    vectorEncoding->addItems({"自动", "UTF-8", "GBK", "GB18030"});
    vectorOptions->addWidget(subLayer, 1);
    vectorOptions->addWidget(new QLabel("SHP 编码"));
    vectorOptions->addWidget(vectorEncoding);
    form->addRow("GPKG 图层", vectorOptions);
    auto cache = new QCheckBox("启用磁盘预览缓存及大型 LAS / LAZ 后台索引");
    cache->setChecked(true);
    form->addRow("读取策略", cache);
    auto show = [&] {
        int i = rows->currentRow();
        if (i < 0)
            return;
        QFile f(rows->item(i, 0)->toolTip());
        if (!f.open(QFile::ReadOnly)) {
            preview->setPlainText(f.errorString());
            return;
        }
        auto b = f.read(1536);
        bool text =
            QStringList{"csv", "txt", "xyz", "pts", "pos", "asc", "kml", "geojson", "obj"}.contains(
                QFileInfo(f).suffix().toLower());
        auto decoder = QStringDecoder(encoding->currentText() == "utf-8-sig"
                                          ? "UTF-8"
                                          : encoding->currentText().toLatin1().constData());
        preview->setPlainText(f.fileName() + "\n" +
                              (text ? QString(decoder.decode(b))
                                    : "文件头   " + QString::fromLatin1(b.left(64).toHex(' ')) +
                                          "\n解析后在属性面板查看实际驱动与字段"));
    };
    connect(rows, &QTableWidget::currentCellChanged, &dlg, show);
    connect(encoding, &QComboBox::currentTextChanged, &dlg, show);
    rows->setCurrentCell(0, 0);
    box.addWidget(new QLabel(
        QString("%1 项   ·   “其他栅格”不推断为 DOM 或 DEM。文本无 XYZ 表头时请填写列号。仅添加引用。")
            .arg(rows->rowCount())));
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText("开始导入");
    box.addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    QProcess probe;
    QJsonArray pathsToCheck;
    for (int i = 0; i < rows->rowCount(); ++i)
        pathsToCheck.append(rows->item(i, 0)->toolTip());
    connect(&probe, &QProcess::readyReadStandardOutput, &dlg, [&] {
        QSignalBlocker guard(rows);
        while (probe.canReadLine()) {
            auto result = QJsonDocument::fromJson(probe.readLine()).object();
            int row = result["row"].toInt(-1);
            if (row < 0 || row >= rows->rowCount())
                continue;
            auto status = rows->item(row, 4);
            auto info = result["summary"].toString(result["error"].toString());
            QStringList bounds;
            for (auto x : result["bounds"].toArray())
                bounds << QString::number(x.toDouble(), 'g', 14);
            auto detail = info + " · " + result["crs"].toString();
            status->setToolTip(detail + "\n范围 " + bounds.join(", ") + "\n高程基准未核验");
            if (status->text() == "待解析")
                status->setText(detail);
            if (result.contains("error"))
                status->setForeground(QColor("#f99c54"));
            if (!result["layers"].toArray().isEmpty()) {
                rows->item(row, 0)->setData(Qt::UserRole + 2,
                                            result["layers"].toVariant().toStringList());
                if (row == rows->currentRow())
                    updateChoices();
            }
        }
    });
    connect(&probe, &QProcess::errorOccurred, &dlg,
            [&] { summary->setText("无法预查，请检查 Python 环境。仍可提交导入"); });
    probe.start(settings.value("python", defaultPython()).toString(),
                {"-I", "-B", "-X", "utf8", root() + "/python/datasets.py"});
    probe.write(QJsonDocument(pathsToCheck).toJson(QJsonDocument::Compact));
    probe.closeWriteChannel();
    int decision = dlg.exec();
    probe.disconnect(&dlg);
    probe.kill();
    probe.waitForFinished(1500);
    if (!decision)
        return;
    QJsonObject opts{{"columns", fields->text()},
                     {"encoding", encoding->currentText()},
                     {"sep", sep->currentIndex() ? sep->currentText() : ""},
                     {"skip", skip->value()},
                     {"crs", crs->text().trimmed()},
                     {"cache", cache->isChecked()}};
    QJsonArray list;
    for (auto b : bands->text().split(',', Qt::SkipEmptyParts))
        list.append(b.toInt());
    if (!list.empty())
        opts["bands"] = list;

    if (vectorEncoding->currentIndex())
        opts["vectorEncoding"] = vectorEncoding->currentText();
    auto recent = settings.value("recentImports").toStringList();
    struct Batch {
        QString mode, role;
        QStringList files;
    };
    QMap<QString, Batch> groups;
    QSet<QString> added;
    for (int i = 0; i < rows->rowCount(); i++)
        if (rows->item(i, 0)->checkState() == Qt::Checked) {
            auto file = rows->item(i, 0);
            QString path = file->toolTip(), role = rows->item(i, 2)->text();
            auto ext = rows->item(i, 1)->text().toLower();
            if (added.contains(path.toLower()))
                continue;
            added.insert(path.toLower());
            bool tif = ext == "tif" || ext == "tiff";
            int mode = grouping->currentIndex();
            QString kind, key;
            if (ext == "osgb") {
                kind = "osgb";
                key = path;
            } else if (tif && mosaic->isChecked())
                kind = "mosaic";
            else if ((ext == "las" || ext == "laz") && clouds->isChecked())
                kind = "cloud";
            else if (ext == "dng" ||
                     (mode != 2 && (ext == "jpg" || ext == "jpeg" || (mode == 1 && tif)))) {
                kind = "photos";
                if (mode == 3)
                    key = QFileInfo(path).absolutePath();
                if (mode == 4)
                    key = QFileInfo(path).lastModified().date().toString(Qt::ISODate);
            } else
                key = path;
            auto &batch = groups[kind + "/" + key];
            batch.mode = kind;
            batch.role = role;
            if (kind == "osgb")
                batch.files = file->data(Qt::UserRole).toStringList();
            else
                batch.files << path;
        }
    for (auto &batch : groups) {
        auto first = batch.files.first();
        auto options = opts;
        if (first.endsWith(".gpkg", Qt::CaseInsensitive) && !chosen.value(first).isEmpty())
            options["subLayer"] = chosen.value(first);
        bool single = batch.files.size() == 1;
        if (!batch.mode.isEmpty() &&
            (!single || batch.mode == "osgb" || first.endsWith(".dng", Qt::CaseInsensitive))) {
            QDir home = QFileInfo(first).dir();
            QJsonArray names;
            for (auto path : batch.files)
                names.append(home.relativeFilePath(path));
            options["members"] = names;
            options["dataset"] = batch.mode;
            if (batch.mode == "photos" || batch.mode == "osgb")
                options.remove("crs");
            if (batch.mode == "photos")
                batch.role = "无人机影像";
        }
        importFile(first, {}, dest->currentData().toString(), batch.role, options);
        recent.removeAll(first);
        recent.prepend(first);
        recent = recent.mid(0, 12);
    }
    if (!testing)
        settings.setValue("recentImports", recent);
    console->log(QString("提交 %1 项，主文件 %2 个").arg(groups.size()).arg(added.size()), "导入");
}
} // namespace minevision
