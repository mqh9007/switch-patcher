#pragma once

#include <functional>
#include <mutex>
#include <string>
#include <vector>

extern "C" {
#include "diagnostics.h"
#include "i18n.h"
}

namespace openpak::patcher {

// Serializes libnx socketInitializeDefault()/curl_global_init() calls across netfetch,
// diagnostics, crash reports, and video guide downloads so sockets never collide.
std::mutex& networkMutex();

struct GuideEntry {
    const char* slug;
    const char* title;
    const char* category;
    const char* summary;
    const char* steps; // newline-separated concise offline-safe steps
};

// All Switch Patcher troubleshooting & setup video walkthroughs.
const std::vector<GuideEntry>& allGuides();

// Lookup a guide by exact slug (returns nullptr if not found).
const GuideEntry* findGuideBySlug(const std::string& slug);

// Map Switch active language to the exact directory name on https://openpak.org/media/guides/
// ("en", "es", "pt", "de", "fr", "it", "ja", "ko", "nl", "ru", "zh-Hans", "zh-Hant").
std::string activeGuideLang();

// Localized OpenPak Community support channel name (e.g. "#help", "#ayuda", "#ajuda", "#hilfe"...).
std::string communityHelpChannel();

// Automatically select the most relevant fix video for the current diagnostics result / console state.
// Returns nullptr if everything passed cleanly.
const GuideEntry* recommendGuideForDiagnostics(
    const diagnostics* d,
    bool fw_supported,
    int pkg_outdated,
    const std::string& ksp_note,
    const std::string& loader_note);

// Match an error message string from install/remove/startup to the most relevant fix video.
const GuideEntry* recommendGuideForError(const std::string& err_text);

// Return cached local MP4 path if already present on SD card or in RomFS ("" if not cached).
std::string findLocalGuideVideo(const std::string& slug, const std::string& lang);
std::string findLocalGuideSrt(const std::string& slug, const std::string& lang);

// Return the HTTPS URL for the localized 1080p MP4 video guide.
std::string guideVideoUrl(const std::string& slug, const std::string& lang);

// Ensure the localized thumbnail PNG and optional .srt transcript are cached on SD card
// (downloads on-demand from https://openpak.org/media/guides/ with English fallback on 404).
bool ensureGuideAssetsCached(
    const std::string& slug,
    const std::string& lang,
    std::string& out_thumb_path,
    std::string& out_srt_path,
    std::string& out_error);

// Ensure the localized MP4 (and optional .srt subtitle) is cached at
// sdmc:/switch/openpak/guides/<lang>/<slug>.{mp4,srt}, downloading from
// https://openpak.org/media/guides/ if needed (falling back to English if the locale clip is 404).
// progress_cb(downloaded_bytes, total_bytes) is invoked from the caller's background thread.
bool ensureGuideVideoCached(
    const std::string& slug,
    const std::string& lang,
    std::string& out_mp4_path,
    std::string& out_srt_path,
    std::string& out_error,
    std::function<void(size_t, size_t)> progress_cb = nullptr);

} // namespace openpak::patcher
