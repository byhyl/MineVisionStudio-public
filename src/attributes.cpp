#include "window.h"
#include <vtkCamera.h>
namespace minevision {
namespace {
class Records : public QAbstractTableModel {
  public:
    QJsonArray columns, rows;
    int rowCount(const QModelIndex &p = {}) const override { return p.isValid() ? 0 : rows.size(); }
    int columnCount(const QModelIndex &p = {}) const override {
        return p.isValid() ? 0 : columns.size();
    }
    QVariant headerData(int n, Qt::Orientation o, int role) const override {
        if (role == Qt::DisplayRole && o == Qt::Horizontal)
            return columns.at(n).toString();
        return QAbstractTableModel::headerData(n, o, role);
    }
    QVariant data(const QModelIndex &i, int role) const override {
        if (!i.isValid() || role != Qt::DisplayRole)
            return {};
        auto v = rows.at(i.row()).toArray().at(i.column());
        return v.isNull() ? QString("〈空〉") : v.toString();
    }
    void replace(QJsonObject page) {
        beginResetModel();
        columns = page["header"].toArray();
        rows = page["rows"].toArray();
        endResetModel();
    }
};

class AttributePane : public QWidget {
    Window *window;
    std::weak_ptr<Data> source;
    QString layer, focus;
    QJsonObject lastJoin;
    QAction *saveJoin = nullptr;
    QProcess worker;
    Records records;
    QSortFilterProxyModel sorted;
    QTableView *table = new QTableView;
    QComboBox *field = new QComboBox;
    QLineEdit *term = new QLineEdit;
    QLabel *note = new QLabel;
    QPushButton *prev, *next;
    int offset = 0, revision = 0;
    void send(QJsonObject opts = {}) {
        if (!opts.contains("output")) {
            lastJoin = opts.contains("csv") ? opts : QJsonObject{};
            lastJoin["field"] = field->currentData().toString();
            saveJoin->setEnabled(false);
        }
        auto d = source.lock();
        if (!d || window->project.data.value(d->id) != d) {
            note->setText("数据已关闭或重新加载，请重新打开属性表");
            return;
        }
        for (QString k : {"subLayer", "vectorEncoding"})
            opts[k] = d->options.value(k);
        opts["revision"] = ++revision;
        opts["offset"] = offset;
        if (!opts.contains("field"))
            opts["field"] = field->currentData().toString();
        opts["term"] = term->text();
        note->setText("后台读取中…");
        if (worker.state() == QProcess::NotRunning)
            worker.start(window->settings.value("python", defaultPython()).toString(),
                         {"-I", "-B", "-X", "utf8", root() + "/python/attributes.py", d->path});
        worker.write(QJsonDocument(opts).toJson(QJsonDocument::Compact) + "\n");
    }
    void consume() {
        while (worker.canReadLine()) {
            auto r = QJsonDocument::fromJson(worker.readLine()).object();
            if (r["revision"].toInt() != revision)
                continue;
            if (r.contains("error") || r.contains("report")) {
                note->setText(r.contains("error") ? r["error"].toString() : r["report"].toString());
                continue;
            }
            records.replace(r);
            saveJoin->setEnabled(r.contains("matched") && lastJoin.contains("csv"));
            prev->setEnabled(offset > 0 && !r.contains("note"));
            next->setEnabled(r["more"].toBool());
            note->setText(r["note"].toString(
                QString("源表 %1 条   ·   本页偏移 %2，共 %3 条   ·   页内排序，双击定位已显示要素")
                    .arg(r["count"].toInteger() < 0 ? "未知" : QString::number(r["count"].toInteger()))
                    .arg(offset)
                    .arg(records.rowCount())));
            if (!focus.isEmpty()) {
                for (int i = 0; i < sorted.rowCount(); ++i)
                    if (sorted.index(i, 0).data().toString() == focus) {
                        table->selectRow(i);
                        table->scrollTo(sorted.index(i, 0));
                        break;
                    }
                focus.clear();
            }
        }
    }
    void locate(QModelIndex idx) {
        auto d = source.lock();
        if (!d || window->project.data.value(d->id) != d || !window->project.find(layer))
            return;
        QString id = sorted.index(idx.row(), 0).data().toString();
        for (auto item : d->meta["featureRanges"].toArray()) {
            auto r = item.toArray();
            int i = r.at(0).toInt(), end = r.at(1).toInt();
            if (r.at(2).toString() != id || i < 0 || end <= i || size_t(end) > d->points.size())
                continue;
            window->select(layer);
            auto v = window->view();
            auto camera = v->renderer->GetActiveCamera();
            Vec lo = d->points[i].xyz, hi = lo, center{}, eye{};
            for (; i < end; ++i)
                for (int k = 0; k < 3; ++k) {
                    lo[k] = qMin(lo[k], d->points[i].xyz[k]);
                    hi[k] = qMax(hi[k], d->points[i].xyz[k]);
                }
            double span = 0;
            for (int k = 0; k < 3; ++k) {
                span = qMax(span, hi[k] - lo[k]);
                center[k] = (lo[k] + hi[k]) / 2 - window->project.origin[k];
                eye[k] = center[k] + camera->GetPosition()[k] - camera->GetFocalPoint()[k];
            }
            camera->SetPosition(eye.data());
            camera->SetFocalPoint(center.data());
            if (span > 0 && camera->GetParallelProjection())
                camera->SetParallelScale(span * 0.8 / qMin(1., v->renderer->GetTiledAspectRatio()));
            v->renderer->ResetCameraClippingRange();
            window->changedCamera();
            v->render();
            note->setText("已定位要素 FID " + id);
            return;
        }
        note->setText("所选要素为空或未进入当前场景预览");
    }

  public:
    bool matches(Source d) const { return source.lock() == d; }
    void showVertex(qint64 vertex) {
        if (auto d = source.lock(); d && vertex >= 0)
            for (auto item : d->meta["featureRanges"].toArray()) {
                auto r = item.toArray();
                if (vertex >= r.at(0).toInteger() && vertex < r.at(1).toInteger()) {
                    offset = r.at(3).toInt() / 128 * 128;
                    focus = r.at(2).toString();
                    term->clear();
                    break;
                }
            }
        send();
    }
    AttributePane(Window *w, Source d, QString key) : window(w), source(d), layer(key) {
        setProperty("attributeLayer", layer);
        auto box = new QVBoxLayout(this);
        box->setContentsMargins(3, 2, 3, 2);
        auto bar = new QHBoxLayout;
        box->addLayout(bar);
        auto action = [bar](QString title) {
            auto b = new QPushButton(title);
            bar->addWidget(b);
            return b;
        };
        prev = action("上一页");
        next = action("下一页");
        prev->setEnabled(false);
        next->setEnabled(false);
        connect(prev, &QPushButton::clicked, this, [this] {
            offset = qMax(0, offset - 128);
            send();
        });
        connect(next, &QPushButton::clicked, this, [this] {
            offset += 128;
            send();
        });
        field->addItem("全部字段");
        for (auto n : d->meta["attributes"].toArray())
            field->addItem(n.toString(), n.toString());
        term->setPlaceholderText("文本搜索 · 指定字段支持 LIKE");
        bar->addWidget(field);
        bar->addWidget(term, 1);
        auto search = [this] {
            offset = 0;
            send();
        };
        connect(term, &QLineEdit::returnPressed, this, search);
        connect(action("筛选"), &QPushButton::clicked, this, search);
        connect(action("全表统计"), &QPushButton::clicked, this, [this] {
            if (!field->currentIndex())
                return note->setText("请指定统计字段");
            send({{"stats", true}});
        });
        connect(action("CSV 左连接"), &QPushButton::clicked, this, [this] {
            if (!field->currentIndex())
                return note->setText("请指定源关联字段");
            auto path = QFileDialog::getOpenFileName(this, "选择 UTF-8 对照表", {}, "CSV (*.csv)");
            if (path.isEmpty())
                return;
            auto name = QInputDialog::getText(this, "左连接预览", "CSV 键字段", QLineEdit::Normal,
                                              field->currentText());
            if (name.isEmpty())
                return;
            offset = 0;
            send({{"csv", path}, {"csvKey", name}});
        });
        connect(action("停止"), &QPushButton::clicked, this, [this] {
            ++revision;
            worker.kill();
            note->setText("已请求取消");
        });
        connect(action("关闭"), &QPushButton::clicked, this, &QWidget::deleteLater);
        sorted.setSourceModel(&records);
        table->setModel(&sorted);
        table->setSortingEnabled(true);
        table->sortByColumn(-1, Qt::AscendingOrder);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setContextMenuPolicy(Qt::ActionsContextMenu);
        connect(table, &QTableView::doubleClicked, this, &AttributePane::locate);
        table->addAction("导出选中要素为 GeoPackage…", [this] {
            QJsonArray ids;
            for (auto index : table->selectionModel()->selectedRows())
                ids.append(sorted.index(index.row(), 0).data().toString());
            if (ids.empty())
                return note->setText("请先选择本页需要导出的要素");
            auto file = QFileDialog::getSaveFileName(this, "导出源坐标和原始几何", "selection.gpkg",
                                                     "GeoPackage (*.gpkg)");
            if (!file.isEmpty())
                send({{"selected", ids}, {"output", file}});
        });
        saveJoin = table->addAction("保存完整左连接为 CSV…", [this] {
            auto file = QFileDialog::getSaveFileName(this, "重新读取源表与外部 CSV，保存全部匹配行",
                                                     "joined.csv", "CSV (*.csv)");
            if (!file.isEmpty()) {
                auto req = lastJoin;
                req["output"] = file;
                send(req);
            }
        });
        saveJoin->setEnabled(false);
        table->addAction("复制单元格", [this] {
            qApp->clipboard()->setText(table->currentIndex().data().toString());
        });
        table->addAction("复制所选行", [this] {
            QStringList lines;
            for (auto i : table->selectionModel()->selectedRows()) {
                QStringList row;
                for (int k = 0; k < sorted.columnCount(); ++k)
                    row << sorted.index(i.row(), k).data().toString();
                lines << row.join('\t');
            }
            qApp->clipboard()->setText(lines.join('\n'));
        });
        table->addAction("本页全选", table, &QTableView::selectAll);
        table->addAction("本页反选", [this] {
            if (sorted.rowCount())
                table->selectionModel()->select(
                    QItemSelection(sorted.index(0, 0), sorted.index(sorted.rowCount() - 1, 0)),
                    QItemSelectionModel::Toggle | QItemSelectionModel::Rows);
        });
        table->addAction("清除选择", table, &QTableView::clearSelection);
        box->addWidget(table, 1);
        note->setWordWrap(true);
        note->setTextFormat(Qt::PlainText);
        box->addWidget(note);
        connect(&worker, &QProcess::readyReadStandardOutput, this, &AttributePane::consume);
        connect(&worker, &QProcess::errorOccurred, this,
                [this] { note->setText("属性进程已停止 " + worker.errorString()); });
    }
    ~AttributePane() override {
        worker.disconnect(this);
        worker.kill();
        worker.waitForFinished(1000);
    }
};
} // namespace

void Window::attributes(qint64 vertex) {
    auto d = layer() ? project.data.value(layer()->source) : Source{};
    if (!d || d->provider != "Fiona") {
        status->setText("请先选中已载入的 SHP、GeoJSON、GeoPackage 或 DXF 图层");
        return;
    }
    AttributePane *pane = nullptr;
    for (int i = 0; i < console->count(); ++i) {
        auto existing = dynamic_cast<AttributePane *>(console->widget(i));
        if (existing && existing->property("attributeLayer").toString() == current) {
            if (existing->matches(d))
                pane = existing;
            else
                delete existing;
            break;
        }
    }
    if (!pane) {
        pane = new AttributePane(this, d, current);
        console->addTab(pane, "属性 · " + layer()->name);
    }
    docks["控制台"]->show();
    console->setCurrentWidget(pane);
    pane->showVertex(vertex);
}
} // namespace minevision
