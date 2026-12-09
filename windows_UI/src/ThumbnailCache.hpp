#pragma once

#include <QHash>
#include <QImage>
#include <QMutex>
#include <QString>

namespace spk::desktop {

class ThumbnailCache final {
public:
    void setEmbedded(const QString& key, const QImage& image);
    void setDeveloped(const QString& key, const QImage& image);
    void clearDeveloped(const QString& key);
    void remove(const QString& key);
    QImage get(const QString& key) const;

private:
    mutable QMutex mutex_;
    QHash<QString, QImage> developed_;
    QHash<QString, QImage> embedded_;
};

} // namespace spk::desktop
