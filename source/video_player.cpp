// SPDX-License-Identifier: AGPL-3.0-only
#include "video_player.hpp"

#include <atomic>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#ifdef __SWITCH__
#include <switch.h>
#endif

namespace openpak::patcher {

namespace {

std::string loadSrtTranscript(const std::string& path) {
    if (path.empty()) return "";
    std::ifstream f(path);
    if (!f.is_open()) return "";
    std::string line, out;
    while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        bool all_digits = true;
        for (char c : line) {
            if (c < '0' || c > '9') { all_digits = false; break; }
        }
        if (all_digits) continue;
        if (line.find("-->") != std::string::npos) continue;
        if (!out.empty()) out += "\n";
        out += "• " + line;
    }
    return out;
}

bool launchHardwareWebVideo(const std::string& url, std::string& out_err) {
#ifdef __SWITCH__
    AppletType at = appletGetAppletType();
    if (at != AppletType_Application && at != AppletType_SystemApplication) {
        out_err = "Hardware video player requires full Application mode (install the Switch Patcher NSP or hold R while opening a game).";
        return false;
    }
    WebCommonConfig cfg{};
    Result rc = webPageCreate(&cfg, url.c_str());
    if (R_FAILED(rc)) {
        out_err = "Could not open Switch video player (0x" + std::to_string(rc) + ")";
        return false;
    }
    webConfigSetWhitelist(&cfg, "^https://openpak\\.org/media/guides/.*");
    webConfigSetFooter(&cfg, true);
    webConfigSetPointer(&cfg, false);
    webConfigSetMediaAutoPlay(&cfg, true);
    WebCommonReply reply{};
    rc = webConfigShow(&cfg, &reply);
    if (R_FAILED(rc)) {
        out_err = "Switch video player exited with error (0x" + std::to_string(rc) + ")";
        return false;
    }
    return true;
#else
    (void)url;
    out_err = "Switch hardware player unavailable on desktop";
    return false;
#endif
}

class GuideWalkthroughView : public brls::Box {
public:
    GuideWalkthroughView(const GuideEntry& guide, std::string lang)
        : m_guide(guide), m_lang(std::move(lang)), m_alive(std::make_shared<std::atomic<bool>>(true)) {
        this->setAxis(brls::Axis::COLUMN);
        this->setAlignItems(brls::AlignItems::STRETCH);

        brls::Theme theme = brls::Application::getTheme();

        auto* scroll = new brls::ScrollingFrame();
        scroll->setGrow(1.0f);

        auto* content = new brls::Box(brls::Axis::COLUMN);
        content->setPadding(24, 60, 32, 60);

        auto* hdr = new brls::Header();
        hdr->setTitle(m_guide.title);
        hdr->setSubtitle(std::string(m_guide.category) + "  ·  " + m_lang +
                         "  ·  " + communityHelpChannel());
        content->addView(hdr);

        auto* actions = new brls::Box(brls::Axis::ROW);
        actions->setMarginTop(8);
        actions->setMarginBottom(18);

        auto* playBtn = new brls::Button();
        playBtn->setStyle(&brls::BUTTONSTYLE_PRIMARY);
        playBtn->setText("Play Video Guide");
        playBtn->setMarginRight(12);
        playBtn->registerClickAction([this](brls::View*) {
            std::string url = guideVideoUrl(m_guide.slug, m_lang);
            std::string err;
            if (!launchHardwareWebVideo(url, err)) {
                brls::Application::notify(err);
            }
            return true;
        });
        actions->addView(playBtn);

        auto* closeBtn = new brls::Button();
        closeBtn->setStyle(&brls::BUTTONSTYLE_BORDERED);
        closeBtn->setText("Back");
        closeBtn->registerClickAction([](brls::View*) {
            brls::Application::popActivity();
            return true;
        });
        actions->addView(closeBtn);
        content->addView(actions);

        // Top row: Thumbnail preview + Step-by-step fix checklist
        auto* topRow = new brls::Box(brls::Axis::ROW);
        topRow->setAlignItems(brls::AlignItems::FLEX_START);
        topRow->setMarginBottom(18);

        m_thumbImg = new brls::Image();
        m_thumbImg->setWidth(384);
        m_thumbImg->setHeight(216);
        m_thumbImg->setScalingType(brls::ImageScalingType::FIT);
        m_thumbImg->setCornerRadius(6);
        m_thumbImg->setMarginRight(24);
        topRow->addView(m_thumbImg);

        auto* stepsCol = new brls::Box(brls::Axis::COLUMN);
        stepsCol->setGrow(1.0f);

        auto* stepsHdr = new brls::Header();
        stepsHdr->setTitle("Step-by-Step Fix");
        stepsCol->addView(stepsHdr);

        auto* stepsTxt = new brls::Label();
        stepsTxt->setText(m_guide.steps);
        stepsTxt->setFontSize(17);
        stepsTxt->setMarginTop(4);
        stepsCol->addView(stepsTxt);
        topRow->addView(stepsCol);

        content->addView(topRow);

        auto* scriptHdr = new brls::Header();
        scriptHdr->setTitle("Walkthrough Narration (" + m_lang + ")");
        content->addView(scriptHdr);

        m_scriptLbl = new brls::Label();
        m_scriptLbl->setText("Loading localized preview and captions...");
        m_scriptLbl->setFontSize(16);
        m_scriptLbl->setTextColor(theme["brls/header/subtitle"]);
        m_scriptLbl->setMarginTop(4);
        content->addView(m_scriptLbl);

        scroll->setContentView(content);
        this->addView(scroll);

        registerAction("Back", brls::ControllerButton::BUTTON_B, [](brls::View*) {
            brls::Application::popActivity();
            return true;
        });

        loadAssetsAsync();
    }

    ~GuideWalkthroughView() override {
        m_alive->store(false);
    }

private:
    GuideEntry m_guide;
    std::string m_lang;
    std::shared_ptr<std::atomic<bool>> m_alive;
    brls::Image* m_thumbImg = nullptr;
    brls::Label* m_scriptLbl = nullptr;

    void loadAssetsAsync() {
        auto alive = m_alive;
        std::string slug = m_guide.slug;
        std::string lang = m_lang;
        brls::async([this, alive, slug, lang]() {
            if (!alive->load()) return;
            std::string thumb_path, srt_path, err;
            bool ok = ensureGuideAssetsCached(slug, lang, thumb_path, srt_path, err);
            std::string transcript = loadSrtTranscript(srt_path);
            brls::sync([this, alive, ok, thumb_path, transcript, err]() {
                if (!alive->load()) return;
                if (ok && !thumb_path.empty()) {
                    m_thumbImg->setImageFromFile(thumb_path);
                }
                if (!transcript.empty()) {
                    m_scriptLbl->setText(transcript);
                } else if (!ok) {
                    m_scriptLbl->setText("Offline preview (" + err + "). Follow the step-by-step fix above or ask in OpenPak Community (" + communityHelpChannel() + ").");
                } else {
                    m_scriptLbl->setText(m_guide.summary);
                }
            });
        });
    }
};

} // namespace

VideoGuideActivity::VideoGuideActivity(const GuideEntry& guide, std::string lang)
    : m_guide(guide), m_lang(std::move(lang)) {}

brls::View* VideoGuideActivity::createContentView() {
    auto* frame = new brls::AppletFrame(new GuideWalkthroughView(m_guide, m_lang));
    frame->setTitle("OpenPak Fix Guide");
    return frame;
}

} // namespace openpak::patcher
