#include "ThumbnailCache.hpp"
#include <QMutexLocker>

namespace spk::desktop {

void ThumbnailCache::setEmbedded(const QString& key, const QImage& image) {
    if (key.isEmpty() || image.isNull()) return;
    QMutexLocker lock(&mutex_);
    embedded_.insert(key, image);
}

void ThumbnailCache::setDeveloped(const QString& key, const QImage& image) {
    if (key.isEmpty()) return;
    QMutexLocker lock(&mutex_);
    if (image.isNull())
        developed_.remove(key);
    else
        developed_.insert(key, image);
}

void ThumbnailCache::clearDeveloped(const QString& key) {
    if (key.isEmpty()) return;
    QMutexLocker lock(&mutex_);
    developed_.remove(key);
}

void ThumbnailCache::remove(const QString& key) {
    if (key.isEmpty()) return;
    QMutexLocker lock(&mutex_);
    developed_.remove(key);
    embedded_.remove(key);
}

QImage ThumbnailCache::get(const QString& key) const {
    QMutexLocker lock(&mutex_);
    if (const auto it = developed_.constFind(key); it != developed_.cend() && !it->isNull())
        return *it;
    if (const auto it = embedded_.constFind(key); it != embedded_.cend() && !it->isNull())
        return *it;
    return {};
}

} // namespace spk::desktop
