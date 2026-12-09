#pragma once
#include "desktop/preview_host.hpp"
#include "FrameOutput.hpp"
#include "EditStore.hpp"
#include "LibraryStore.hpp"
#include "ThumbnailCache.hpp"
#include <QImage>
#include <QObject>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>

class PreviewController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool ready READ ready NOTIFY stateChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)
    Q_PROPERTY(bool hasFrame READ hasFrame NOTIFY frameChanged)
    Q_PROPERTY(bool failed READ failed NOTIFY stateChanged)
    Q_PROPERTY(bool dirty READ dirty NOTIFY settingsChanged)
    Q_PROPERTY(bool settingsEditable READ settingsEditable NOTIFY stateChanged)
    Q_PROPERTY(bool filmIsPositive READ filmIsPositive NOTIFY settingsChanged)
    Q_PROPERTY(QString status READ status NOTIFY stateChanged)
    Q_PROPERTY(QString fileName READ fileName NOTIFY frameChanged)
    Q_PROPERTY(QUrl sourceFolder READ sourceFolder NOTIFY frameChanged)
    Q_PROPERTY(QImage previewImage READ previewImage NOTIFY frameChanged)
    Q_PROPERTY(QVariantMap metadata READ metadata NOTIFY frameChanged)
    Q_PROPERTY(QVariantList films READ films NOTIFY catalogChanged)
    Q_PROPERTY(QVariantList papers READ papers NOTIFY catalogChanged)
    Q_PROPERTY(int filmIndex READ filmIndex WRITE setFilmIndex NOTIFY settingsChanged)
    Q_PROPERTY(int paperIndex READ paperIndex WRITE setPaperIndex NOTIFY settingsChanged)
    Q_PROPERTY(int decodeMode READ decodeMode WRITE setDecodeMode NOTIFY settingsChanged)
    Q_PROPERTY(double exposureEv READ exposureEv WRITE setExposureEv NOTIFY settingsChanged)
    Q_PROPERTY(QVariantMap adjustments READ adjustments NOTIFY settingsChanged)
    Q_PROPERTY(QVariantMap dateBack READ dateBack NOTIFY settingsChanged)
    Q_PROPERTY(QVariantList libraryItems READ libraryItems NOTIFY libraryChanged)
    Q_PROPERTY(QVariantList filteredLibraryItems READ filteredLibraryItems NOTIFY libraryChanged)
    Q_PROPERTY(QVariantList libraryFolders READ libraryFolders NOTIFY libraryChanged)
    Q_PROPERTY(QVariantMap libraryCounts READ libraryCounts NOTIFY libraryChanged)
    Q_PROPERTY(QString activeCollection READ activeCollection WRITE setActiveCollection NOTIFY libraryChanged)
    Q_PROPERTY(QString searchQuery READ searchQuery WRITE setSearchQuery NOTIFY libraryChanged)
    Q_PROPERTY(int ratingFilter READ ratingFilter WRITE setRatingFilter NOTIFY libraryChanged)
    Q_PROPERTY(int colorFilter READ colorFilter WRITE setColorFilter NOTIFY libraryChanged)
    Q_PROPERTY(QString sortBy READ sortBy WRITE setSortBy NOTIFY libraryChanged)
    Q_PROPERTY(bool sortAsc READ sortAsc WRITE setSortAsc NOTIFY libraryChanged)
    Q_PROPERTY(bool probing READ probing NOTIFY stateChanged)
    Q_PROPERTY(QString probeStatus READ probeStatus NOTIFY stateChanged)
    Q_PROPERTY(int activeIndex READ activeIndex NOTIFY libraryChanged)
    Q_PROPERTY(int selectedCount READ selectedCount NOTIFY libraryChanged)
    Q_PROPERTY(QImage uncroppedImage READ uncroppedImage NOTIFY frameChanged)
    Q_PROPERTY(QRectF cropRect READ cropRect WRITE setCropRect NOTIFY geometryChanged)
    Q_PROPERTY(bool batchExporting READ batchExporting NOTIFY stateChanged)
    Q_PROPERTY(int batchProgress READ batchProgress NOTIFY stateChanged)
    Q_PROPERTY(int batchTotal READ batchTotal NOTIFY stateChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY historyChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY historyChanged)
    Q_PROPERTY(QString persistenceWarning READ persistenceWarning NOTIFY stateChanged)
    Q_PROPERTY(QString savedStatus READ savedStatus NOTIFY stateChanged)
    Q_PROPERTY(int quarterTurns READ quarterTurns NOTIFY geometryChanged)
    Q_PROPERTY(bool flipHorizontal READ flipHorizontal NOTIFY geometryChanged)
    Q_PROPERTY(bool flipVertical READ flipVertical NOTIFY geometryChanged)
    Q_PROPERTY(double straightenDegrees READ straightenDegrees NOTIFY geometryChanged)
public:
    using ImageFactory=std::function<QImage(const spk::desktop::FramePtr&)>;
    explicit PreviewController(std::filesystem::path resources, QObject* parent=nullptr,
                               ImageFactory imageFactory={}, QString editDirectory={},
                               bool persistentLibrary=false);
    static QImage imageFromFrame(const spk::desktop::FramePtr&);
    ~PreviewController() override;

    std::shared_ptr<spk::desktop::ThumbnailCache> thumbnailCache() const { return thumb_cache_; }

    bool ready() const { return ready_; }
    bool busy() const { return busy_; }
    bool hasFrame() const { return bool(frame_); }
    bool failed() const { return failed_; }
    bool dirty() const;
    bool settingsEditable() const { return ready_&&!dialog_open_&&(!busy_||active_operation_=="render"); }
    bool filmIsPositive() const;
    QString status() const { return status_; }
    QString fileName() const;
    QUrl sourceFolder() const;
    QImage previewImage() const { return image_; }
    QVariantMap metadata() const;
    QVariantList films() const { return films_; }
    QVariantList papers() const { return papers_; }
    int filmIndex() const { return film_index_; }
    int paperIndex() const { return paper_index_; }
    int decodeMode() const { return decode_mode_; }
    double exposureEv() const { return exposure_ev_; }
    QVariantMap adjustments() const;
    QVariantMap dateBack() const;
    QVariantList libraryItems() const;
    QVariantList filteredLibraryItems() const;
    QVariantList libraryFolders() const;
    QVariantMap libraryCounts() const;
    QString activeCollection() const { return active_collection_; }
    QString searchQuery() const { return search_query_; }
    int ratingFilter() const { return rating_filter_; }
    int colorFilter() const { return color_filter_; }
    QString sortBy() const { return sort_by_; }
    bool sortAsc() const { return sort_asc_; }
    bool probing() const { return probing_; }
    QString probeStatus() const;
    int activeIndex() const { return active_index_; }
    int selectedCount() const;
    QImage uncroppedImage() const { return full_image_; }
    QRectF cropRect() const { return geometry_.crop; }
    int quarterTurns() const { return geometry_.quarterTurns; }
    bool flipHorizontal() const { return geometry_.flipHorizontal; }
    bool flipVertical() const { return geometry_.flipVertical; }
    double straightenDegrees() const { return geometry_.straightenDegrees; }
    bool canUndo() const;
    bool canRedo() const;
    QString persistenceWarning() const;
    QString savedStatus() const;
    bool batchExporting() const { return busy_ && active_operation_=="batch-export"; }
    int batchProgress() const { return batch_progress_; }
    int batchTotal() const { return batch_total_; }
    void setFilmIndex(int value);
    void setPaperIndex(int value);
    void setDecodeMode(int value);
    void setExposureEv(double value);
    void setActiveCollection(const QString& value);
    void setSearchQuery(const QString& value);
    void setRatingFilter(int value);
    void setColorFilter(int value);
    void setSortBy(const QString& value);
    void setSortAsc(bool value);
    spk::desktop::FramePtr frame() const { return frame_; }
    Q_INVOKABLE void openRaw(const QUrl& path);
    Q_INVOKABLE void openFiles(const QVariantList& urls);
    Q_INVOKABLE void importFolder(const QUrl& folderUrl, bool recursive=true);
    Q_INVOKABLE void rescanFolder(const QString& folderPath);
    Q_INVOKABLE void removeFolderFromLibrary(const QString& folderPath);
    Q_INVOKABLE void selectImage(int index);
    Q_INVOKABLE void setItemSelected(int index, bool selected);
    Q_INVOKABLE void selectOnly(int index);
    Q_INVOKABLE void selectRange(int fromVisibleRow, int toVisibleRow);
    Q_INVOKABLE void selectAllPhotos(bool selected);
    Q_INVOKABLE void setPhotoRating(int index, int rating);
    Q_INVOKABLE void setSelectedRating(int rating);
    Q_INVOKABLE void setPhotoColorLabel(int index, int label);
    Q_INVOKABLE void setSelectedColorLabel(int label);
    Q_INVOKABLE void removeSelectedFromLibrary();
    Q_INVOKABLE void clearLibraryFilters();
    Q_INVOKABLE void syncSelectedSettings(bool includeCrop=false);
    Q_INVOKABLE void setAdjustment(const QString& name, const QVariant& value);
    Q_INVOKABLE void setDateBackField(const QString& key, const QVariant& value);
    Q_INVOKABLE void setCropRect(const QRectF& crop);
    Q_INVOKABLE void resetCrop();
    Q_INVOKABLE void setCropAspect(double ratio);
    Q_INVOKABLE void rotateClockwise();
    Q_INVOKABLE void rotateCounterClockwise();
    Q_INVOKABLE void setFlipHorizontal(bool value);
    Q_INVOKABLE void setFlipVertical(bool value);
    Q_INVOKABLE void setStraightenDegrees(double value);
    Q_INVOKABLE void resetGeometry();
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    Q_INVOKABLE void beginEditGesture(const QString& key);
    Q_INVOKABLE void endEditGesture();
    Q_INVOKABLE void flushEdits();
    Q_INVOKABLE void apply();
    Q_INVOKABLE void exportTiff(const QUrl& path);
    Q_INVOKABLE void exportImage(const QUrl& path, int format, int quality, int maxLongEdge);
    Q_INVOKABLE void exportBatch(const QUrl& folder, int format, int quality, int maxLongEdge);
    Q_INVOKABLE void cancelExport();
    Q_INVOKABLE void resetSettings();
    Q_INVOKABLE void setDialogOpen(bool open);
signals:
    void stateChanged();
    void catalogChanged();
    void settingsChanged();
    void frameChanged();
    void sourceOpened();
    void libraryChanged();
    void geometryChanged();
    void historyChanged();
    void initialized(bool success);
    void operationFinished(const QString& operation, bool success);
private:
    struct Reply {
        quint64 generation=0;
        quint64 settings_revision=0;
        QString operation, error;
        QString message;
        int library_index=-1;
        spk::desktop::output::Geometry geometry;
        spk::desktop::FramePtr frame;
        spk::desktop::Catalog catalog;
    };
    struct ProbeTask {
        QString canonicalPath;
        QString thumbKey;
    };
    struct ProbeResult {
        QString canonicalPath;
        QString thumbKey;
        std::int64_t captureTimestamp=0;
        QString camera;
        int width=0, height=0;
        float shutter=0.0f, aperture=0.0f, iso=0.0f, focalLen=0.0f;
        QImage thumb;
        bool ok=false;
    };
    using Job = std::function<Reply(spk::desktop::PreviewHost&)>;
    void workerLoop(std::filesystem::path resources);
    void probeLoop();
    void enqueueProbe(const QString& canonicalPath, const QString& thumbKey);
    void applyProbeResult(ProbeResult result);
    void deliver(Reply reply);
    void accept(Reply reply);
    void submit(Job job, QString status, QString operation);
    spk::desktop::RenderSettings settings() const;
    void restoreSettings();
    void loadSettings(const spk::desktop::RenderSettings&, spk::desktop::DecodeMode,
                      const spk::desktop::editing::DateBackConfig& dateBack={});
    void saveActiveSettings(bool recordHistory=false);
    void setGeometry(const spk::desktop::output::Geometry&,const QString& editKey={});
    spk::desktop::editing::State currentState() const;
    void restoreHistory(bool redo);
    void scheduleSave();
    void scheduleLibrarySave();
    void saveLibraryNow();
    void loadPersistedLibrary();
    void updateThumbnail();
    int addFile(const QUrl& url, const QString& folderRoot={}, int importBatch=0, bool notify=true);
    int importFolderInternal(const QString& folderPath, bool recursive, bool setCollection);
    void openItem(int index);
    void changed(const QString& editKey={});
    void schedulePreview();
    std::int64_t activeCaptureTimestamp() const;
    qint64 activeMtimeMs() const;
    std::vector<int> visibleIndices() const;
    bool ready_=false, busy_=true, failed_=false;
    QString status_=QStringLiteral("正在启动渲染引擎…");
    QVariantList films_, papers_;
    spk::desktop::Catalog catalog_;
    int film_index_=0, paper_index_=0, decode_mode_=0;
    double exposure_ev_=0;
    spk::desktop::FramePtr frame_;
    QImage image_;
    QImage full_image_;
    spk::desktop::output::Geometry geometry_;
    spk::desktop::editing::DateBackConfig date_back_;
    spk::desktop::RenderSettings extra_settings_;
    struct LibraryItem {
        QUrl url;
        QString canonicalPath;
        QString thumbKey;
        QString folder;
        int importBatch=0;
        int rating=0;
        int colorLabel=0;
        std::int64_t captureTimestamp=0;
        qint64 mtimeMs=0;
        QString camera;
        int width=0, height=0;
        float shutter=0.0f, aperture=0.0f, iso=0.0f, focalLen=0.0f;
        bool probed=false;
        int thumbRev=0;
        spk::desktop::RenderSettings settings;
        spk::desktop::DecodeMode mode=spk::desktop::DecodeMode::compatible16;
        spk::desktop::output::Geometry geometry;
        spk::desktop::editing::DateBackConfig dateBack;
        QImage thumbnail;
        QString error;
        bool selected=true;
        std::vector<spk::desktop::editing::State> undo,redo;
        bool pending_save=false,save_blocked=false,has_stored=false;
        QString save_warning;
    };
    static spk::desktop::editing::State itemState(const LibraryItem&);
    void recordEdit(LibraryItem&,const spk::desktop::editing::State& before);
    std::vector<LibraryItem> library_;
    std::vector<spk::desktop::library::FolderEntry> folders_;
    int last_import_batch_=0;
    QString active_collection_=QStringLiteral("all");
    QString search_query_;
    int rating_filter_=-1;
    int color_filter_=-1;
    QString sort_by_=QStringLiteral("date");
    bool sort_asc_=false;
    int active_index_=-1;
    std::filesystem::path resources_;
    spk::desktop::editing::Store edit_store_;
    bool persistent_library_=false;
    spk::desktop::library::LibraryStore library_store_;
    std::shared_ptr<spk::desktop::ThumbnailCache> thumb_cache_;
    QTimer save_timer_;
    QTimer library_save_timer_;
    int gesture_index_=-1;
    QString gesture_key_;
    bool gesture_recorded_=false;
    std::vector<spk::desktop::editing::State> gesture_redo_;
    int batch_progress_=0, batch_total_=0;
    std::shared_ptr<std::atomic_bool> cancel_batch_;
    ImageFactory image_factory_;
    quint64 generation_=0;
    quint64 settings_revision_=0;
    QString active_operation_;
    QTimer auto_apply_;
    bool dialog_open_=false;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<Job> jobs_;
    bool stopping_=false;
    std::thread worker_;
    std::mutex probe_mutex_;
    std::condition_variable probe_wake_;
    std::deque<ProbeTask> probe_queue_;
    bool probe_stopping_=false;
    bool probing_=false;
    int probe_done_=0, probe_total_=0;
    std::thread probe_worker_;
};
