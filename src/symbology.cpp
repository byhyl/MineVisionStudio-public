#include "window.h"
#include "ramps.h"

namespace minevision {
using namespace symbol;
namespace {
QPixmap strip(const Ramp &r, bool reverse) {
    QPixmap pix(154, 16);
    QPainter p(&pix);
    for (int x = 0; x < 154; ++x)
        p.fillRect(x, 0, 1, 16, r.sample(x / 153., reverse));
    return pix;
}
void editNodes(QWidget *parent, Ramp &r) {
    QDialog dialog(parent);
    dialog.setWindowTitle("编辑色带节点 · 从小到大排列");
    QVBoxLayout box(&dialog);
    QTableWidget table(0, 2);
    table.setHorizontalHeaderLabels({"位置 0 – 1", "颜色 · 双击"});
    table.horizontalHeader()->setStretchLastSection(true);
    box.addWidget(&table);
    auto insert = [&](double x, QColor c) {
        int row = table.rowCount();
        table.insertRow(row);
        table.setItem(row, 0, new QTableWidgetItem(QString::number(x, 'g', 15)));
        auto item = new QTableWidgetItem;
        item->setFlags(item->flags() & ~Qt::ItemIsEditable);
        item->setBackground(c);
        table.setItem(row, 1, item);
    };
    for (auto [x, c] : r.stops)
        insert(x, c);
    QObject::connect(&table, &QTableWidget::cellDoubleClicked, &dialog, [&](int i, int j) {
        if (j != 1)
            return;
        auto item = table.item(i, j);
        auto c = QColorDialog::getColor(item->background().color(), &dialog);
        if (c.isValid())
            item->setBackground(c);
    });
    auto actions = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    box.addWidget(actions);
    QObject::connect(actions->addButton("添加", QDialogButtonBox::ActionRole), &QPushButton::clicked,
                     &dialog, [&] {
                         insert(.5, Qt::white);
                         table.scrollToBottom();
                     });
    QObject::connect(actions->addButton("删除", QDialogButtonBox::ActionRole), &QPushButton::clicked,
                     &dialog, [&] { table.removeRow(table.currentRow()); });
    QObject::connect(actions, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(actions, &QDialogButtonBox::accepted, &dialog, [&] {
        QMap<double, QColor> nodes;
        for (int i = 0; i < table.rowCount(); ++i) {
            bool ok;
            auto x = table.item(i, 0)->text().toDouble(&ok);
            if (ok && std::isfinite(x) && x >= 0 && x <= 1)
                nodes[x] = table.item(i, 1)->background().color();
        }
        if (nodes.size() < 2 || nodes.size() > 128 || nodes.size() != table.rowCount()) {
            QMessageBox::warning(&dialog, "节点无效",
                                 "请设置 2–128 个位置不重复的节点，位置限制在 0 到 1。");
            return;
        }
        r = Ramp{"自定义", "自定义", {}};
        for (auto i = nodes.begin(); i != nodes.end(); ++i)
            r.stops.append({i.key(), i.value()});
        dialog.accept();
    });
    dialog.exec();
}
} // namespace
void Window::symbology() {
    if (!layer() || layer()->locked || project.data.value(layer()->source)->points.empty()) {
        status->setText("请选择已解锁且已加载的点云或几何图层");
        return;
    }
    auto data = project.data.value(layer()->source);
    auto id = current;
    int target = active;
    Style s = layer()->style[target];
    auto &o = s.symbol;
    QDialog dlg(this);
    dlg.setWindowTitle("符号系统  /  " + layer()->name + "  /  视口 " + QString::number(target + 1));
    dlg.resize(840, 595);
    QVBoxLayout layout(&dlg);
    auto row = new QHBoxLayout;
    layout.addLayout(row);
    auto left = new QVBoxLayout;
    row->addLayout(left, 6);
    auto filter = new QHBoxLayout;
    left->addLayout(filter);
    auto search = new QLineEdit;
    search->setPlaceholderText("搜索色带");
    auto group = new QComboBox;
    group->addItems({"全部色带", "收藏", "最近使用"});
    filter->addWidget(search);
    filter->addWidget(group);
    auto list = new QTreeWidget;
    list->setHeaderLabels({"色带", "预览", "类别", "收藏", "反转"});
    list->setRootIsDecorated(false);
    list->setIconSize(QSize(154, 16));
    list->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    left->addWidget(list);
    auto favorites = settings.value("ramps/favorites").toStringList();
    auto recent = settings.value("ramps/recent").toStringList();
    QTreeWidgetItem *initialItem = nullptr;
    auto currentRamp = ramp(s);
    auto preview = new QLabel;
    auto reverse = new QCheckBox("反转");
    reverse->setChecked(o["reverse"].toBool());
    auto showRamp = [&] {
        preview->setPixmap(strip(currentRamp, reverse->isChecked()));
        preview->setToolTip(currentRamp.name);
    };
    auto updateList = [&] {
        for (int i = 0; i < list->topLevelItemCount(); ++i) {
            auto item = list->topLevelItem(i);
            auto name = item->text(0);
            bool visible = group->currentIndex() == 0 ||
                           (group->currentIndex() == 1 && favorites.contains(name)) ||
                           (group->currentIndex() == 2 && recent.contains(name)) ||
                           item->text(2) == group->currentText();
            item->setHidden(!visible || !name.contains(search->text(), Qt::CaseInsensitive));
        }
    };
    for (int i = 0; i < library().size(); ++i) {
        auto r = library().at(i);
        if (group->findText(r.group) < 0)
            group->addItem(r.group);
        auto item = new QTreeWidgetItem(list, {r.name, "", r.group});
        item->setIcon(1, strip(r, false));
        auto fav = new QToolButton;
        fav->setText(favorites.contains(r.name) ? "★" : "☆");
        fav->setToolTip("切换收藏");
        list->setItemWidget(item, 3, fav);
        auto rev = new QToolButton;
        rev->setText("↔");
        rev->setToolTip("选择并反转");
        list->setItemWidget(item, 4, rev);
        connect(fav, &QToolButton::clicked, &dlg, [&, fav, r] {
            if (!favorites.removeAll(r.name))
                favorites.append(r.name);
            fav->setText(favorites.contains(r.name) ? "★" : "☆");
            settings.setValue("ramps/favorites", favorites);
            updateList();
        });
        connect(rev, &QToolButton::clicked, &dlg, [&, item] {
            auto same = list->currentItem() == item;
            list->setCurrentItem(item);
            reverse->setChecked(!same || !reverse->isChecked());
        });
        if (i == s.ramp)
            initialItem = item;
    }
    list->setCurrentItem(initialItem);
    connect(list, &QTreeWidget::currentItemChanged, &dlg, [&](QTreeWidgetItem *item) {
        if (!item)
            return;
        s.ramp = list->indexOfTopLevelItem(item);
        currentRamp = library().at(s.ramp);
        reverse->setChecked(false);
        showRamp();
    });
    connect(search, &QLineEdit::textChanged, &dlg, updateList);
    connect(group, &QComboBox::currentIndexChanged, &dlg, updateList);
    connect(reverse, &QCheckBox::clicked, &dlg, showRamp);
    connect(reverse, &QCheckBox::toggled, &dlg, showRamp);
    auto custom = new QHBoxLayout;
    left->addLayout(custom);
    custom->addWidget(preview);
    custom->addWidget(reverse);
    auto button = [&](QString title, auto run) {
        auto btn = new QPushButton(title);
        custom->addWidget(btn);
        connect(btn, &QPushButton::clicked, &dlg, run);
    };
    button("编辑节点", [&] {
        editNodes(&dlg, currentRamp);
        showRamp();
    });
    button("导入", [&] {
        auto path = QFileDialog::getOpenFileName(&dlg, "导入节点", {}, "JSON (*.json)");
        if (path.isEmpty())
            return;
        QFile f(path);
        auto r = Ramp::custom(f.open(QFile::ReadOnly) && f.size() < 65536
                                  ? QJsonDocument::fromJson(f.readAll()).array()
                                  : QJsonArray());
        if (r.stops.empty())
            QMessageBox::warning(&dlg, "无效色带", "需要由位置和颜色组成的有序 JSON 节点数组");
        else {
            currentRamp = r;
            showRamp();
        }
    });
    button("导出", [&] {
        auto path = QFileDialog::getSaveFileName(&dlg, "导出原始节点", {}, "JSON (*.json)");
        if (path.isEmpty())
            return;
        QSaveFile f(path);
        auto bytes = QJsonDocument(currentRamp.encode()).toJson();
        if (!f.open(QFile::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit())
            QMessageBox::warning(&dlg, "保存失败", f.errorString());
    });
    showRamp();
    auto scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    auto controls = new QWidget;
    scroll->setWidget(controls);
    row->addWidget(scroll, 4);
    auto form = new QFormLayout(controls);
    auto scope = new QComboBox;
    scope->addItems({"当前视口", "此图层的全部视口", "同一资源的全部未锁定实例及视口"});
    form->addRow("作用范围", scope);
    auto mode = new QComboBox;
    for (auto i : {2, 5, 6, 3, 4}) {
        if (!data->supports(i))
            continue;
        Style tmp;
        tmp.mode = i;
        mode->addItem(field(tmp), i);
    }
    for (auto key : data->scalars.keys())
        mode->addItem(key, key);
    mode->setCurrentIndex(
        std::max(0, mode->findData(s.mode == 7 ? QVariant(o["field"].toString()) : QVariant(s.mode))));
    form->addRow("标量字段", mode);
    auto hist = new QLabel;
    auto details = new QLabel;
    details->setWordWrap(true);
    form->addRow(hist);
    form->addRow(details);
    auto stretch = new QComboBox;
    stretch->addItems({"最小值 – 最大值", "自定义范围", "百分位裁剪", "均值 ± 2σ", "对数 · 非正值无效",
                       "直方图均衡", "等间距分级", "等数量分级", "自然断点 · 近似", "手动分级",
                       "零中心对称"});
    stretch->setCurrentIndex(o["stretch"].toInt());
    form->addRow("拉伸", stretch);
    auto lo = new QLineEdit, hi = new QLineEdit;
    auto number = [&](QString label, QString key, int def, int min, int max) {
        auto w = new QSpinBox;
        w->setRange(min, max);
        w->setValue(o[key].toInt(def));
        form->addRow(label, w);
        connect(w, &QSpinBox::valueChanged, &dlg, [&, key](int v) { o[key] = v; });
        return w;
    };
    form->addRow("下限", lo);
    form->addRow("上限", hi);
    auto pct = number("单侧裁剪 %", "percent", 2, 0, 49);
    auto bins = number("级数", "bins", 6, 2, 32);
    auto cuts = new QLineEdit;
    QStringList parts;
    for (auto cut : o["cuts"].toArray())
        parts << QString::number(cut.toDouble(), 'g', 17);
    cuts->setText(parts.join(","));
    cuts->setPlaceholderText("英文逗号分隔");
    form->addRow("阈值", cuts);
    auto enable = [&] {
        int m = stretch->currentIndex();
        bool available = s.mode != 4;
        stretch->setEnabled(available);
        lo->setEnabled(available && m == 1);
        hi->setEnabled(available && m == 1);
        pct->setEnabled(available && m == 2);
        bins->setEnabled(available && m >= 6 && m <= 8);
        cuts->setEnabled(available && m == 9);
    };
    connect(stretch, &QComboBox::currentIndexChanged, &dlg, enable);
    auto histogram = [&] {
        s.mode = mode->currentData().typeId() == QMetaType::QString ? 7 : mode->currentData().toInt();
        o["field"] = s.mode == 7 ? mode->currentText() : "";
        auto a = sample(*data, s);
        lo->setText(QString::number(a.min, 'g', 17));
        hi->setText(QString::number(a.max, 'g', 17));
        QPixmap img(256, 75);
        img.fill(QColor("#182638"));
        QPainter p(&img);
        int h[64] = {};
        for (auto x : a.values)
            ++h[a.min == a.max ? 32 : std::clamp(int((x - a.min) / (a.max - a.min) * 64), 0, 63)];
        int peak = std::max(1, *std::max_element(h, h + 64));
        for (int i = 0; i < 64; ++i) {
            int y = h[i] * 72 / peak;
            p.fillRect(i * 4, 75 - y, 3, y, QColor("#49b8e6"));
        }
        p.end();
        hist->setPixmap(img);
        details->setText(QString("%1统计 · %2 个样本 · 无效 %3\n%4 至 %5")
                             .arg(a.sampled == data->count ? "全量" : "近似")
                             .arg(a.sampled)
                             .arg(a.invalid)
                             .arg(a.min, 0, 'g', 14)
                             .arg(a.max, 0, 'g', 14) +
                         (s.mode == 7 ? "\n扩展字段按全局预览原始点 ID 显示" : ""));
        enable();
    };
    connect(mode, &QComboBox::currentIndexChanged, &dlg, histogram);
    histogram();
    if (o.contains("min"))
        lo->setText(QString::number(o["min"].toDouble(), 'g', 17));
    if (o.contains("max"))
        hi->setText(QString::number(o["max"].toDouble(), 'g', 17));
    auto color = [&](QString label, QString key, QString def) {
        auto b = new QPushButton(o[key].toString(def));
        form->addRow(label, b);
        connect(b, &QPushButton::clicked, &dlg, [&, key, b] {
            auto c = QColorDialog::getColor(QColor(b->text()), &dlg);
            if (c.isValid()) {
                b->setText(c.name());
                o[key] = c.name();
            }
        });
    };
    color("无效值", "invalid", "#f23bfa");
    color("超范围", "outside", "#757575");
    auto flag = [&](QString label, QString key, bool def) {
        auto b = new QCheckBox(label);
        b->setChecked(o[key].toBool(def));
        form->addRow(b);
        connect(b, &QCheckBox::toggled, &dlg, [&, key](bool on) { o[key] = on; });
    };
    flag("显示图例", "legend", true);
    flag("纵向色带", "vertical", false);
    number("小数位数", "digits", 2, 0, 10);
    number("图例 X", "legendX", 8, 0, 8192);
    number("图例 Y", "legendY", 8, 0, 8192);
    auto scale = new QDoubleSpinBox;
    scale->setRange(.5, 2);
    scale->setSingleStep(.1);
    scale->setValue(o["scale"].toDouble(1));
    form->addRow("图例缩放", scale);
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout.addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, [&] {
        bool ok1, ok2;
        double min = lo->text().toDouble(&ok1), max = hi->text().toDouble(&ok2);
        if (lo->isEnabled() &&
            (!ok1 || !ok2 || !std::isfinite(min) || !std::isfinite(max) || min >= max)) {
            QMessageBox::warning(&dlg, "数值范围", "请输入递增的有限数值");
            return;
        }
        QJsonArray breaks;
        if (cuts->isEnabled())
            for (auto text : cuts->text().split(',')) {
                bool ok;
                double x = text.toDouble(&ok);
                if (!ok || !std::isfinite(x) || (!breaks.empty() && x <= breaks.last().toDouble())) {
                    QMessageBox::warning(&dlg, "分级阈值", "请用英文逗号分隔递增的有限数值");
                    return;
                }
                breaks.append(x);
            }
        o["cuts"] = breaks;
        o["min"] = min;
        o["max"] = max;
        o["stretch"] = stretch->currentIndex();
        o["reverse"] = reverse->isChecked();
        o["scale"] = scale->value();
        if (currentRamp.group == "自定义")
            o["nodes"] = currentRamp.encode();
        else {
            o.remove("nodes");
            recent.removeAll(currentRamp.name);
            recent.prepend(currentRamp.name);
            settings.setValue("ramps/recent", recent.mid(0, 10));
        }
        dlg.accept();
    });
    if (dlg.exec() != QDialog::Accepted || project.data.value(data->id) != data || !project.find(id))
        return;
    for (auto &l : project.layers)
        if (!l.locked && l.source == data->id && (l.id == id || scope->currentIndex() == 2))
            for (int i = 0; i < 4; ++i)
                if (scope->currentIndex() || i == target) {
                    l.style[i].mode = s.mode;
                    l.style[i].ramp = s.ramp;
                    l.style[i].symbol = o;
                }
    apply();
    inspect();
    updateTitle();
}
} // namespace minevision
