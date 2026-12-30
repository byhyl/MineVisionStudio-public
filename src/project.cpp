#include "model.h"
namespace minevision {
bool Project::save(QString path) const {
    QDir dir = QFileInfo(path).absoluteDir();
    QJsonArray objects, rows, nodes;
    for (auto f : folders)
        nodes.append(QJsonObject{{"id", f.id},
                                 {"parent", f.parent},
                                 {"name", f.name},
                                 {"role", f.role},
                                 {"expanded", f.expanded}});
    for (auto d : data)
        objects.append(
            QJsonObject{{"id", d->id},
                        {"name", d->name},
                        {"created", d->created},
                        {"parentId", d->parent.isEmpty() ? target(infer(d->path)) : d->parent},
                        {"projectId", id},
                        {"type", d->type},
                        {"format", d->format},
                        {"render", d->kind},
                        {"provider", d->provider},
                        {"bytes", d->bytes},
                        {"modified", d->modified},
                        {"meta", d->meta},
                        {"survey", d->survey},
                        {"options", d->options},
                        {"order", d->order},
                        {"count", d->count},
                        {"state", d->state},
                        {"indexState", d->indexState},
                        {"error", d->error},
                        {"path", d->path == "sample:mine" ? d->path : dir.relativeFilePath(d->path)},
                        {"crs", d->crs},
                        {"unit", d->unit}});
    for (auto &l : layers) {
        QJsonArray params;
        for (auto &s : l.style)
            params.append(
                QJsonArray{s.mode, s.size, s.opacity, s.box, s.color.name(), s.ramp, s.symbol});
        rows.append(QJsonObject{{"id", l.id},
                                {"source", l.source},
                                {"name", l.name},
                                {"visible", l.visible},
                                {"visibility", QJsonArray{l.visibility[0], l.visibility[1],
                                                          l.visibility[2], l.visibility[3]}},
                                {"locked", l.locked},
                                {"styles", params}});
    }
    QJsonObject root{{"schemaVersion", 3},
                     {"marks", marks},
                     {"viewports", workspaceState},
                     {"vertical", vertical},
                     {"autoCrs", autoCrs},
                     {"folders", nodes},
                     {"crs", crs},
                     {"projectId", id},
                     {"projectName", name},
                     {"created", created},
                     {"modified", now()},
                     {"groups", QJsonArray::fromStringList(groups)},
                     {"data", objects},
                     {"layers", rows},
                     {"layout", layout},
                     {"workspace", workspace},
                     {"cameras", cameras},
                     {"origin", QJsonArray{origin[0], origin[1], origin[2]}},
                     {"located", located}};
    if (legacy && QFileInfo::exists(path) && QFileInfo(path) == QFileInfo(file) &&
        !QFile::copy(path, path + "." + uid() + ".v1.bak"))
        return false;
    QSaveFile out(path);
    auto b = QJsonDocument(root).toJson();
    return b.size() <= 32000000 && out.open(QFile::WriteOnly) && out.write(b) == b.size() &&
           out.commit();
}
Project Project::read(QString path) {
    QFile f(path);
    if (!f.open(QFile::ReadOnly) || f.size() > 32000000)
        throw QString("无法读取工程");
    auto o = QJsonDocument::fromJson(f.readAll()).object();
    Project p;
    p.file = path;
    auto require = [](bool b) {
        if (!b)
            throw QString("工程结构损坏或版本不支持");
    };
    p.id = o["projectId"].toString();
    p.name = o["projectName"].toString();
    p.created = o["created"].toString();
    p.layout = o["layout"].toInt(-1);
    require((o["schemaVersion"] == 1 || o["schemaVersion"] == 2 || o["schemaVersion"] == 3) &&
            !QUuid(p.id).isNull() && !p.name.isEmpty() && p.layout >= 0 && p.layout < 4 &&
            o["data"].isArray() && o["layers"].isArray());
    p.workspace = o["workspace"].toString();
    p.cameras = o["cameras"].toArray();
    p.groups = o["groups"].toVariant().toStringList();
    p.legacy = o["schemaVersion"] == 1;
    p.autoCrs = o["autoCrs"].toBool();
    p.workspaceState = o["viewports"].toObject();
    p.marks = o["marks"].toArray();
    p.vertical = o["vertical"].toString("未知");
    p.crs = o["crs"].toString();
    if (!p.legacy) {
        p.folders.clear();
        QSet<QString> ids;
        for (auto v : o["folders"].toArray()) {
            auto x = v.toObject();
            Folder f{x["id"].toString(), x["parent"].toString(), x["name"].toString(),
                     x["role"].toString(), x["expanded"].toBool()};
            require(!QUuid(f.id).isNull() && !ids.contains(f.id) && !f.name.isEmpty() &&
                    ids.size() < 5000);
            ids.insert(f.id);
            p.folders << f;
        }
        require(!ids.empty());
        for (auto f : p.folders)
            if (!f.parent.isEmpty())
                require(p.move(f.id, f.parent));
    } else {
        QMap<QString, QString> migrated;
        for (auto path : p.groups) {
            QString parent, prefix;
            for (auto part : path.split('/', Qt::SkipEmptyParts)) {
                prefix += "/" + part;
                if (!migrated.contains(prefix)) {
                    QString key;
                    for (auto &f : p.folders)
                        if (f.role == part) {
                            key = f.id;
                            break;
                        }
                    if (key.isEmpty()) {
                        key = uid();
                        p.folders.append({key, parent, part, {}});
                    }
                    migrated[prefix] = key;
                }
                parent = migrated[prefix];
            }
        }
    }
    auto a = o["origin"].toArray();
    require(a.size() == 3 && p.cameras.size() <= 4 && p.groups.size() <= 1000);
    for (auto group : p.groups)
        require(group.size() <= 200 && group.count("/") < 12);
    for (auto item : p.cameras) {
        auto c = item.toArray();
        require(c.size() == 12 && c[9].toDouble() > 0 && c[11].toDouble() > 0 && c[11].toDouble() < 180);
        for (auto val : c)
            require(val.isDouble() && std::abs(val.toDouble()) < 1e18);
    }
    for (int i = 0; i < 3; i++) {
        require(a[i].isDouble());
        p.origin[i] = a[i].toDouble();
    }
    p.located = o["located"].toBool();
    for (auto v : o["data"].toArray()) {
        auto x = v.toObject();
        auto d = std::make_shared<Data>();
        d->id = x["id"].toString();
        d->name = x["name"].toString();
        d->created = x["created"].toString();
        d->path = x["path"].toString();
        d->crs = x["crs"].toString();
        d->unit = x["unit"].toString();
        require(!QUuid(d->id).isNull() && !p.data.contains(d->id) && !d->path.isEmpty());
        if (d->path != "sample:mine") {
            d->path = QDir::cleanPath(QFileInfo(path).absoluteDir().absoluteFilePath(d->path));
            require(!d->path.startsWith("//") && !d->path.startsWith("\\\\"));
        }
        d->type = x["type"].toString();
        if (d->type.isEmpty())
            d->type = infer(d->path);
        d->parent = p.legacy ? p.target(d->type) : x["parentId"].toString();
        require(p.folder(d->parent) && !p.folder(d->id));
        d->kind = x["render"].toString();
        d->provider = x["provider"].toString();
        d->format = x["format"].toString();
        d->meta = x["meta"].toObject();
        d->options = x["options"].toObject();
        d->survey = x["survey"].toObject();
        d->bytes = x["bytes"].toInteger();
        d->modified = x["modified"].toString();
        d->order = x["order"].toInt();
        d->count = x["count"].toInteger();
        d->state = "待加载";
        p.data.insert(d->id, d);
    }
    for (auto v : o["layers"].toArray()) {
        auto x = v.toObject();
        Layer l;
        l.id = x["id"].toString();
        l.source = x["source"].toString();
        l.name = x["name"].toString();
        l.visible = x["visible"].toBool();
        l.locked = x["locked"].toBool();
        require(!QUuid(l.id).isNull() && !p.find(l.id) && p.data.contains(l.source) &&
                x["styles"].toArray().size() == 4);
        int i = 0;
        for (auto row : x["styles"].toArray()) {
            auto r = row.toArray();
            require(r.size() == 6 || r.size() == 7);
            auto vis = x["visibility"].toArray().at(i).toInt(-1);
            require(vis >= -1 && vis <= 1);
            l.visibility[i] = vis;
            auto &s = l.style[i++];
            s = {r[0].toInt(), r[1].toInt(),      r[2].toInt(), r[3].toBool(), QColor(r[4].toString()),
                 r[5].toInt(), r.at(6).toObject()};
            require(s.mode >= 0 && s.mode <= 7 && s.size > 0 && s.size <= 24 && s.opacity >= 0 &&
                    s.opacity <= 100 && s.color.isValid());
        }
        p.layers.append(l);
    }
    for (auto entry : p.marks) {
        auto m = entry.toObject();
        require(m["x"].isDouble() && m["y"].isDouble() && (m["z"].isDouble() || m["z"].isNull()) &&
                m["view"].toInt(-1) >= 0 && m["view"].toInt() <= 4);
    }
    return p;
}
} // namespace minevision
