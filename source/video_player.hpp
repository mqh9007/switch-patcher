#pragma once

#include <borealis.hpp>

#include "guide_catalog.hpp"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace openpak::patcher {

// Native in-app H.264 + AAC + SRT video player rendered directly inside Borealis (deko3d + NanoVG).
// Downloads and caches the localized guide video if needed, then plays smoothly with Switch controls:
//   A: Play / Pause, L/Left: -5s, R/Right: +5s, Y: Restart, B: Close.
class VideoGuideActivity : public brls::Activity {
public:
    VideoGuideActivity(const GuideEntry& guide, std::string lang);
    ~VideoGuideActivity() override = default;

    brls::View* createContentView() override;

private:
    GuideEntry m_guide;
    std::string m_lang;
};

} // namespace openpak::patcher
