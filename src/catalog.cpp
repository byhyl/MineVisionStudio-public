#include "model.h"
namespace minevision {
QList<Folder> defaultFolders() {
    QList<Folder> list;
    auto add = [&](QString parent, QString name, QString role = QString()) {
        QString id = uid();
        list.append({id, parent, name, role, false});
        return id;
    };
    auto branch = [&](QString parent, QString names) {
        for (auto n : names.split(' '))
            add(parent, n, n);
    };
    auto raw = add({}, "01 原始数据", "原始数据");
    branch(add(raw, "无人机影像", "无人机影像"), "可见光影像 多光谱影像 热红外影像");
    branch(add(raw, "激光点云", "激光点云"), "机载激光点云 车载激光点云 地面激光点云 其他点云");
    branch(raw, "摄影测量点云 相机参数 GNSS IMU POS 控制点 检查点");
    branch(add({}, "02 栅格数据", "栅格数据"), "DOM DSM DEM DTM 多光谱栅格 热红外栅格 InSAR 其他栅格");
    branch(add({}, "03 矢量数据", "矢量数据"), "点数据 线数据 面数据 矿区边界 工程设计数据");
    branch(add({}, "04 三维模型", "三维模型"), "稀疏点云 稠密点云 三角网格 纹理模型 实景三维模型");
    branch(add({}, "05 AI 数据", "AI 数据"),
           "标注数据 训练样本 推理结果 语义分割成果 实例分割成果 目标检测成果");
    branch(add({}, "06 工程分析", "工程分析"), "测量成果 剖面成果 边坡参数 台阶参数 土石方量 变化检测");
    branch(add({}, "07 输出成果", "输出成果"), "图件 数据 报告");
    return list;
}
QStringList types() {
    QStringList result;
    for (auto f : defaultFolders())
        if (!f.parent.isEmpty())
            result << f.role;
    return result;
}
QString infer(QString path) {
    auto ext = QFileInfo(path).suffix().toLower();
    if (QStringList{"jpg", "jpeg", "bmp", "png"}.contains(ext))
        return "可见光影像";
    if (QStringList{"tif", "tiff", "img", "asc", "vrt"}.contains(ext))
        return "其他栅格";
    if (QStringList{"geojson", "gpkg", "shp", "kml", "kmz", "dxf"}.contains(ext))
        return "矢量数据";
    if (QStringList{"obj", "stl", "gltf", "glb"}.contains(ext))
        return "三角网格";
    if (QStringList{"csv", "txt", "pos", "xlsx", "xml", "json"}.contains(ext))
        return "数据";
    return "激光点云";
}
Folder *Project::folder(QString key) {
    for (auto &f : folders)
        if (f.id == key)
            return &f;
    return nullptr;
}
QString Project::target(QString role) const {
    for (auto &f : folders)
        if (f.role == role)
            return f.id;
    return folders.isEmpty() ? QString() : folders.first().id;
}
bool Project::move(QString key, QString dest) {
    if (dest.isEmpty() || !folder(dest))
        return false;
    QString cursor = dest;
    for (int depth = 0; !cursor.isEmpty(); depth++) {
        auto f = folder(cursor);
        if (!f || cursor == key || depth > 64)
            return false;
        cursor = f->parent;
    }
    if (auto d = data.value(key)) {
        d->parent = dest;
        return true;
    }
    if (auto f = folder(key)) {
        f->parent = dest;
        return true;
    }
    return false;
}
} // namespace minevision
