#pragma once
#include <QtCore>

namespace minevision {
// Only validated, newly generated preview packets enter the per-user ledger.
// No recursive deletion and no paths from an imported project or ledger.
class PreviewStore {
    QString root, ledger, state;
    static bool plain(const QFileInfo &info) {
        return info.exists() && !info.isSymLink() && !info.isJunction() &&
               info.canonicalFilePath().compare(info.absoluteFilePath(), Qt::CaseInsensitive) == 0;
    }
    QString packet(const QString &key) const {
        static const QRegularExpression hash("^[0-9a-f]{64}$");
        if (key.size() != 64 || !hash.match(key).hasMatch() || !plain(QFileInfo(root)))
            return {};
        QFileInfo dir(root + "/" + key), file(dir.absoluteFilePath() + "/preview");
        if (!dir.isDir() || !plain(dir) || !file.isFile() || !plain(file) || file.size() <= 32 ||
            file.size() > 128LL * 1024 * 1024 + 32)
            return {};
        return file.absoluteFilePath();
    }
    static QString digest(const QString &path) {
        QFile file(path);
        if (!file.open(QFile::ReadOnly))
            return {};
        auto expected = file.read(32);
        QCryptographicHash hash(QCryptographicHash::Sha256);
        if (!hash.addData(&file) || expected != hash.result())
            return {};
        return QString::fromLatin1(expected.toHex());
    }

  public:
    struct Result {
        qint64 bytes = 0, removed = 0;
        bool skipped = true;
    };
    inline static std::atomic<quint64> revision{0};
    explicit PreviewStore(QString base, QString directory = {}) {
        if (base.isEmpty())
            base = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
        root = QDir(base).absoluteFilePath("mvs-v2");
        state = directory.isEmpty()
                    ? QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) +
                          "/preview-ledger"
                    : directory;
        ledger = state + "/" +
                 QString::fromLatin1(
                     QCryptographicHash::hash(root.toCaseFolded().toUtf8(), QCryptographicHash::Sha256)
                         .toHex()) +
                 ".json";
    }
    Result update(qint64 limit, QSet<QString> protectedSources, QString folder = {}, QString source = {},
                  bool created = false, quint64 generation = 0) const {
        Result result;
        if (!plain(QFileInfo(root)) || !QDir().mkpath(state) || !plain(QFileInfo(state)))
            return result;
        QLockFile guard(state + "/writer.lock");
        guard.setStaleLockTime(0);
        if (!guard.tryLock(1000))
            return result;
        // A second application instance may be using a different project.
        static QTemporaryFile session(state + "/session-XXXXXX");
        if (!session.isOpen() && !session.open())
            return result;
        bool single = QDir(state).entryList({"session-*"}, QDir::Files).size() == 1;
        QJsonObject records;
        QFile f(ledger);
        if (f.exists()) {
            if (!plain(QFileInfo(f)) || f.size() > 16 * 1024 * 1024 || !f.open(QFile::ReadOnly))
                return result;
            auto obj = QJsonDocument::fromJson(f.readAll()).object();
            if (obj["format"] != "MineVision.Preview.1")
                return result;
            records = obj["records"].toObject();
            f.close();
        }
        QString active;
        if (!folder.isEmpty()) {
            active = QFileInfo(folder).fileName();
            const auto path = packet(active);
            if (!path.isEmpty() &&
                QFileInfo(path).absolutePath() == QFileInfo(folder).absoluteFilePath()) {
                auto rec = records.value(active).toObject();
                if (created) {
                    auto sum = digest(path);
                    if (!sum.isEmpty())
                        rec = {{"digest", sum},
                               {"source", QFileInfo(source).absoluteFilePath().toCaseFolded()},
                               {"size", QFileInfo(path).size()}};
                }
                if (!rec.isEmpty()) {
                    rec["access"] = QDateTime::currentMSecsSinceEpoch();
                    records[active] = rec;
                }
            }
        }
        QMultiMap<qint64, QString> candidates;
        for (const auto &key : records.keys()) {
            auto rec = records.value(key).toObject();
            auto path = packet(key);
            if (path.isEmpty() || QFileInfo(path).size() != rec["size"].toInteger()) {
                records.remove(key);
                continue;
            }
            result.bytes += rec["size"].toInteger();
            if (single && key != active && !protectedSources.contains(rec["source"].toString()))
                candidates.insert(rec["access"].toInteger(), key);
        }
        for (const auto &key : std::as_const(candidates)) {
            if (result.bytes <= limit || generation != revision.load())
                break;
            auto path = packet(key);
            auto rec = records.value(key).toObject();
            if (path.isEmpty() || rec["digest"].toString().size() != 64 ||
                digest(path) != rec["digest"].toString() || packet(key) != path ||
                generation != revision.load() || !QFile::remove(path))
                continue;
            records.remove(key);
            result.bytes -= rec["size"].toInteger();
            result.removed += rec["size"].toInteger();
        }
        QSaveFile out(ledger);
        auto json = QJsonDocument(QJsonObject{{"format", "MineVision.Preview.1"}, {"records", records}})
                        .toJson(QJsonDocument::Compact);
        if (out.open(QFile::WriteOnly) && out.write(json) == json.size() && out.commit())
            result.skipped = !single;
        return result;
    }
};
} // namespace minevision
