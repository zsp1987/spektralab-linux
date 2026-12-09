#include "PreviewController.hpp"
#include "io/raw_decoder.hpp"
#include <QBuffer>
#include <QColorSpace>
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QMetaObject>
#include <QSet>
#include <QStandardPaths>
#include <QTransform>
#include <algorithm>
#include <cmath>

namespace {
namespace desktop=spk::desktop;
namespace output=desktop::output;
namespace editing=desktop::editing;
namespace library=desktop::library;
QString text(const std::string& s) { return QString::fromUtf8(s.data(),qsizetype(s.size())); }
std::filesystem::path nativePath(const QString& text) {
#ifdef _WIN32
    return std::filesystem::path(text.toStdWString());
#else
    return std::filesystem::path(text.toStdString());
#endif
}
QString pathText(const std::filesystem::path& p) {
#ifdef _WIN32
    return QString::fromStdWString(p.wstring());
#else
    return QString::fromStdString(p.string());
#endif
}
std::filesystem::path path(const QUrl& u) { return nativePath(u.toLocalFile()); }
QString canonicalClean(const QString& p) {
    const QFileInfo info(p);
    const QString c=info.canonicalFilePath();
    return QDir::cleanPath(c.isEmpty()?info.absoluteFilePath():c);
}
QString makeThumbKey(const QString& canonicalPath) {
    return QString::fromLatin1(QCryptographicHash::hash(canonicalPath.toUtf8(),QCryptographicHash::Sha256).toHex());
}
QVariantList list(const std::vector<desktop::Stock>& stocks) {
    QVariantList result;
    for(const auto& s:stocks) result.push_back(QVariantMap{{"id",text(s.id)},{"name",text(s.label)},{"positive",s.is_positive}});
    return result;
}
bool sameSettings(desktop::RenderSettings a, desktop::RenderSettings b) {
    const bool exposure=std::abs(a.print_exposure-b.print_exposure)<1e-12;
    a.print_exposure=b.print_exposure;
    return exposure&&a==b;
}
bool sameState(const editing::State& a,const editing::State& b) {
    return sameSettings(a.settings,b.settings)&&a.mode==b.mode&&a.geometry==b.geometry&&a.dateBack==b.dateBack;
}
QImage visibleImage(const desktop::FramePtr& frame,const QImage& full,const output::Geometry& geometry) {
    if(geometry.quarterTurns==0&&!geometry.flipHorizontal&&!geometry.flipVertical&&geometry.straightenDegrees==0)
        return output::displayImage(full,geometry.crop);
    return output::displayFrame(frame,geometry);
}
output::ExportOptions exportOptions(int format,int quality,int maxEdge) {
    if(format<0||format>3||quality<1||quality>100||maxEdge<0||maxEdge>100000)
        throw std::runtime_error("Invalid export options");
    return {static_cast<output::Format>(format),quality,maxEdge};
}
QImage applyRawOrientation(QImage img, int flip) {
    if (img.isNull()) return img;
    QTransform tx;
    switch (flip) {
    case 2: tx.scale(-1, 1); break;
    case 3: tx.rotate(180); break;
    case 4: tx.scale(1, -1); break;
    case 5: tx.rotate(270); tx.scale(-1, 1); break;
    case 6: tx.rotate(90); break;
    case 7: tx.rotate(90); tx.scale(-1, 1); break;
    case 8: tx.rotate(270); break;
    default: return img;
    }
    return img.transformed(tx, Qt::SmoothTransformation);
}
QImage decodeProbeThumbnail(const spk::io::RawProbe& probe) {
    if (probe.thumb_bytes.empty()) return {};
    QImage img;
    if (probe.thumb_is_jpeg) {
        QByteArray bytes = QByteArray::fromRawData(
            reinterpret_cast<const char*>(probe.thumb_bytes.data()),
            qsizetype(probe.thumb_bytes.size()));
        QBuffer buf(&bytes);
        buf.open(QIODevice::ReadOnly);
        QImageReader reader(&buf, "jpeg");
        reader.setAutoTransform(true);
        img = reader.read();
        if (!img.isNull() && reader.transformation() == QImageIOHandler::TransformationNone && probe.raw_flip != 0)
            img = applyRawOrientation(std::move(img), probe.raw_flip);
    } else if (probe.thumb_width > 0 && probe.thumb_height > 0) {
        const auto fmt = probe.thumb_colors == 3 ? QImage::Format_RGB888 : QImage::Format_Grayscale8;
        QImage view(probe.thumb_bytes.data(), int(probe.thumb_width), int(probe.thumb_height),
                    qsizetype(probe.thumb_width) * int(probe.thumb_colors), fmt);
        img = applyRawOrientation(view.copy(), probe.raw_flip);
    }
    if (img.isNull()) return {};
    if (img.width() > 360 || img.height() > 360)
        img = img.scaled(360, 360, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    return img;
}
QString formatExposureSummary(float shutter, float aperture, float iso, float focalLen) {
    QStringList parts;
    if (focalLen > 0.0f) parts << QStringLiteral("%1 mm").arg(std::round(focalLen));
    if (aperture > 0.0f) parts << QStringLiteral("f/%1").arg(double(aperture), 0, 'f', aperture >= 10.0f ? 0 : 1);
    if (shutter > 0.0f) {
        if (shutter < 0.5f) parts << QStringLiteral("1/%1 s").arg(std::max(1L, std::lround(1.0 / double(shutter))));
        else parts << QStringLiteral("%1 s").arg(double(shutter), 0, 'f', 1);
    }
    if (iso > 0.0f) parts << QStringLiteral("ISO %1").arg(std::lround(iso));
    return parts.join(QStringLiteral(" · "));
}
}
QImage PreviewController::imageFromFrame(const desktop::FramePtr& frame) {
    // QImage is implicitly shared; the cleanup holder keeps the independently
    // owned engine result and its display bytes alive on the scene-graph side.
    auto held=std::make_unique<desktop::FramePtr>(frame);
    QImage image(frame->bgra8.data(),int(frame->width()),int(frame->height()),
                 qsizetype(frame->width())*4,QImage::Format_ARGB32,
                 [](void* p){delete static_cast<desktop::FramePtr*>(p);},held.get());
    if(image.isNull()) throw std::runtime_error("Cannot create the display image");
    held.release();
    image.setColorSpace(QColorSpace::SRgb);
    return image;
}

PreviewController::PreviewController(std::filesystem::path resources,QObject* parent,ImageFactory factory,
                                     QString editDirectory,bool persistentLibrary)
    :QObject(parent),resources_(resources),
     edit_store_(editDirectory.isEmpty()?QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)+"/Edits":editDirectory),
     persistent_library_(persistentLibrary),
     library_store_(persistentLibrary
         ? (editDirectory.isEmpty()
             ? QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)+"/library.json"
             : QDir(editDirectory).filePath("../library.json"))
         : QString{}),
     thumb_cache_(std::make_shared<desktop::ThumbnailCache>()),
     image_factory_(factory?std::move(factory):ImageFactory(imageFromFrame)) {
    auto_apply_.setSingleShot(true);auto_apply_.setInterval(180);
    connect(&auto_apply_,&QTimer::timeout,this,[this]{if(dirty())apply();});
    save_timer_.setSingleShot(true);save_timer_.setInterval(350);
    connect(&save_timer_,&QTimer::timeout,this,&PreviewController::flushEdits);
    library_save_timer_.setSingleShot(true);library_save_timer_.setInterval(500);
    connect(&library_save_timer_,&QTimer::timeout,this,&PreviewController::saveLibraryNow);
    worker_=std::thread([this,resources=std::move(resources)]{workerLoop(resources);});
    probe_worker_=std::thread([this]{probeLoop();});
}
PreviewController::~PreviewController() {
    auto_apply_.stop();
    library_save_timer_.stop();
    endEditGesture();flushEdits();
    saveLibraryNow();
    if(cancel_batch_)cancel_batch_->store(true);
    ++generation_;
    {std::lock_guard lock(mutex_);stopping_=true;jobs_.clear();}
    wake_.notify_one();
    if(worker_.joinable()) worker_.join();
    {std::lock_guard lock(probe_mutex_);probe_stopping_=true;probe_queue_.clear();}
    probe_wake_.notify_one();
    if(probe_worker_.joinable()) probe_worker_.join();
}
void PreviewController::workerLoop(std::filesystem::path resources) {
    std::unique_ptr<desktop::PreviewHost> host;
    Reply init;init.operation="init";
    try {host=std::make_unique<desktop::PreviewHost>(resources);init.catalog=host->catalog();}
    catch(const std::exception& e){init.error=text(e.what());}
    deliver(std::move(init));
    if(!host)return;
    for(;;) {
        Job job;
        {std::unique_lock lock(mutex_);wake_.wait(lock,[&]{return stopping_||!jobs_.empty();});
         if(stopping_)break;job=std::move(jobs_.front());jobs_.pop_front();}
        deliver(job(*host));
    }
}
void PreviewController::probeLoop() {
    for(;;) {
        ProbeTask task;
        {
            std::unique_lock lock(probe_mutex_);
            probe_wake_.wait(lock,[&]{return probe_stopping_||!probe_queue_.empty();});
            if(probe_stopping_)break;
            task=std::move(probe_queue_.front());
            probe_queue_.pop_front();
        }
        ProbeResult res;
        res.canonicalPath=task.canonicalPath;
        res.thumbKey=task.thumbKey;
        spk::io::RawProbe rawProbe;
        std::string error;
        if(spk::io::probe_raw_header_and_thumb(nativePath(task.canonicalPath),rawProbe,error)) {
            res.ok=true;
            res.captureTimestamp=rawProbe.timestamp;
            res.camera=text(rawProbe.make+" "+rawProbe.model).trimmed();
            res.width=int(rawProbe.width);
            res.height=int(rawProbe.height);
            res.shutter=rawProbe.shutter;
            res.aperture=rawProbe.aperture;
            res.iso=rawProbe.iso_speed;
            res.focalLen=rawProbe.focal_len;
            res.thumb=decodeProbeThumbnail(rawProbe);
        }
        QMetaObject::invokeMethod(this,[this,res=std::move(res)]() mutable {
            applyProbeResult(std::move(res));
        },Qt::QueuedConnection);
    }
}
void PreviewController::enqueueProbe(const QString& canonicalPath,const QString& thumbKey) {
    {
        std::lock_guard lock(probe_mutex_);
        probe_queue_.push_back({canonicalPath,thumbKey});
        ++probe_total_;
        probing_=true;
    }
    probe_wake_.notify_one();
}
void PreviewController::applyProbeResult(ProbeResult res) {
    {
        std::lock_guard lock(probe_mutex_);
        ++probe_done_;
        if(probe_queue_.empty()&&probe_done_>=probe_total_) {
            probing_=false;
            probe_done_=0;
            probe_total_=0;
        }
    }
    if(res.ok&&!res.thumb.isNull()&&thumb_cache_)
        thumb_cache_->setEmbedded(res.thumbKey,res.thumb);
    bool touchedActive=false;
    bool updated=false;
    for(int i=0;i<int(library_.size());++i) {
        auto& item=library_[i];
        if(item.canonicalPath!=res.canonicalPath)continue;
        item.probed=true;
        if(res.ok) {
            if(item.captureTimestamp<=0&&res.captureTimestamp>0)item.captureTimestamp=res.captureTimestamp;
            if(item.camera.isEmpty())item.camera=res.camera;
            if(item.width<=0)item.width=res.width;
            if(item.height<=0)item.height=res.height;
            if(item.shutter<=0.0f)item.shutter=res.shutter;
            if(item.aperture<=0.0f)item.aperture=res.aperture;
            if(item.iso<=0.0f)item.iso=res.iso;
            if(item.focalLen<=0.0f)item.focalLen=res.focalLen;
            if(!res.thumb.isNull())++item.thumbRev;
        }
        if(i==active_index_)touchedActive=true;
        updated=true;
    }
    if(updated) {
        scheduleLibrarySave();
        emit libraryChanged();
        if(touchedActive)emit settingsChanged();
    }
    emit stateChanged();
}
void PreviewController::deliver(Reply reply) {
    QMetaObject::invokeMethod(this,[this,reply=std::move(reply)]() mutable {accept(std::move(reply));},Qt::QueuedConnection);
}
void PreviewController::submit(Job job,QString status,QString operation) {
    auto_apply_.stop();active_operation_=std::move(operation);
    busy_=true;failed_=false;status_=std::move(status);emit stateChanged();emit historyChanged();
    {std::lock_guard lock(mutex_);jobs_.push_back(std::move(job));}
    wake_.notify_one();
}
void PreviewController::accept(Reply reply) {
    if(reply.generation!=generation_)return; // a retired generation never replaces the canvas
    const bool superseded=reply.operation=="render"&&reply.settings_revision!=settings_revision_;
    busy_=false;active_operation_.clear();failed_=!superseded&&!reply.error.isEmpty();
    if(superseded) {
        // The worker may finish an earlier choice after the next click. Keep
        // both the displayed frame and the newest desired controls; never flash
        // the retired result or restore its settings over the user's last edit.
        status_=dirty()?QStringLiteral("正在更新预览…"):QStringLiteral("预览已是当前选择");
    } else if(failed_) {
        status_=reply.error;
        if(frame_&&reply.operation!="export"&&reply.operation!="batch-export")restoreSettings();
    } else if(reply.operation=="init") {
        ready_=true;catalog_=std::move(reply.catalog);films_=list(catalog_.films);papers_=list(catalog_.papers);
        restoreSettings();emit catalogChanged();
        loadPersistedLibrary();
        status_=library_.empty()?QStringLiteral("就绪 · 导入 RAW 或文件夹开始"):QStringLiteral("就绪 · 图库已加载 %1 张照片").arg(library_.size());
    } else if(reply.frame) {
        // Allocate the presentation wrapper before publishing any new UI state.
        try {
            auto next=image_factory_(reply.frame);
            if(next.isNull())throw std::runtime_error("Cannot create the display image");
            const auto geometry=reply.operation=="open"?reply.geometry:geometry_;
            auto visible=visibleImage(reply.frame,next,geometry);
            frame_=std::move(reply.frame);full_image_=std::move(next);image_=std::move(visible);
            geometry_=geometry;
            if(reply.operation=="open")active_index_=reply.library_index;
            if(active_index_>=0&&active_index_<int(library_.size())) {
                auto& active=library_[active_index_];
                if(frame_->metadata.timestamp>0)active.captureTimestamp=frame_->metadata.timestamp;
                if(active.camera.isEmpty())active.camera=text(frame_->metadata.make+" "+frame_->metadata.model).trimmed();
                if(active.width<=0)active.width=int(frame_->width());
                if(active.height<=0)active.height=int(frame_->height());
                if(active.shutter<=0.0f)active.shutter=frame_->metadata.shutter;
                if(active.aperture<=0.0f)active.aperture=frame_->metadata.aperture;
                if(active.iso<=0.0f)active.iso=frame_->metadata.iso_speed;
                if(active.focalLen<=0.0f)active.focalLen=frame_->metadata.focal_len;
                active.probed=true;
                scheduleLibrarySave();
            }
        }
        catch(const std::exception& e){failed_=true;status_=text(e.what());if(frame_)restoreSettings();}
        if(!failed_) {
            restoreSettings();
            updateThumbnail();
            status_=QStringLiteral("渲染完成 %1 秒%2")
                .arg(frame_->timings.render_ms/1000,0,'f',2)
                .arg(frame_->reprint()?QStringLiteral(" · 已复用胶片"):QString());
            emit frameChanged();emit geometryChanged();if(reply.operation=="open")emit sourceOpened();
        }
    } else if(reply.operation=="export") status_=QStringLiteral("已导出当前画面");
    else if(reply.operation=="batch-export")status_=reply.message;
    if(failed_&&reply.operation=="open"&&reply.library_index>=0&&reply.library_index<int(library_.size()))
        library_[reply.library_index].error=status_;
    if(failed_&&reply.operation!="export"&&reply.operation!="batch-export"&&active_index_>=0){
        auto& history=library_[active_index_].undo;
        while(!history.empty()&&sameState(history.back(),currentState()))history.pop_back();
    }
    if(reply.operation=="batch-export")cancel_batch_.reset();
    emit libraryChanged();
    emit historyChanged();
    emit stateChanged();
    if(reply.operation=="init")emit initialized(!failed_);
    else emit operationFinished(reply.operation,!failed_);
    // Export holds an immutable displayed frame. An edit made just before it
    // began still needs applying, including after an overwrite refusal.
    if((superseded||reply.operation=="export"||reply.operation=="batch-export")&&!busy_)schedulePreview();
}
std::int64_t PreviewController::activeCaptureTimestamp() const {
    if(active_index_>=0&&active_index_<int(library_.size())&&library_[active_index_].captureTimestamp>0)
        return library_[active_index_].captureTimestamp;
    if(frame_&&frame_->metadata.timestamp>0)return frame_->metadata.timestamp;
    return 0;
}
qint64 PreviewController::activeMtimeMs() const {
    if(active_index_>=0&&active_index_<int(library_.size()))
        return library_[active_index_].mtimeMs;
    return 0;
}
desktop::RenderSettings PreviewController::settings() const {
    desktop::RenderSettings s=extra_settings_;
    if(film_index_>=0&&std::size_t(film_index_)<catalog_.films.size())s.film_stock=catalog_.films[film_index_].id;
    if(paper_index_>=0&&std::size_t(paper_index_)<catalog_.papers.size())s.print_stock=catalog_.papers[paper_index_].id;
    s.print_exposure=std::exp2(-exposure_ev_);
    editing::applyDateBackToSettings(s,date_back_,activeCaptureTimestamp(),activeMtimeMs());
    return s;
}
void PreviewController::restoreSettings() {
    const auto s=frame_?frame_->settings:desktop::RenderSettings{};
    const auto mode=frame_?frame_->decode_mode:desktop::DecodeMode::compatible16;
    const auto db=active_index_>=0&&active_index_<int(library_.size())
        ? library_[active_index_].dateBack : editing::DateBackConfig{};
    loadSettings(s,mode,db);
    saveActiveSettings();
}
void PreviewController::loadSettings(const desktop::RenderSettings& s,desktop::DecodeMode mode,
                                     const editing::DateBackConfig& dateBack) {
    extra_settings_=s;
    date_back_=dateBack;
    for(std::size_t i=0;i<catalog_.films.size();++i)if(catalog_.films[i].id==s.film_stock)film_index_=int(i);
    for(std::size_t i=0;i<catalog_.papers.size();++i)if(catalog_.papers[i].id==s.print_stock)paper_index_=int(i);
    exposure_ev_=-std::log2(s.print_exposure);
    decode_mode_=mode==desktop::DecodeMode::headroom?1:0;
    emit settingsChanged();
}
bool PreviewController::dirty() const {
    if(!frame_)return false;
    return !sameSettings(settings(),frame_->settings)||
        decode_mode_!=(frame_->decode_mode==desktop::DecodeMode::headroom?1:0);
}
bool PreviewController::filmIsPositive() const {
    return film_index_>=0&&std::size_t(film_index_)<catalog_.films.size()&&catalog_.films[film_index_].is_positive;
}
QString PreviewController::fileName() const {return frame_?pathText(frame_->source.filename()):QString();}
QUrl PreviewController::sourceFolder() const {return frame_?QUrl::fromLocalFile(pathText(frame_->source.parent_path())):QUrl();}
QVariantMap PreviewController::metadata() const {
    if(!frame_)return {};
    return {{"width",image_.width()},{"height",image_.height()},
        {"sourceWidth",frame_->width()},{"sourceHeight",frame_->height()},
        {"camera",text(frame_->metadata.make+" "+frame_->metadata.model).trimmed()},
        {"captureDate",editing::formatCaptureDateTime(activeCaptureTimestamp(),activeMtimeMs())},
        {"exposureSummary",formatExposureSummary(frame_->metadata.shutter,frame_->metadata.aperture,
                                                 frame_->metadata.iso_speed,frame_->metadata.focal_len)},
        {"decodeMs",frame_->timings.decode_ms},{"renderMs",frame_->timings.render_ms},
        {"totalMs",frame_->timings.total_ms},{"cached",frame_->reprint()},{"scanFilm",frame_->scan_film},
        {"mode",frame_->decode_mode==desktop::DecodeMode::headroom?"headroom":"compatible16"}};
}
QVariantMap PreviewController::dateBack() const {
    const auto ts=activeCaptureTimestamp();
    const auto mtime=activeMtimeMs();
    return {
        {"active",date_back_.active},
        {"source",date_back_.source},
        {"format",date_back_.format},
        {"manualDate",date_back_.manualDate},
        {"manualTime",date_back_.manualTime},
        {"customText",date_back_.customText},
        {"style",date_back_.style},
        {"corner",date_back_.corner},
        {"size",date_back_.size},
        {"exposureEv",date_back_.exposureEv},
        {"insetX",date_back_.insetX},
        {"insetY",date_back_.insetY},
        {"previewText",editing::formatDateBackText(date_back_,ts,mtime)},
        {"metadataDateText",editing::formatCaptureDateTime(ts,mtime)}
    };
}
void PreviewController::setDateBackField(const QString& key,const QVariant& value) {
    if(!settingsEditable())return;
    auto next=date_back_;
    if(key=="active")next.active=value.toBool();
    else if(key=="source"){
        const QString v=value.toString();if(v!="metadata"&&v!="manual")return;
        next.source=v;
        if(v=="manual"&&next.manualDate.isEmpty()){
            const QString dt=editing::formatCaptureDateTime(activeCaptureTimestamp(),activeMtimeMs());
            if(dt.size()>=16){next.manualDate=dt.left(10);next.manualTime=dt.mid(11,5);}
            else{const auto now=QDateTime::currentDateTime();next.manualDate=now.toString("yyyy-MM-dd");next.manualTime=now.toString("HH:mm");}
        }
    } else if(key=="format"){
        const QString v=value.toString();
        if(v!="nikon_ymd"&&v!="nikon_dot"&&v!="us_mdy"&&v!="eu_dmy"&&v!="nikon_dhm"&&v!="ymd_hm"&&v!="custom")return;
        next.format=v;
    } else if(key=="manualDate")next.manualDate=value.toString().left(32);
    else if(key=="manualTime")next.manualTime=value.toString().left(32);
    else if(key=="customText")next.customText=value.toString().left(128);
    else if(key=="style"){
        const QString v=value.toString();if(v!="lcd"&&v!="dots")return;
        next.style=v;
    } else if(key=="corner"){
        const QString v=value.toString();if(v!="br"&&v!="bl"&&v!="tr"&&v!="tl")return;
        next.corner=v;
    } else {
        bool ok=false;const double v=value.toDouble(&ok);if(!ok||!std::isfinite(v))return;
        if(key=="size"){if(v<0.4||v>3.0)return;next.size=v;}
        else if(key=="exposureEv"){if(v<-2.0||v>8.0)return;next.exposureEv=v;}
        else if(key=="insetX"){if(v<0.0||v>30.0)return;next.insetX=v;}
        else if(key=="insetY"){if(v<0.0||v>30.0)return;next.insetY=v;}
        else return;
    }
    if(next==date_back_)return;
    date_back_=next;
    changed("dateBack."+key);
}
void PreviewController::schedulePreview(){if(!dialog_open_&&gesture_key_!="straightenDegrees"&&frame_&&dirty()&&!auto_apply_.isActive())auto_apply_.start();}
void PreviewController::setDialogOpen(bool open){
    if(dialog_open_==open)return;
    dialog_open_=open;
    if(open){endEditGesture();auto_apply_.stop();}else schedulePreview();
    emit stateChanged();emit historyChanged();
}
void PreviewController::changed(const QString& editKey){
    if(gesture_index_>=0&&gesture_key_!=editKey)endEditGesture();
    saveActiveSettings(true);
    ++settings_revision_;auto_apply_.stop();schedulePreview();
    if(frame_)status_=QStringLiteral("正在更新预览…");
    failed_=false;emit settingsChanged();emit stateChanged();
}
void PreviewController::setFilmIndex(int v){if(!settingsEditable()||v<0||v>=films_.size()||v==film_index_)return;film_index_=v;changed("filmIndex");}
void PreviewController::setPaperIndex(int v){if(!settingsEditable()||filmIsPositive()||v<0||v>=papers_.size()||v==paper_index_)return;paper_index_=v;changed("paperIndex");}
void PreviewController::setDecodeMode(int v){if(!settingsEditable()||v<0||v>1||v==decode_mode_)return;decode_mode_=v;changed("decodeMode");}
void PreviewController::setExposureEv(double v){if(!settingsEditable()||filmIsPositive()||!std::isfinite(v)||v< -2||v>2||v==exposure_ev_)return;exposure_ev_=v;changed("exposureEv");}
void PreviewController::resetSettings(){if(!settingsEditable())return;loadSettings({},desktop::DecodeMode::compatible16,{});changed();}
void PreviewController::openRaw(const QUrl& url) {
    // Changing sources and exporting remain single flight. Parameter edits
    // can be coalesced during a render, but cannot retarget an in-flight open.
    if(!ready_||busy_||!url.isLocalFile())return;
    saveActiveSettings();
    const int index=addFile(url,{},last_import_batch_+1,true);if(index<0)return;
    // A known photo restores its own saved settings. A genuinely new photo
    // still starts with the current preset; opening never overwrites a sidecar.
    openItem(index);
}
void PreviewController::openItem(int index) {
    endEditGesture();
    auto item=library_.at(index);const auto p=path(item.url);
    const auto gen=++generation_;
    submit([p,item,gen,index](auto& host){
        Reply r;r.generation=gen;r.operation="open";r.library_index=index;r.geometry=item.geometry;
        auto settingsToOpen=item.settings;
        if(item.dateBack.active) {
            std::int64_t ts=item.captureTimestamp;
            if(ts<=0&&item.dateBack.source=="metadata") {
                spk::io::RawProbe probe;std::string perr;
                if(spk::io::probe_raw_header_and_thumb(p,probe,perr)&&probe.timestamp>0)ts=probe.timestamp;
            }
            editing::applyDateBackToSettings(settingsToOpen,item.dateBack,ts,item.mtimeMs);
        }
        try{r.frame=host.open_raw(p,item.mode,settingsToOpen);}catch(const std::exception& e){r.error=text(e.what());}
        return r;
    },QStringLiteral("正在解码并渲染 RAW…"),"open");
}
void PreviewController::apply() {
    if(!frame_||busy_||dialog_open_)return;
    const auto s=settings();const auto shown=frame_;const auto gen=++generation_;const auto revision=settings_revision_;
    const auto mode=decode_mode_?desktop::DecodeMode::headroom:desktop::DecodeMode::compatible16;
    submit([s,shown,gen,revision,mode](auto& host){Reply r;r.generation=gen;r.settings_revision=revision;r.operation="render";
        try {
            // Publication can fail after a successful worker open (for example,
            // a display allocation failure). Reconcile against the image the
            // user is actually editing before reusing the worker's session.
            const auto active=host.current();
            r.frame=active&&active->source==shown->source&&active->decode_mode==mode
                ?host.render(s):host.open_raw(shown->source,mode,s);
        }catch(const std::exception& e){r.error=text(e.what());}return r;},QStringLiteral("正在更新胶片效果…"),"render");
}
void PreviewController::exportTiff(const QUrl& url) {
    exportImage(url,0,95,0);
}
void PreviewController::exportImage(const QUrl& url,int format,int quality,int maxLongEdge) {
    if(!frame_||busy_||!url.isLocalFile())return;
    const auto p=path(url);const auto held=frame_;const auto gen=++generation_;const auto geometry=geometry_;const auto resources=resources_;
    submit([p,held,gen,geometry,resources,format,quality,maxLongEdge](auto&){Reply r;r.generation=gen;r.operation="export";
        try{output::exportFrame(held,p,geometry,exportOptions(format,quality,maxLongEdge),resources);}catch(const std::exception& e){r.error=text(e.what());}return r;},QStringLiteral("正在导出当前画面…"),"export");
}

QVariantMap PreviewController::adjustments() const {
    const auto& s=extra_settings_;
    return {{"filmExposureEv",s.film_exposure_ev},{"filmFormatMm",s.film_format_mm},
        {"grainActive",s.grain_active},{"grainAmount",s.grain_amount},
        {"halationActive",s.halation_active},{"halationAmount",s.halation_amount},
        {"glareActive",s.glare_active},{"glareAmount",s.glare_amount},
        {"yFilterShift",s.y_filter_shift},{"mFilterShift",s.m_filter_shift}};
}
void PreviewController::setAdjustment(const QString& name,const QVariant& value) {
    if(!settingsEditable())return;
    auto next=extra_settings_;
    if(name=="grainActive")next.grain_active=value.toBool();
    else if(name=="halationActive")next.halation_active=value.toBool();
    else if(name=="glareActive")next.glare_active=value.toBool();
    else {
        bool ok=false;const double v=value.toDouble(&ok);if(!ok||!std::isfinite(v))return;
        double* field=nullptr;double low=0,high=0;
        if(name=="filmExposureEv"){field=&next.film_exposure_ev;low=-8;high=8;}
        else if(name=="filmFormatMm"){field=&next.film_format_mm;low=4;high=200;}
        else if(name=="grainAmount"){field=&next.grain_amount;high=2;}
        else if(name=="halationAmount"){field=&next.halation_amount;high=4;}
        else if(name=="glareAmount"){field=&next.glare_amount;high=30;}
        else if(name=="yFilterShift"){field=&next.y_filter_shift;low=-1;high=1;}
        else if(name=="mFilterShift"){field=&next.m_filter_shift;low=-1;high=1;}
        else return;
        if(v<low||v>high)return;*field=v;
    }
    if(next==extra_settings_)return;
    extra_settings_=next;changed(name);
}
QVariantList PreviewController::libraryItems() const {
    QVariantList result;
    for(int i=0;i<int(library_.size());++i) {
        const auto& item=library_[i];
        result.push_back(QVariantMap{
            {"index",i},
            {"name",QFileInfo(item.canonicalPath).fileName()},
            {"path",item.canonicalPath},
            {"folder",item.folder},
            {"url",item.url},
            {"thumbKey",item.thumbKey},
            {"thumbRev",item.thumbRev},
            {"thumbnail",item.thumbnail},
            {"active",i==active_index_},
            {"selected",item.selected},
            {"rating",item.rating},
            {"colorLabel",item.colorLabel},
            {"captureTimestamp",static_cast<qint64>(item.captureTimestamp)},
            {"captureDate",editing::formatCaptureDateTime(item.captureTimestamp,item.mtimeMs)},
            {"camera",item.camera},
            {"width",item.width},
            {"height",item.height},
            {"exposureSummary",formatExposureSummary(item.shutter,item.aperture,item.iso,item.focalLen)},
            {"edited",item.has_stored||item.pending_save},
            {"error",item.error}
        });
    }
    return result;
}
std::vector<int> PreviewController::visibleIndices() const {
    std::vector<int> indices;
    const QString query=search_query_.trimmed().toCaseFolded();
    for(int i=0;i<int(library_.size());++i) {
        const auto& item=library_[i];
        if(active_collection_=="recent"&&item.importBatch!=last_import_batch_)continue;
        else if(active_collection_=="edited"&&!(item.has_stored||item.pending_save))continue;
        else if(active_collection_.startsWith("folder:")){
            const QString target=active_collection_.mid(7);
            if(item.folder!=target&&!item.canonicalPath.startsWith(target+"/"))continue;
        }
        if(rating_filter_==0&&item.rating!=0)continue;
        if(rating_filter_>0&&item.rating<rating_filter_)continue;
        if(color_filter_>=0&&item.colorLabel!=color_filter_)continue;
        if(!query.isEmpty()&&!QFileInfo(item.canonicalPath).fileName().toCaseFolded().contains(query))continue;
        indices.push_back(i);
    }
    std::sort(indices.begin(),indices.end(),[&](int a,int b){
        const auto& ia=library_[a];
        const auto& ib=library_[b];
        int cmp=0;
        if(sort_by_=="name") {
            cmp=QFileInfo(ia.canonicalPath).fileName().compare(QFileInfo(ib.canonicalPath).fileName(),Qt::CaseInsensitive);
        } else if(sort_by_=="rating") {
            cmp=(ia.rating<ib.rating)?-1:(ia.rating>ib.rating?1:0);
        } else if(sort_by_=="imported") {
            cmp=(ia.importBatch<ib.importBatch)?-1:(ia.importBatch>ib.importBatch?1:0);
        } else {
            const qint64 ta=ia.captureTimestamp>0?qint64(ia.captureTimestamp)*1000:ia.mtimeMs;
            const qint64 tb=ib.captureTimestamp>0?qint64(ib.captureTimestamp)*1000:ib.mtimeMs;
            cmp=(ta<tb)?-1:(ta>tb?1:0);
        }
        if(cmp==0)cmp=a<b?-1:1;
        return sort_asc_?(cmp<0):(cmp>0);
    });
    return indices;
}
QVariantList PreviewController::filteredLibraryItems() const {
    const auto indices=visibleIndices();
    QVariantList result;
    result.reserve(qsizetype(indices.size()));
    for(int idx:indices) {
        const auto& item=library_[idx];
        result.push_back(QVariantMap{
            {"index",idx},
            {"name",QFileInfo(item.canonicalPath).fileName()},
            {"path",item.canonicalPath},
            {"folder",item.folder},
            {"url",item.url},
            {"thumbKey",item.thumbKey},
            {"thumbRev",item.thumbRev},
            {"active",idx==active_index_},
            {"selected",item.selected},
            {"rating",item.rating},
            {"colorLabel",item.colorLabel},
            {"captureTimestamp",static_cast<qint64>(item.captureTimestamp)},
            {"captureDate",editing::formatCaptureDateTime(item.captureTimestamp,item.mtimeMs)},
            {"camera",item.camera},
            {"width",item.width},
            {"height",item.height},
            {"exposureSummary",formatExposureSummary(item.shutter,item.aperture,item.iso,item.focalLen)},
            {"edited",item.has_stored||item.pending_save},
            {"error",item.error}
        });
    }
    return result;
}
QVariantList PreviewController::libraryFolders() const {
    QVariantList out;
    for(const auto& f:folders_) {
        int count=0;
        for(const auto& item:library_)
            if(item.folder==f.path||item.canonicalPath.startsWith(f.path+"/"))++count;
        out.push_back(QVariantMap{
            {"path",f.path},
            {"name",QFileInfo(f.path).fileName().isEmpty()?f.path:QFileInfo(f.path).fileName()},
            {"recursive",f.recursive},
            {"count",count}
        });
    }
    return out;
}
QVariantMap PreviewController::libraryCounts() const {
    int recent=0,edited=0;
    for(const auto& item:library_) {
        if(last_import_batch_>0&&item.importBatch==last_import_batch_)++recent;
        if(item.has_stored||item.pending_save)++edited;
    }
    return {{"all",int(library_.size())},{"recent",recent},{"edited",edited}};
}
QString PreviewController::probeStatus() const {
    if(!probing_)return {};
    return QStringLiteral("正在读取缩略图与 EXIF (%1/%2)…").arg(probe_done_).arg(probe_total_);
}
void PreviewController::setActiveCollection(const QString& value) {
    if(active_collection_==value)return;
    active_collection_=value;emit libraryChanged();
}
void PreviewController::setSearchQuery(const QString& value) {
    if(search_query_==value)return;
    search_query_=value;emit libraryChanged();
}
void PreviewController::setRatingFilter(int value) {
    const int clamped=std::clamp(value,-1,5);
    if(rating_filter_==clamped)return;
    rating_filter_=clamped;emit libraryChanged();
}
void PreviewController::setColorFilter(int value) {
    const int clamped=std::clamp(value,-1,7);
    if(color_filter_==clamped)return;
    color_filter_=clamped;emit libraryChanged();
}
void PreviewController::setSortBy(const QString& value) {
    if(value!="date"&&value!="name"&&value!="rating"&&value!="imported")return;
    if(sort_by_==value)return;
    sort_by_=value;emit libraryChanged();
}
void PreviewController::setSortAsc(bool value) {
    if(sort_asc_==value)return;
    sort_asc_=value;emit libraryChanged();
}
void PreviewController::clearLibraryFilters() {
    search_query_.clear();rating_filter_=-1;color_filter_=-1;emit libraryChanged();
}
int PreviewController::selectedCount() const {
    int count=0;for(const auto& item:library_)count+=item.selected;return count;
}
void PreviewController::saveActiveSettings(bool recordHistory) {
    if(active_index_<0||active_index_>=int(library_.size()))return;
    auto& item=library_[active_index_];const auto desired=settings();
    const auto mode=decode_mode_?desktop::DecodeMode::headroom:desktop::DecodeMode::compatible16;
    // A saved pending edit has no rendered thumbnail yet. Do not let the
    // strip present an older look as if it represented the new settings.
    const bool changed=!sameSettings(item.settings,desired)||item.mode!=mode||
        item.geometry!=geometry_||item.dateBack!=date_back_;
    if(changed){
        if(recordHistory)recordEdit(item,itemState(item));
        item.thumbnail={};item.pending_save=true;
        if(thumb_cache_)thumb_cache_->clearDeveloped(item.thumbKey);
        ++item.thumbRev;
    }
    item.settings=desired;item.mode=mode;
    item.geometry=geometry_;
    item.dateBack=date_back_;
    if(changed){scheduleSave();scheduleLibrarySave();emit libraryChanged();emit historyChanged();}
}
void PreviewController::updateThumbnail() {
    if(active_index_<0||active_index_>=int(library_.size()))return;
    auto& item=library_[active_index_];
    item.thumbnail=dirty()?QImage{}:image_.scaled(240,180,Qt::KeepAspectRatio,Qt::SmoothTransformation);
    if(thumb_cache_) {
        if(item.thumbnail.isNull())thumb_cache_->clearDeveloped(item.thumbKey);
        else thumb_cache_->setDeveloped(item.thumbKey,item.thumbnail);
    }
    ++item.thumbRev;
    item.error.clear();emit libraryChanged();
}
int PreviewController::addFile(const QUrl& url,const QString& folderRoot,int importBatch,bool notify) {
    if(!url.isLocalFile())return -1;
    const QFileInfo info(url.toLocalFile());
    if(!info.isFile())return -1;
    const QString canonical=canonicalClean(info.absoluteFilePath());
    const auto local=QUrl::fromLocalFile(canonical);
    for(int i=0;i<int(library_.size());++i) {
        if(library_[i].canonicalPath.compare(canonical,Qt::CaseInsensitive)==0) {
            if(library_[i].folder.isEmpty()&&!folderRoot.isEmpty()){library_[i].folder=folderRoot;scheduleLibrarySave();}
            return i;
        }
    }
    LibraryItem item;
    item.url=local;
    item.canonicalPath=canonical;
    item.thumbKey=makeThumbKey(canonical);
    item.folder=folderRoot.isEmpty()?canonicalClean(info.absolutePath()):folderRoot;
    item.importBatch=importBatch>0?importBatch:++last_import_batch_;
    last_import_batch_=std::max(last_import_batch_,item.importBatch);
    item.mtimeMs=info.lastModified().toMSecsSinceEpoch();
    item.settings=settings();
    item.mode=decode_mode_?desktop::DecodeMode::headroom:desktop::DecodeMode::compatible16;
    item.dateBack=date_back_;
    const auto stored=edit_store_.load(local,catalog_);
    item.save_blocked=stored.blocked;item.save_warning=stored.warning;
    if(stored.state){
        item.settings=stored.state->settings;
        item.mode=stored.state->mode;
        item.geometry=stored.state->geometry;
        item.dateBack=stored.state->dateBack;
        item.has_stored=true;
    }
    library_.push_back(std::move(item));
    const int idx=int(library_.size())-1;
    enqueueProbe(library_[idx].canonicalPath,library_[idx].thumbKey);
    scheduleLibrarySave();
    if(notify)emit libraryChanged();
    return idx;
}
int PreviewController::importFolderInternal(const QString& folderPath,bool recursive,bool setCollection) {
    const QString cleanFolder=canonicalClean(folderPath);
    const QFileInfo dirInfo(cleanFolder);
    if(!dirInfo.exists()||!dirInfo.isDir())return 0;

    bool foundFolder=false;
    for(auto& f:folders_) {
        if(f.path==cleanFolder){f.recursive=recursive;foundFolder=true;break;}
    }
    if(!foundFolder)folders_.push_back({cleanFolder,recursive});

    const QStringList files=library::scanRawFolder(cleanFolder,recursive);
    const int batch=++last_import_batch_;
    int added=0;
    for(const QString& file:files) {
        const int before=int(library_.size());
        addFile(QUrl::fromLocalFile(file),cleanFolder,batch,false);
        if(int(library_.size())>before)++added;
    }
    if(setCollection)active_collection_=QStringLiteral("folder:")+cleanFolder;
    scheduleLibrarySave();
    emit libraryChanged();
    emit stateChanged();
    return added;
}
void PreviewController::importFolder(const QUrl& folderUrl,bool recursive) {
    if(!ready_||!folderUrl.isLocalFile())return;
    const QString clean=canonicalClean(folderUrl.toLocalFile());
    const int added=importFolderInternal(clean,recursive,true);
    status_=added>0
        ? QStringLiteral("已导入文件夹：%1 张新照片").arg(added)
        : QStringLiteral("文件夹扫描完成，未发现新的 RAW 照片");
    emit stateChanged();
}
void PreviewController::rescanFolder(const QString& folderPath) {
    if(!ready_)return;
    bool recursive=true;
    for(const auto& f:folders_)if(f.path==folderPath){recursive=f.recursive;break;}
    const int added=importFolderInternal(folderPath,recursive,false);
    status_=added>0
        ? QStringLiteral("重新扫描完成：新增 %1 张照片").arg(added)
        : QStringLiteral("重新扫描完成：无新增照片");
    emit stateChanged();
}
void PreviewController::removeFolderFromLibrary(const QString& folderPath) {
    if(busy_||dialog_open_)return;
    const QString clean=canonicalClean(folderPath);
    folders_.erase(std::remove_if(folders_.begin(),folders_.end(),[&](const auto& f){return f.path==clean;}),folders_.end());
    QString activePath=(active_index_>=0&&active_index_<int(library_.size()))?library_[active_index_].canonicalPath:QString{};
    library_.erase(std::remove_if(library_.begin(),library_.end(),[&](const auto& item){
        const bool match=item.folder==clean||item.canonicalPath.startsWith(clean+"/");
        if(match&&thumb_cache_)thumb_cache_->remove(item.thumbKey);
        return match;
    }),library_.end());
    active_index_=-1;
    if(!activePath.isEmpty()){
        for(int i=0;i<int(library_.size());++i)if(library_[i].canonicalPath==activePath){active_index_=i;break;}
    }
    if(active_collection_==QStringLiteral("folder:")+clean)active_collection_=QStringLiteral("all");
    scheduleLibrarySave();
    emit libraryChanged();
    emit stateChanged();
}
void PreviewController::openFiles(const QVariantList& urls) {
    if(!ready_||busy_)return;
    saveActiveSettings();
    const int batch=++last_import_batch_;
    int firstFile=-1;
    int folderAdded=0;
    for(const auto& entry:urls) {
        const QUrl u=entry.toUrl();
        if(!u.isLocalFile())continue;
        const QFileInfo info(u.toLocalFile());
        if(info.isDir()) {
            folderAdded+=importFolderInternal(info.absoluteFilePath(),true,true);
        } else {
            const int index=addFile(u,{},batch,false);
            if(firstFile<0&&index>=0)firstFile=index;
        }
    }
    emit libraryChanged();
    if(firstFile>=0)openItem(firstFile);
    else if(folderAdded>0) {
        status_=QStringLiteral("已导入文件夹：%1 张新照片").arg(folderAdded);
        emit stateChanged();
    }
}
void PreviewController::selectImage(int index) {
    if(!ready_||busy_||dialog_open_||index<0||index>=int(library_.size())||index==active_index_)return;
    saveActiveSettings();openItem(index);
}
void PreviewController::setItemSelected(int index,bool selected) {
    if(busy_||dialog_open_||index<0||index>=int(library_.size()))return;
    library_[index].selected=selected;emit libraryChanged();
}
void PreviewController::selectOnly(int index) {
    if(busy_||dialog_open_||index<0||index>=int(library_.size()))return;
    for(int i=0;i<int(library_.size());++i)library_[i].selected=(i==index);
    emit libraryChanged();
}
void PreviewController::selectRange(int fromVisibleRow,int toVisibleRow) {
    if(busy_||dialog_open_)return;
    const auto vis=visibleIndices();
    if(vis.empty())return;
    const int lo=std::clamp(std::min(fromVisibleRow,toVisibleRow),0,int(vis.size())-1);
    const int hi=std::clamp(std::max(fromVisibleRow,toVisibleRow),0,int(vis.size())-1);
    for(auto& item:library_)item.selected=false;
    for(int r=lo;r<=hi;++r)library_[vis[r]].selected=true;
    emit libraryChanged();
}
void PreviewController::selectAllPhotos(bool selected) {
    if(busy_||dialog_open_)return;
    for(auto& item:library_)item.selected=selected;emit libraryChanged();
}
void PreviewController::setPhotoRating(int index,int rating) {
    if(index<0||index>=int(library_.size()))return;
    const int clamped=std::clamp(rating,0,5);
    if(library_[index].rating==clamped)return;
    library_[index].rating=clamped;
    scheduleLibrarySave();emit libraryChanged();
}
void PreviewController::setSelectedRating(int rating) {
    const int clamped=std::clamp(rating,0,5);
    bool any=false;
    for(auto& item:library_)if(item.selected&&item.rating!=clamped){item.rating=clamped;any=true;}
    if(any){scheduleLibrarySave();emit libraryChanged();}
}
void PreviewController::setPhotoColorLabel(int index,int label) {
    if(index<0||index>=int(library_.size()))return;
    const int clamped=std::clamp(label,0,7);
    if(library_[index].colorLabel==clamped)return;
    library_[index].colorLabel=clamped;
    scheduleLibrarySave();emit libraryChanged();
}
void PreviewController::setSelectedColorLabel(int label) {
    const int clamped=std::clamp(label,0,7);
    bool any=false;
    for(auto& item:library_)if(item.selected&&item.colorLabel!=clamped){item.colorLabel=clamped;any=true;}
    if(any){scheduleLibrarySave();emit libraryChanged();}
}
void PreviewController::removeSelectedFromLibrary() {
    if(busy_||dialog_open_)return;
    const QString activePath=(active_index_>=0&&active_index_<int(library_.size()))?library_[active_index_].canonicalPath:QString{};
    library_.erase(std::remove_if(library_.begin(),library_.end(),[&](const auto& item){
        if(item.selected&&thumb_cache_)thumb_cache_->remove(item.thumbKey);
        return item.selected;
    }),library_.end());
    active_index_=-1;
    if(!activePath.isEmpty()){
        for(int i=0;i<int(library_.size());++i)if(library_[i].canonicalPath==activePath){active_index_=i;break;}
    }
    scheduleLibrarySave();emit libraryChanged();emit stateChanged();
}
void PreviewController::syncSelectedSettings(bool includeCrop) {
    if(!frame_||busy_||dialog_open_)return;
    saveActiveSettings();int count=0;
    for(int i=0;i<int(library_.size());++i)if(i!=active_index_&&library_[i].selected){
        auto& item=library_[i];auto next=currentState();
        if(!includeCrop)next.geometry=item.geometry;
        editing::applyDateBackToSettings(next.settings,next.dateBack,item.captureTimestamp,item.mtimeMs);
        if(sameState(itemState(item),next))continue;
        // Each recipient owns its own undo history, just like its settings.
        item.undo.push_back(itemState(item));if(item.undo.size()>64)item.undo.erase(item.undo.begin());item.redo.clear();
        item.settings=next.settings;item.mode=next.mode;item.geometry=next.geometry;item.dateBack=next.dateBack;
        item.pending_save=true;item.thumbnail={};item.error.clear();
        if(thumb_cache_)thumb_cache_->clearDeveloped(item.thumbKey);
        ++item.thumbRev;
        ++count;
    }
    status_=QStringLiteral("已将当前参数同步至 %1 张照片%2").arg(count)
        .arg(includeCrop?QStringLiteral("（含裁切）"):QStringLiteral("（各自保留裁切）"));
    scheduleSave();scheduleLibrarySave();emit libraryChanged();emit historyChanged();emit stateChanged();
}
void PreviewController::setCropRect(const QRectF& crop) {
    auto next=geometry_;next.crop=crop;setGeometry(next,"cropRect");
}
void PreviewController::setGeometry(const output::Geometry& geometry,const QString& editKey) {
    if(!frame_||busy_||dialog_open_||geometry==geometry_)return;
    try {
        auto next=visibleImage(frame_,full_image_,geometry);
        if(gesture_index_>=0&&gesture_key_!=editKey)endEditGesture();
        image_=std::move(next);geometry_=geometry;saveActiveSettings(true);updateThumbnail();
        failed_=false;emit geometryChanged();emit frameChanged();emit stateChanged();
    } catch(const std::exception& e){failed_=true;status_=text(e.what());emit stateChanged();}
}
void PreviewController::resetCrop(){setCropRect(QRectF(0,0,1,1));}
void PreviewController::setCropAspect(double ratio) {
    if(!frame_||!std::isfinite(ratio)||ratio<0)return;
    if(ratio==0){resetCrop();return;}
    // Ratios describe the displayed result, even after a quarter turn.
    if(geometry_.quarterTurns%2)ratio=1/ratio;
    const double original=double(frame_->width())/frame_->height();
    double w=1,h=1;
    if(original>ratio)w=ratio/original;else h=original/ratio;
    setCropRect(QRectF((1-w)/2,(1-h)/2,w,h));
}
void PreviewController::cancelExport(){if(cancel_batch_)cancel_batch_->store(true);}

editing::State PreviewController::itemState(const LibraryItem& item) {
    return {item.settings,item.mode,item.geometry,item.dateBack};
}
editing::State PreviewController::currentState() const {
    return {settings(),decode_mode_?desktop::DecodeMode::headroom:desktop::DecodeMode::compatible16,geometry_,date_back_};
}
bool PreviewController::canUndo() const {
    return settingsEditable()&&active_index_>=0&&!library_[active_index_].undo.empty();
}
bool PreviewController::canRedo() const {
    return settingsEditable()&&active_index_>=0&&!library_[active_index_].redo.empty();
}
void PreviewController::recordEdit(LibraryItem& item,const editing::State& before) {
    if(gesture_index_!=active_index_||!gesture_recorded_) {
        item.undo.push_back(before);
        if(item.undo.size()>64)item.undo.erase(item.undo.begin());
        item.redo.clear();
        if(gesture_index_==active_index_)gesture_recorded_=true;
    }
}
void PreviewController::beginEditGesture(const QString& key) {
    if(!settingsEditable()||active_index_<0||key.isEmpty())return;
    endEditGesture();gesture_index_=active_index_;gesture_key_=key;gesture_recorded_=false;gesture_redo_=library_[active_index_].redo;
    if(key=="straightenDegrees")auto_apply_.stop();
}
void PreviewController::endEditGesture() {
    const bool heldGeometry=gesture_key_=="straightenDegrees";
    if(gesture_index_>=0&&gesture_index_<int(library_.size())&&gesture_recorded_) {
        auto& item=library_[gesture_index_];
        // A drag returning to its starting value is not an undo step.
        if(!item.undo.empty()&&sameState(item.undo.back(),itemState(item))){item.undo.pop_back();item.redo=std::move(gesture_redo_);}
    }
    gesture_index_=-1;gesture_key_.clear();gesture_recorded_=false;gesture_redo_.clear();emit historyChanged();
    if(heldGeometry)schedulePreview();
}
void PreviewController::undo(){restoreHistory(false);}
void PreviewController::redo(){restoreHistory(true);}
void PreviewController::restoreHistory(bool redo) {
    if(!frame_||!settingsEditable()||active_index_<0)return;
    endEditGesture();
    auto& item=library_[active_index_];auto& from=redo?item.redo:item.undo;
    auto& to=redo?item.undo:item.redo;
    if(from.empty())return;
    const auto target=from.back();
    try {
        // Prepare geometry before moving the history cursor. Allocation or
        // validation failure leaves the frame and both stacks intact.
        const bool geometryChangedNow=target.geometry!=geometry_;
        auto next=geometryChangedNow?visibleImage(frame_,full_image_,target.geometry):image_;
        to.push_back(currentState());if(to.size()>64)to.erase(to.begin());from.pop_back();
        geometry_=target.geometry;image_=std::move(next);
        loadSettings(target.settings,target.mode,target.dateBack);saveActiveSettings();
        ++settings_revision_;auto_apply_.stop();schedulePreview();updateThumbnail();
        failed_=false;status_=redo?QStringLiteral("已重做当前照片调整"):QStringLiteral("已撤销当前照片调整");
        if(geometryChangedNow){emit geometryChanged();emit frameChanged();}
        emit settingsChanged();emit stateChanged();emit historyChanged();
    }catch(const std::exception& e){failed_=true;status_=text(e.what());emit stateChanged();}
}
void PreviewController::scheduleSave() {
    save_timer_.start();emit stateChanged();
}
void PreviewController::scheduleLibrarySave() {
    if(persistent_library_)library_save_timer_.start();
}
void PreviewController::saveLibraryNow() {
    if(!persistent_library_)return;
    library::Snapshot snap;
    snap.folders=folders_;
    snap.lastImportBatch=last_import_batch_;
    snap.photos.reserve(library_.size());
    for(const auto& item:library_) {
        snap.photos.push_back({
            item.canonicalPath,item.folder,item.importBatch,item.rating,item.colorLabel,
            item.captureTimestamp,item.camera,item.width,item.height,
            item.shutter,item.aperture,item.iso,item.focalLen,item.probed
        });
    }
    try{library_store_.save(snap);}catch(...){}
}
void PreviewController::loadPersistedLibrary() {
    if(!persistent_library_)return;
    const auto snap=library_store_.load();
    folders_=snap.folders;
    last_import_batch_=snap.lastImportBatch;
    for(const auto& rec:snap.photos) {
        const QFileInfo info(rec.path);
        if(!info.exists()||!info.isFile())continue;
        const int idx=addFile(QUrl::fromLocalFile(rec.path),rec.folder,rec.importBatch>0?rec.importBatch:1,false);
        if(idx<0)continue;
        auto& item=library_[idx];
        item.rating=rec.rating;
        item.colorLabel=rec.colorLabel;
        if(rec.captureTimestamp>0)item.captureTimestamp=rec.captureTimestamp;
        if(!rec.camera.isEmpty())item.camera=rec.camera;
        if(rec.width>0)item.width=rec.width;
        if(rec.height>0)item.height=rec.height;
        if(rec.shutter>0.0f)item.shutter=rec.shutter;
        if(rec.aperture>0.0f)item.aperture=rec.aperture;
        if(rec.iso>0.0f)item.iso=rec.iso;
        if(rec.focalLen>0.0f)item.focalLen=rec.focalLen;
    }
    emit libraryChanged();
}
void PreviewController::flushEdits() {
    save_timer_.stop();
    for(auto& item:library_)if(item.pending_save&&!item.save_blocked) {
        try {edit_store_.save(item.url,itemState(item));item.pending_save=false;item.has_stored=true;item.save_warning.clear();}
        catch(const std::exception& e){item.save_warning=text(e.what());}
    }
    emit stateChanged();
}
QString PreviewController::persistenceWarning() const {
    QStringList warnings;
    for(const auto& item:library_)if(!item.save_warning.isEmpty())
        warnings.append(QFileInfo(item.url.toLocalFile()).fileName()+": "+item.save_warning);
    return warnings.join("\n");
}
QString PreviewController::savedStatus() const {
    if(!persistenceWarning().isEmpty())return QStringLiteral("部分设置未保存，请查看下方提示");
    for(const auto& item:library_)if(item.pending_save)return QStringLiteral("正在自动保存设置…");
    if(active_index_>=0&&library_[active_index_].has_stored)return QStringLiteral("当前照片设置已自动保存");
    return QStringLiteral("调整将自动保存，重新打开照片时恢复");
}
// Flips are stored in output axes. Rotating the displayed image also swaps
// those axes; without this a mirrored photo would turn the opposite way.
void PreviewController::rotateClockwise(){auto next=geometry_;next.quarterTurns=(next.quarterTurns+1)%4;std::swap(next.flipHorizontal,next.flipVertical);setGeometry(next,"quarterTurns");}
void PreviewController::rotateCounterClockwise(){auto next=geometry_;next.quarterTurns=(next.quarterTurns+3)%4;std::swap(next.flipHorizontal,next.flipVertical);setGeometry(next,"quarterTurns");}
void PreviewController::setFlipHorizontal(bool value){auto next=geometry_;next.flipHorizontal=value;setGeometry(next,"flipHorizontal");}
void PreviewController::setFlipVertical(bool value){auto next=geometry_;next.flipVertical=value;setGeometry(next,"flipVertical");}
void PreviewController::setStraightenDegrees(double value){auto next=geometry_;next.straightenDegrees=value;setGeometry(next,"straightenDegrees");}
void PreviewController::resetGeometry(){setGeometry(output::Geometry{});}

void PreviewController::exportBatch(const QUrl& folder,int format,int quality,int maxLongEdge) {
    if(!ready_||busy_||!folder.isLocalFile()||!selectedCount())return;
    saveActiveSettings();
    std::vector<LibraryItem> items;
    for(const auto& item:library_)if(item.selected)items.push_back(item);
    // Strip thumbnails from the job snapshot. Only one developed frame is
    // retained by the worker, regardless of the number of imported photos.
    for(auto& item:items)item.thumbnail={};
    const auto held=frame_;const auto resources=resources_;const auto destination=path(folder);
    const auto gen=++generation_;cancel_batch_=std::make_shared<std::atomic_bool>(false);
    const auto cancel=cancel_batch_;batch_progress_=0;batch_total_=int(items.size());
    submit([this,items=std::move(items),held,resources,destination,gen,cancel,format,quality,maxLongEdge](auto& host){
        Reply r;r.generation=gen;r.operation="batch-export";
        int done=0,skipped=0,errors=0,processed=0;QStringList details;
        try {
            const auto options=exportOptions(format,quality,maxLongEdge);
            if(!std::filesystem::is_directory(destination))throw std::runtime_error("Export destination is not a folder");
            const QString extension=format==0?".tif":format==3?".jpg":".png";
            QSet<QString> names;
            for(auto item:items) {
                if(cancel->load())break;
                const auto source=path(item.url);
                const QString stem=QFileInfo(item.url.toLocalFile()).completeBaseName();
                QString name=stem+extension;int suffix=2;
                while(names.contains(name.toCaseFolded()))name=stem+"-"+QString::number(suffix++)+extension;
                names.insert(name.toCaseFolded());
                const auto target=destination/nativePath(name);
                try {
                    if(std::filesystem::exists(target))++skipped;
                    else {
                        if(item.dateBack.active) {
                            std::int64_t ts=item.captureTimestamp;
                            if(ts<=0&&item.dateBack.source=="metadata") {
                                spk::io::RawProbe probe;std::string perr;
                                if(spk::io::probe_raw_header_and_thumb(source,probe,perr)&&probe.timestamp>0)ts=probe.timestamp;
                            }
                            editing::applyDateBackToSettings(item.settings,item.dateBack,ts,item.mtimeMs);
                        }
                        const bool useShown=held&&held->source==source&&held->decode_mode==item.mode&&sameSettings(held->settings,item.settings);
                        const auto developed=useShown?held:host.open_raw(source,item.mode,item.settings);
                        output::exportFrame(developed,target,item.geometry,options,resources);++done;
                    }
                }catch(const std::exception& e){++errors;details.append(name+": "+text(e.what()));}
                ++processed;
                QMetaObject::invokeMethod(this,[this,gen,processed]{if(generation_==gen){batch_progress_=processed;emit stateChanged();}},Qt::QueuedConnection);
            }
            r.message=QStringLiteral("%1：导出 %2 张，跳过已有 %3 张，失败 %4 张")
                .arg(cancel->load()?QStringLiteral("批量导出已取消"):QStringLiteral("批量导出完成")).arg(done).arg(skipped).arg(errors);
            if(errors)r.error=r.message+"\n"+details.join("\n");
        }catch(const std::exception& e){r.error=text(e.what());}
        return r;
    },QStringLiteral("正在批量导出…"),"batch-export");
}
