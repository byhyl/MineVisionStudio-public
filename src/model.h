#pragma once
#include <QColor>
#include <QImage>
#include <QtCore>
#include <array>
#include <atomic>
namespace minevision {
inline QString uid() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
inline QString now() { return QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs); }
using Vec = std::array<double, 3>;
struct Point {
    Vec xyz;
    quint64 index;
    quint8 rgb[3];
    quint16 intensity;
    quint8 classification;
};
struct Data {
    QString id = uid(), path, name, crs, unit, created = now();
    std::vector<Point> points;
    QMap<QString, QVector<double>> scalars;
    QImage image;
    QJsonObject meta, options, survey;
    QString parent, type, format, kind, provider, state = "就绪", error, modified, indexState, cache;
    QString interpreter, adapter;
    int order = 0;
    QVector<quint32> faces, edges;
    qint64 count = 0, bytes = 0;
    bool rgb = false, fields = false;
    Vec low{}, high{};
    Vec center() const {
        return {(low[0] + high[0]) / 2, (low[1] + high[1]) / 2, (low[2] + high[2]) / 2};
    }
    bool supports(int mode) const {
        switch (mode) {
        case 0:
            return rgb;
        case 2:
            return meta.value("hasZ").toBool(kind != "矢量");
        case 3:
            return fields && meta.value("intensity").toBool(true);
        case 4:
            return fields && meta.value("classification").toBool(true);
        default:
            return mode == 1 || mode == 5 || mode == 6;
        }
    }
    void bounds();
};
using Source = std::shared_ptr<Data>;
struct Style {
    int mode = 0, size = 2, opacity = 100;
    bool box = false;
    QColor color = QColor("#64c6ff");
    int ramp = 0;
    QJsonObject symbol;
};
struct Layer {
    QString id = uid(), source, name;
    bool visible = true, locked = false;
    Style style[4];
    std::array<int, 4> visibility{-1, -1, -1, -1};
    bool shown(int i) const { return visibility.at(i) < 0 ? visible : visibility.at(i) != 0; }
    bool anyVisible() const { return shown(0) || shown(1) || shown(2) || shown(3); }
};
struct Folder {
    QString id, parent, name, role;
    bool expanded = false;
};
QList<Folder> defaultFolders();
QStringList types();
QString infer(QString path);
struct Project {
    QString id = uid(), name = "未命名项目", created = now(), workspace = "数据浏览", file;
    QList<Folder> folders = defaultFolders();
    QString target(QString role) const;
    Folder *folder(QString key);
    bool move(QString key, QString destination);
    QString crs;
    bool autoCrs = false;
    bool legacy = false;
    QStringList groups = {"原始数据/无人机影像",
                          "原始数据/激光点云",
                          "原始数据/相机参数",
                          "原始数据/控制点",
                          "栅格数据/DOM",
                          "栅格数据/DSM",
                          "栅格数据/DEM",
                          "三维模型/稀疏点云",
                          "三维模型/稠密点云",
                          "三维模型/网格模型",
                          "语义数据",
                          "工程成果",
                          "实验记录"};
    QMap<QString, Source> data;
    QList<Layer> layers;
    Vec origin{};
    bool located = false;
    int layout = 0;
    QJsonArray cameras, marks;
    QJsonObject workspaceState;
    QString vertical = "未知";
    Layer *find(QString key) {
        for (auto &l : layers)
            if (l.id == key)
                return &l;
        return nullptr;
    }
    bool save(QString path) const;
    static Project read(QString path);
};
struct Job {
    std::atomic_bool cancel = false;
    std::atomic_int progress = 0;
    QString python, root, cache;
    QJsonObject options;
    int limit = 1000000;
};
using Work = std::shared_ptr<Job>;
Source load(QString path, Work job);
Source simulate(int n, Work job);
} // namespace minevision
