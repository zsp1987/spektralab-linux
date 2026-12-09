#pragma once

#include "ThumbnailCache.hpp"
#include <QQuickImageProvider>
#include <memory>

namespace spk::desktop {

class ThumbnailProvider final : public QQuickImageProvider {
public:
    explicit ThumbnailProvider(std::shared_ptr<ThumbnailCache> cache);
    QImage requestImage(const QString& id, QSize* size, const QSize& requestedSize) override;

private:
    std::shared_ptr<ThumbnailCache> cache_;
};

} // namespace spk::desktop
