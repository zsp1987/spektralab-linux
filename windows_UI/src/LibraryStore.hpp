#pragma once

#include <QString>
#include <QStringList>
#include <cstdint>
#include <vector>

namespace spk::desktop::library {

struct FolderEntry {
    QString path;
    bool recursive = true;
    bool operator==(const FolderEntry&) const = default;
};

struct PhotoRecord {
    QString path;
    QString folder;
    int importBatch = 0;
    int rating = 0;     // 0..5
    int colorLabel = 0; // 0..7
    std::int64_t captureTimestamp = 0;
    QString camera;
    int width = 0;
    int height = 0;
    float shutter = 0.0f;
    float aperture = 0.0f;
    float iso = 0.0f;
    float focalLen = 0.0f;
    bool probed = false;
    bool operator==(const PhotoRecord&) const = default;
};

struct Snapshot {
    std::vector<FolderEntry> folders;
    std::vector<PhotoRecord> photos;
    int lastImportBatch = 0;
    bool operator==(const Snapshot&) const = default;
};

bool isSupportedRawFile(const QString& path);
QStringList scanRawFolder(const QString& folderPath, bool recursive = true);

class LibraryStore final {
public:
    explicit LibraryStore(QString filePath);
    QString filePath() const { return file_path_; }
    Snapshot load() const;
    void save(const Snapshot& snapshot) const;

private:
    QString file_path_;
};

} // namespace spk::desktop::library
