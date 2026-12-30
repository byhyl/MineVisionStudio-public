#include "window.h"
namespace minevision {
namespace {
// Decode only the selected thumbnail. The original opens via the normal bounded raster adapter.
QImage thumbnail(QString path) {
    QImageReader input(path);
    auto size = input.size();
    if (!size.isValid() || qint64(size.width()) * size.height() > 250000000)
        return {};
    input.setScaledSize(size.scaled(440, 270, Qt::KeepAspectRatio));
    input.setAutoTransform(true);
    return input.read();
}
} // namespace
void Window::browseDataset(Source d) {
    QString name = "dataset-" + d->id;
    if (auto old = findChild<QDialog *>(name)) {
        old->raise();
        old->activateWindow();
        return;
    }
    auto dlg = new QDialog(this);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setObjectName(name);
    dlg->setWindowTitle("数据集 · " + d->name);
    dlg->resize(990, 625);
    auto watch = new QTimer(dlg);
    connect(watch, &QTimer::timeout, dlg, [=, this] {
        if (project.data.value(d->id) != d)
            dlg->close();
    });
    watch->start(300);
    auto layout = new QVBoxLayout(dlg);
    auto files = d->options.value("members").toArray();
    auto home = QFileInfo(d->path).dir();
    if (d->meta.value("dataset") == "osgb") {
        auto m = d->meta;
        layout->addWidget(new QLabel(
            QString("OSGB 目录索引 · %1 节点 · %2 目录 · %3\nSRS  %4\nSRSOrigin  "
                    "%5\n以下根节点由名称匹配，仅供核查。未接入 OSG 解码器，未验证 PagedLOD 与纹理。")
                .arg(files.size())
                .arg(m["tiles"].toInt())
                .arg(QLocale().formattedDataSize(d->bytes))
                .arg(m["SRS"].toString("未知"), m["SRSOrigin"].toString("未知"))));
        auto list = new QListWidget;
        layout->addWidget(list);
        QSet<QString> roots;
        for (auto v : m["roots"].toArray())
            roots.insert(v.toString());
        for (auto v : files) {
            auto s = v.toString();
            list->addItem((roots.contains(QFileInfo(s).fileName()) ? "候选根 · " : "节点 · ") + s);
        }
        dlg->show();
        return;
    }
    auto photos = d->meta.value("photos").toArray();
    if (photos.isEmpty() || photos.size() != files.size()) {
        dlg->deleteLater();
        status->setText("相册索引无效，请重新加载");
        return;
    }
    auto search = new QLineEdit;
    search->setPlaceholderText("筛选文件名、拍摄时间、相机型号");
    layout->addWidget(search);
    auto split = new QSplitter;
    layout->addWidget(split, 1);
    auto table = new QTreeWidget;
    table->setHeaderLabels({"航片", "拍摄时间", "相机", "定位"});
    table->setColumnWidth(0, 165);
    table->setColumnWidth(1, 145);
    table->setRootIsDecorated(false);
    split->addWidget(table);
    auto right = new QWidget;
    auto column = new QVBoxLayout(right);
    auto image = new QLabel;
    image->setMinimumSize(300, 140);
    image->setAlignment(Qt::AlignCenter);
    column->addWidget(image, 2);
    auto original = new QPushButton("打开原始影像");
    original->setToolTip("按需读取原始像素，不创建新的工程图层");
    column->addWidget(original);
    auto properties = new QPlainTextEdit;
    properties->setReadOnly(true);
    column->addWidget(properties, 1);
    auto scene = new QGraphicsScene(dlg);
    auto map = new QGraphicsView(scene);
    map->setRenderHint(QPainter::Antialiasing);
    map->setBackgroundBrush(QColor("#16232d"));
    column->addWidget(map, 2);
    column->addWidget(new QLabel("相机位置 · 经度向右、纬度向上 · 非影像覆盖范围"));
    split->addWidget(right);
    split->setSizes({535, 425});
    QList<QTreeWidgetItem *> rows;
    QList<QGraphicsEllipseItem *> markers;
    QMap<QString, int> ordered;
    QSet<QString> duplicateTime;
    QRectF range;
    bool first = true;
    for (int i = 0; i < photos.size(); ++i) {
        auto info = photos[i].toObject();
        auto path = files[i].toString();
        bool gps = info.value("经度").isDouble() && info.value("纬度").isDouble();
        auto time = info.value("时间").toString();
        auto row =
            new QTreeWidgetItem(table, {QFileInfo(path).fileName(), time, info.value("机型").toString(),
                                        info.contains("错误") ? "异常"
                                        : gps                 ? "GPS"
                                                              : "缺失 GPS"});
        row->setToolTip(0, path);
        row->setData(0, Qt::UserRole, i);
        rows << row;
        QGraphicsEllipseItem *marker = nullptr;
        if (gps) {
            QPointF pos(info.value("经度").toDouble(), -info.value("纬度").toDouble());
            if (first) {
                range = QRectF(pos, QSizeF(0, 0));
                first = false;
            }
            range.setCoords(qMin(range.left(), pos.x()), qMin(range.top(), pos.y()),
                            qMax(range.right(), pos.x()), qMax(range.bottom(), pos.y()));
            marker = scene->addEllipse(-4, -4, 8, 8, QPen(Qt::white), QColor("#00bfa5"));
            marker->setFlag(QGraphicsItem::ItemIgnoresTransformations);
            marker->setFlag(QGraphicsItem::ItemIsSelectable);
            marker->setPos(pos);
            marker->setData(0, i);
            marker->setToolTip(path);
            if (!time.isEmpty()) {
                if (ordered.contains(time))
                    duplicateTime.insert(time);
                ordered[time] = i;
            }
        }
        markers << marker;
    }
    if (first)
        scene->addText("没有有效 GPS")->setDefaultTextColor(Qt::white);
    else {
        auto pad = qMax(1e-7, qMax(range.width(), range.height()) * .08);
        scene->setSceneRect(range.adjusted(-pad, -pad, pad, pad));
        QTimer::singleShot(0, dlg, [=] { map->fitInView(scene->sceneRect(), Qt::KeepAspectRatio); });
        int prev = -1;
        for (auto it = ordered.cbegin(); it != ordered.cend(); ++it) {
            if (duplicateTime.contains(it.key())) {
                prev = -1;
                continue;
            }
            if (prev >= 0)
                scene
                    ->addLine(QLineF(markers[prev]->pos(), markers[it.value()]->pos()),
                              QPen(QColor("#598da9"), 0))
                    ->setZValue(-1);
            prev = it.value();
        }
    }
    layout->addWidget(new QLabel(
        QString(
            "%1 张 · 无有效 GPS %2 张 · 异常 %3 张 · 只连接拍摄时间明确且唯一的位置，连线仅示意采样顺序")
            .arg(files.size())
            .arg(d->meta.value("missingGPS").toInt())
            .arg(d->meta.value("errors").toInt())));
    connect(search, &QLineEdit::textChanged, dlg, [=](QString text) {
        for (auto row : rows)
            row->setHidden(!(row->text(0) + " " + row->text(1) + " " + row->text(2))
                                .contains(text, Qt::CaseInsensitive));
    });
    connect(scene, &QGraphicsScene::selectionChanged, dlg, [=] {
        auto selected = scene->selectedItems();
        if (selected.isEmpty())
            return;
        search->clear();
        auto row = rows[selected.first()->data(0).toInt()];
        table->setCurrentItem(row);
        table->scrollToItem(row);
    });
    auto delay = new QTimer(dlg);
    delay->setSingleShot(true);
    connect(table, &QTreeWidget::currentItemChanged, dlg, [=](QTreeWidgetItem *row, QTreeWidgetItem *) {
        if (!row)
            return;
        int i = row->data(0, Qt::UserRole).toInt();
        QSignalBlocker block(scene);
        scene->clearSelection();
        if (markers[i])
            markers[i]->setSelected(true);
        auto info = photos[i].toObject();
        QStringList text{files[i].toString()};
        for (auto it = info.begin(); it != info.end(); ++it)
            if (!it.value().toVariant().toString().isEmpty())
                text << it.key() + "  " + it.value().toVariant().toString();
        properties->setPlainText(text.join("\n"));
        auto path = files[i].toString();
        original->setEnabled(!info.contains("错误") && !path.endsWith(".dng", Qt::CaseInsensitive));
        image->setText("读取缩略图…");
        delay->start(100);
    });
    connect(delay, &QTimer::timeout, dlg, [=, this] {
        auto row = table->currentItem();
        if (!row)
            return;
        auto file = home.absoluteFilePath(files[row->data(0, Qt::UserRole).toInt()].toString());
        auto task = new QFutureWatcher<QImage>(dlg);
        connect(task, &QFutureWatcher<QImage>::finished, dlg, [=] {
            task->deleteLater();
            if (table->currentItem() != row)
                return;
            auto pix = task->result();
            if (pix.isNull())
                image->setText("缩略图不可用");
            else
                image->setPixmap(QPixmap::fromImage(
                    pix.scaled(image->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation)));
        });
        task->setFuture(QtConcurrent::run(&console->pool, thumbnail, file));
    });
    connect(original, &QPushButton::clicked, dlg, [=, this] {
        auto row = table->currentItem();
        if (!row)
            return;
        auto path = home.absoluteFilePath(files[row->data(0, Qt::UserRole).toInt()].toString());
        auto job = std::make_shared<Job>();
        job->root = root();
        job->python = settings.value("python", defaultPython()).toString();
        job->cache = settings.value("cache").toString();
        auto result = std::make_shared<Source>();
        QPointer<QDialog> guard = dlg;
        console->start(
            "航片原始分辨率", job,
            [=] {
                *result = load(path, job);
                return QString();
            },
            [=, this](QString error) {
                if (!guard || project.data.value(d->id) != d)
                    return;
                if (!error.isEmpty()) {
                    properties->appendPlainText(error);
                    return;
                }
                auto viewer = new QDialog(guard);
                viewer->setAttribute(Qt::WA_DeleteOnClose);
                viewer->setWindowTitle(QFileInfo(path).fileName());
                viewer->resize(980, 720);
                auto box = new QVBoxLayout(viewer);
                auto v = new RasterView(*result, {});
                auto tools = new QHBoxLayout;
                auto fit = new QPushButton("适应"), native = new QPushButton("1:1");
                auto values = new QLabel;
                tools->addWidget(fit);
                tools->addWidget(native);
                tools->addWidget(values, 1);
                box->addLayout(tools);
                box->addWidget(v, 1);
                connect(fit, &QPushButton::clicked, v, &RasterView::fit);
                connect(native, &QPushButton::clicked, v, &RasterView::oneToOne);
                v->report = [values](QString s) { values->setText(s); };
                viewer->show();
                v->fit();
            });
    });
    table->setSortingEnabled(true);
    table->sortItems(0, Qt::AscendingOrder);
    table->setCurrentItem(rows.first());
    dlg->show();
}
} // namespace minevision
