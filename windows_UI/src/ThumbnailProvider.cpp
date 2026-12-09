#include "ThumbnailProvider.hpp"
#include <QColor>

namespace spk::desktop {

ThumbnailProvider::ThumbnailProvider(std::shared_ptr<ThumbnailCache> cache)
    : QQuickImageProvider(QQuickImageProvider::Image), cache_(std::move(cache)) {}

QImage ThumbnailProvider::requestImage(const QString& id, QSize* size, const QSize& requestedSize) {
    const qsizetype q = id.indexOf(QLatin1Char('?'));
    const QString key = q >= 0 ? id.left(q) : id;
    QImage result = cache_ ? cache_->get(key) : QImage{};
    if (result.isNull()) {
        result = QImage(4, 3, QImage::Format_RGB32);
        result.fill(QColor(0x28, 0x28, 0x26));
    } else if (requestedSize.isValid() && !requestedSize.isEmpty()) {
        result = result.scaled(requestedSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    if (size) *size = result.size();
    return result;
}

} // namespace spk::desktop
