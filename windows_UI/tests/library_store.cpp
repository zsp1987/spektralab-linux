#include "EditStore.hpp"
#include "LibraryStore.hpp"
#include "desktop/preview_host.hpp"
#include "spektralab/spk_engine.h"

#include <QCoreApplication>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTime>
#include <QTimeZone>
#include <QUrl>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {

namespace editing = spk::desktop::editing;
namespace library = spk::desktop::library;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

bool createDummyFile(const QString& path, const QByteArray& content = QByteArray("RAW-DATA-SAMPLE")) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return false;
    return file.write(content) == content.size();
}

void testRawDetectionAndFolderScan() {
    require(library::isSupportedRawFile(QStringLiteral("/tmp/DSC_0001.NEF")), "Accepts uppercase .NEF");
    require(library::isSupportedRawFile(QStringLiteral("/tmp/DSC_0002.nef")), "Accepts lowercase .nef");
    require(library::isSupportedRawFile(QStringLiteral("/tmp/PFM03216.ARW")), "Accepts uppercase .ARW");
    require(library::isSupportedRawFile(QStringLiteral("/tmp/shot.dng")), "Accepts .dng");
    require(library::isSupportedRawFile(QStringLiteral("/tmp/shot.CR3")), "Accepts .CR3");
    require(library::isSupportedRawFile(QStringLiteral("/tmp/shot.raf")), "Accepts .raf");
    require(!library::isSupportedRawFile(QStringLiteral("/tmp/photo.jpg")), "Rejects .jpg");
    require(!library::isSupportedRawFile(QStringLiteral("/tmp/notes.txt")), "Rejects .txt");

    QTemporaryDir dir;
    require(dir.isValid(), "Creates temp dir for folder scan");
    require(createDummyFile(dir.filePath("a_top.NEF")), "Writes top NEF");
    require(createDummyFile(dir.filePath("b_top.arw")), "Writes top arw");
    require(createDummyFile(dir.filePath("ignore.JPG")), "Writes ignore JPG");
    require(createDummyFile(dir.filePath("sub/nested_1.DNG")), "Writes nested DNG");
    require(createDummyFile(dir.filePath("sub/deep/nested_2.cr2")), "Writes nested cr2");

    const QStringList nonRec = library::scanRawFolder(dir.path(), false);
    require(nonRec.size() == 2, "Non-recursive scan finds exactly 2 top RAWs");

    const QStringList rec = library::scanRawFolder(dir.path(), true);
    require(rec.size() == 4, "Recursive scan finds all 4 RAWs");
}

void testLibraryStoreRoundTrip() {
    QTemporaryDir dir;
    require(dir.isValid(), "Creates temp dir for LibraryStore");
    const QString storePath = dir.filePath("library.json");
    library::LibraryStore store(storePath);

    library::Snapshot snap;
    snap.lastImportBatch = 4;
    snap.folders.push_back({QStringLiteral("/photos/roll1"), true});
    snap.folders.push_back({QStringLiteral("/photos/roll2"), false});
    library::PhotoRecord p1;
    p1.path = QStringLiteral("/photos/roll1/DSC_0001.NEF");
    p1.folder = QStringLiteral("/photos/roll1");
    p1.importBatch = 3;
    p1.rating = 5;
    p1.colorLabel = 2;
    p1.captureTimestamp = 1765300000;
    p1.camera = QStringLiteral("Nikon Zf");
    p1.width = 6048;
    p1.height = 4032;
    p1.shutter = 0.008f;
    p1.aperture = 2.8f;
    p1.iso = 400.0f;
    p1.focalLen = 50.0f;
    p1.probed = true;
    snap.photos.push_back(p1);

    library::PhotoRecord p2;
    p2.path = QStringLiteral("/photos/roll2/IMG_0002.CR3");
    p2.folder = QStringLiteral("/photos/roll2");
    p2.importBatch = 4;
    p2.rating = 0;
    p2.colorLabel = 0;
    p2.probed = false;
    snap.photos.push_back(p2);

    store.save(snap);
    const library::Snapshot loaded = library::LibraryStore(storePath).load();
    require(loaded == snap, "LibraryStore round-trip preserves folders and photo records");
}

void testQuartzDateFormattingAndEditStore(const char* resourcesDir) {
    // 2026-04-12 08:39:00 local time
    const QDateTime localDt(QDate(2026, 4, 12), QTime(8, 39, 0), QTimeZone::LocalTime);
    const std::int64_t ts = localDt.toSecsSinceEpoch();

    editing::DateBackConfig cfg;
    cfg.active = true;
    cfg.source = QStringLiteral("metadata");
    cfg.format = QStringLiteral("nikon_ymd");
    require(editing::formatDateBackText(cfg, ts) == QStringLiteral("'26 04 12"), "nikon_ymd EXIF format");

    cfg.format = QStringLiteral("nikon_dot");
    require(editing::formatDateBackText(cfg, ts) == QStringLiteral("'26.04.12"), "nikon_dot EXIF format");

    cfg.format = QStringLiteral("us_mdy");
    require(editing::formatDateBackText(cfg, ts) == QStringLiteral("04 12 '26"), "us_mdy EXIF format");

    cfg.format = QStringLiteral("eu_dmy");
    require(editing::formatDateBackText(cfg, ts) == QStringLiteral("12 04 '26"), "eu_dmy EXIF format");

    cfg.format = QStringLiteral("nikon_dhm");
    require(editing::formatDateBackText(cfg, ts) == QStringLiteral("12 08:39"), "nikon_dhm EXIF format");

    cfg.format = QStringLiteral("ymd_hm");
    require(editing::formatDateBackText(cfg, ts) == QStringLiteral("'26 04 12 08:39"), "ymd_hm EXIF format");

    cfg.source = QStringLiteral("manual");
    cfg.manualDate = QStringLiteral("1997-11-05");
    cfg.manualTime = QStringLiteral("21:45");
    cfg.format = QStringLiteral("nikon_ymd");
    require(editing::formatDateBackText(cfg, 0) == QStringLiteral("'97 11 05"), "manual nikon_ymd format");

    cfg.format = QStringLiteral("nikon_dhm");
    require(editing::formatDateBackText(cfg, 0) == QStringLiteral("05 21:45"), "manual nikon_dhm format");

    cfg.format = QStringLiteral("custom");
    cfg.customText = QStringLiteral("FM2N 97-11-05");
    require(editing::formatDateBackText(cfg, 0) == QStringLiteral("FM2N 97-11-05"), "custom text format");

    spk::desktop::RenderSettings rs;
    cfg.style = QStringLiteral("dots");
    cfg.corner = QStringLiteral("bl");
    cfg.size = 1.35;
    cfg.exposureEv = 6.0;
    editing::applyDateBackToSettings(rs, cfg, ts);
    require(rs.date_imprint_active, "applyDateBackToSettings activates date imprint");
    require(rs.date_imprint_text == "FM2N 97-11-05", "applyDateBackToSettings copies text");
    require(rs.date_imprint_style == "dots", "applyDateBackToSettings copies style");
    require(rs.date_imprint_corner == "bl", "applyDateBackToSettings copies corner");
    require(std::abs(rs.date_imprint_size - 1.35) < 1e-6, "applyDateBackToSettings copies size");
    require(std::abs(rs.date_imprint_ev - 6.0) < 1e-6, "applyDateBackToSettings copies ev");

    // EditStore backward compatibility & DateBack round-trip
    QTemporaryDir dir;
    require(dir.isValid(), "Creates temp dir for EditStore compatibility");
    const QString rawPath = dir.filePath("DSC_0099.NEF");
    require(createDummyFile(rawPath, QByteArray(128, 'A')), "Writes dummy RAW file");
    const QString editDir = dir.filePath("edits");
    QDir().mkpath(editDir);

    const spk::desktop::PreviewHost host{std::filesystem::path(resourcesDir)};
    const auto& catalog = host.catalog();
    const QUrl sourceUrl = QUrl::fromLocalFile(rawPath);

    editing::Store store(editDir);
    editing::State baseState;
    store.save(sourceUrl, baseState);
    {
        QFile f(store.filePath(sourceUrl));
        require(f.open(QIODevice::ReadOnly), "Opens saved default edit JSON");
        const auto doc = QJsonDocument::fromJson(f.readAll()).object();
        const auto stateObj = doc.value("state").toObject();
        require(!stateObj.contains("dateBack"), "Default DateBack omits dateBack key for v1 backward compatibility");
    }

    editing::State datedState = baseState;
    datedState.dateBack = cfg;
    store.save(sourceUrl, datedState);
    {
        editing::Store freshStore(editDir);
        const auto loaded = freshStore.load(sourceUrl, catalog);
        require(loaded.state.has_value(), "Reloads edit JSON with DateBack");
        require(*loaded.state == datedState, "Reloaded State preserves DateBackConfig");
    }
}

void testVulkanDateImprintRender(const char* resourcesDir) {
    spk_engine* engine = spk_engine_create(resourcesDir, nullptr);
    require(engine != nullptr, "spk_engine_create succeeds on Vulkan");

    const uint32_t w = 320;
    const uint32_t h = 214;
    std::vector<float> pixels(std::size_t(w) * h * 3, 0.18f);
    const spk_image input{pixels.data(), w, h, 3};

    char* openJson = nullptr;
    spk_session* session = spk_open(
        engine, &input,
        "{\"grain_active\":false,\"glare_active\":false,\"halation_active\":false,\"date_imprint_active\":false}",
        &openJson);
    if (openJson) spk_string_free(openJson);
    require(session != nullptr, "spk_open succeeds on synthetic RGB");

    spk_result resOff{};
    require(spk_render(session, "full", &resOff) == SPK_OK, "Baseline render without date imprint succeeds");

    char* setJson = nullptr;
    const spk_status setSt = spk_set_params(
        session,
        "{\"date_imprint_active\":true,\"date_imprint_text\":\"09 08:39\","
        "\"date_imprint_style\":\"lcd\",\"date_imprint_corner\":\"br\","
        "\"date_imprint_size\":1.2,\"date_imprint_ev\":5.5}",
        &setJson);
    if (setJson) spk_string_free(setJson);
    require(setSt == SPK_OK, "spk_set_params enables Quartz Date LCD");

    spk_result resOn{};
    require(spk_render(session, "full", &resOn) == SPK_OK, "Render with Quartz Date LCD succeeds");
    require(resOn.width == resOff.width && resOn.height == resOff.height, "Date imprint keeps dimensions");

    int maxRedDelta = 0;
    int changedPixels = 0;
    const uint32_t yStart = resOn.height / 2;
    const uint32_t xStart = resOn.width / 2;
    for (uint32_t y = yStart; y < resOn.height; ++y) {
        const uint16_t* rowOff = resOff.rgba16 + std::size_t(y) * resOff.row_stride_px * 4;
        const uint16_t* rowOn = resOn.rgba16 + std::size_t(y) * resOn.row_stride_px * 4;
        for (uint32_t x = xStart; x < resOn.width; ++x) {
            const int dr = std::abs(int(rowOn[x * 4 + 0]) - int(rowOff[x * 4 + 0]));
            if (dr > maxRedDelta) maxRedDelta = dr;
            if (dr > 3000) ++changedPixels;
        }
    }
    require(maxRedDelta > 5000 && changedPixels > 50,
            "Quartz Date produces visible imprint delta in bottom-right corner on Vulkan");

    char* dotsJson = nullptr;
    const spk_status dotsSt = spk_set_params(
        session,
        "{\"date_imprint_style\":\"dots\",\"date_imprint_text\":\"'97.4.12\"}",
        &dotsJson);
    if (dotsJson) spk_string_free(dotsJson);
    require(dotsSt == SPK_OK, "spk_set_params enables 5x7 dot matrix");

    spk_result resDots{};
    require(spk_render(session, "full", &resDots) == SPK_OK, "Render with Quartz Date dots succeeds");

    spk_result_free(&resDots);
    spk_result_free(&resOn);
    spk_result_free(&resOff);
    spk_session_release(session);
    spk_engine_destroy(engine);
}

} // namespace

int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);
    if (argc < 2) {
        std::cerr << "Usage: spk_qt_library_store_test <resources-dir>\n";
        return 2;
    }
    try {
        testRawDetectionAndFolderScan();
        testLibraryStoreRoundTrip();
        testQuartzDateFormattingAndEditStore(argv[1]);
        testVulkanDateImprintRender(argv[1]);
        std::cout << "spk_qt_library_store: all checks passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "spk_qt_library_store failed: " << e.what() << "\n";
        return 1;
    }
}
