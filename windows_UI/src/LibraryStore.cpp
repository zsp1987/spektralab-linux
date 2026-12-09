#include "LibraryStore.hpp"
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <algorithm>
#include <stdexcept>

namespace spk::desktop::library {
namespace {
QString canonicalClean(const QString& path) {
    const QFileInfo info(path);
    const QString c = info.canonicalFilePath();
    return QDir::cleanPath(c.isEmpty() ? info.absoluteFilePath() : c);
}
bool hasHiddenSegment(const QString& root, const QString& path) {
    const QString rel = QDir(root).relativeFilePath(path);
    const QStringList parts = rel.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (const QString& part : parts) {
        if (part.startsWith(QLatin1Char('.')) || part == QStringLiteral("CaptureOne"))
            return true;
    }
    return false;
}
} // namespace

bool isSupportedRawFile(const QString& path) {
    static const QSet<QString> kExts{
        QStringLiteral("arw"), QStringLiteral("nef"), QStringLiteral("nrw"), QStringLiteral("dng"),
        QStringLiteral("cr2"), QStringLiteral("cr3"), QStringLiteral("crw"), QStringLiteral("raf"),
        QStringLiteral("rw2"), QStringLiteral("orf"), QStringLiteral("pef"), QStringLiteral("srw"),
        QStringLiteral("rwl"), QStringLiteral("iiq"), QStringLiteral("3fr"), QStringLiteral("mrw"),
        QStringLiteral("x3f")
    };
    const QString ext = QFileInfo(path).suffix().toLower();
    return kExts.contains(ext);
}

QStringList scanRawFolder(const QString& folderPath, bool recursive) {
    const QFileInfo rootInfo(folderPath);
    if (!rootInfo.exists() || !rootInfo.isDir())
        return {};
    const QString root = canonicalClean(folderPath);
    QStringList results;
    QSet<QString> seen;

    const auto flags = recursive
        ? QDirIterator::Subdirectories
        : QDirIterator::NoIteratorFlags;
    QDirIterator it(root, QDir::Files | QDir::Readable | QDir::NoDotAndDotDot, flags);
    while (it.hasNext()) {
        const QString file = it.next();
        if (hasHiddenSegment(root, file))
            continue;
        if (!isSupportedRawFile(file))
            continue;
        const QString clean = canonicalClean(file);
        if (!seen.contains(clean)) {
            seen.insert(clean);
            results.push_back(clean);
        }
    }
    std::sort(results.begin(), results.end());
    return results;
}

LibraryStore::LibraryStore(QString filePath) : file_path_(QDir::cleanPath(std::move(filePath))) {}

Snapshot LibraryStore::load() const {
    Snapshot snapshot;
    if (file_path_.isEmpty()) return snapshot;
    QFile file(file_path_);
    if (!file.exists() || !file.open(QIODevice::ReadOnly)) return snapshot;
    const QByteArray bytes = file.read(32 * 1024 * 1024);
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return snapshot;
    const QJsonObject root = doc.object();
    if (root.value(QStringLiteral("format")).toString() != QStringLiteral("SpektraLab.Linux.Library"))
        return snapshot;
    if (root.value(QStringLiteral("version")).toInt() != 1)
        return snapshot;

    snapshot.lastImportBatch = std::max(0, root.value(QStringLiteral("lastImportBatch")).toInt(0));

    const QJsonArray folders = root.value(QStringLiteral("folders")).toArray();
    for (const auto& entryVal : folders) {
        if (!entryVal.isObject()) continue;
        const QJsonObject obj = entryVal.toObject();
        const QString p = obj.value(QStringLiteral("path")).toString();
        if (p.isEmpty()) continue;
        snapshot.folders.push_back({QDir::cleanPath(p), obj.value(QStringLiteral("recursive")).toBool(true)});
    }

    const QJsonArray photos = root.value(QStringLiteral("photos")).toArray();
    for (const auto& photoVal : photos) {
        if (!photoVal.isObject()) continue;
        const QJsonObject obj = photoVal.toObject();
        PhotoRecord rec;
        rec.path = obj.value(QStringLiteral("path")).toString();
        if (rec.path.isEmpty()) continue;
        rec.folder = obj.value(QStringLiteral("folder")).toString();
        rec.importBatch = std::max(0, obj.value(QStringLiteral("importBatch")).toInt(0));
        rec.rating = std::clamp(obj.value(QStringLiteral("rating")).toInt(0), 0, 5);
        rec.colorLabel = std::clamp(obj.value(QStringLiteral("colorLabel")).toInt(0), 0, 7);
        rec.captureTimestamp = static_cast<std::int64_t>(obj.value(QStringLiteral("captureTimestamp")).toDouble(0.0));
        rec.camera = obj.value(QStringLiteral("camera")).toString();
        rec.width = std::max(0, obj.value(QStringLiteral("width")).toInt(0));
        rec.height = std::max(0, obj.value(QStringLiteral("height")).toInt(0));
        rec.shutter = static_cast<float>(obj.value(QStringLiteral("shutter")).toDouble(0.0));
        rec.aperture = static_cast<float>(obj.value(QStringLiteral("aperture")).toDouble(0.0));
        rec.iso = static_cast<float>(obj.value(QStringLiteral("iso")).toDouble(0.0));
        rec.focalLen = static_cast<float>(obj.value(QStringLiteral("focalLen")).toDouble(0.0));
        rec.probed = obj.value(QStringLiteral("probed")).toBool(false);
        snapshot.photos.push_back(std::move(rec));
    }
    return snapshot;
}

void LibraryStore::save(const Snapshot& snapshot) const {
    if (file_path_.isEmpty()) return;
    const QFileInfo info(file_path_);
    if (!QDir().mkpath(info.absolutePath()))
        throw std::runtime_error("Cannot create library metadata folder");

    QJsonArray folders;
    for (const auto& f : snapshot.folders) {
        folders.append(QJsonObject{
            {QStringLiteral("path"), f.path},
            {QStringLiteral("recursive"), f.recursive}
        });
    }

    QJsonArray photos;
    for (const auto& p : snapshot.photos) {
        photos.append(QJsonObject{
            {QStringLiteral("path"), p.path},
            {QStringLiteral("folder"), p.folder},
            {QStringLiteral("importBatch"), p.importBatch},
            {QStringLiteral("rating"), p.rating},
            {QStringLiteral("colorLabel"), p.colorLabel},
            {QStringLiteral("captureTimestamp"), static_cast<double>(p.captureTimestamp)},
            {QStringLiteral("camera"), p.camera},
            {QStringLiteral("width"), p.width},
            {QStringLiteral("height"), p.height},
            {QStringLiteral("shutter"), static_cast<double>(p.shutter)},
            {QStringLiteral("aperture"), static_cast<double>(p.aperture)},
            {QStringLiteral("iso"), static_cast<double>(p.iso)},
            {QStringLiteral("focalLen"), static_cast<double>(p.focalLen)},
            {QStringLiteral("probed"), p.probed}
        });
    }

    const QJsonObject root{
        {QStringLiteral("format"), QStringLiteral("SpektraLab.Linux.Library")},
        {QStringLiteral("version"), 1},
        {QStringLiteral("lastImportBatch"), snapshot.lastImportBatch},
        {QStringLiteral("folders"), folders},
        {QStringLiteral("photos"), photos}
    };
    const QByteArray bytes = QJsonDocument(root).toJson(QJsonDocument::Compact);

    QSaveFile file(file_path_);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
        throw std::runtime_error(std::string("Cannot save library index: ") + file.errorString().toStdString());
}

} // namespace spk::desktop::library
