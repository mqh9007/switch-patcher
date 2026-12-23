// SPDX-License-Identifier: AGPL-3.0-only
// OpenPak Switch Patcher — Full-screen Borealis Setup Wizard,
// Diagnostics and contextual troubleshooting.
// Uses the standard Borealis Switch Light/Dark theme with no custom coloring.

#include <borealis.hpp>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <sys/stat.h>
#include <thread>
#include <vector>

#ifdef __SWITCH__
#include <switch.h>
#endif

extern "C" {
#include "ca.h"
#include "ceiling.h"
#include "crash.h"
#include "diagnostics.h"
#include "hosts.h"
#include "i18n.h"
#include "installtrust.h"
#include "netfetch.h"
#include "news.h"
#include "nssettings.h"
#include "policy.h"
#include "report.h"
#include "system.h"
}

#include "guide_catalog.hpp"
#include "video_player.hpp"

#ifndef OPENPAK_SERVER
#define OPENPAK_SERVER "145.241.199.19"
#endif

#ifndef OPENPAK_VERSION
#define OPENPAK_VERSION "dev"
#endif

#define CONFIG_DIR  "/switch/openpak"
#define CONFIG_PATH CONFIG_DIR "/server.txt"
#define UI_LOG_PATH CONFIG_DIR "/patcher-ui.log"

using namespace openpak::patcher;

namespace {

std::mutex& uiLogMutex() {
    static std::mutex mu;
    return mu;
}

void uiLog(const char* level, const std::string& msg) {
    std::lock_guard<std::mutex> lk(uiLogMutex());
    mkdir("/switch", 0777);
    mkdir(CONFIG_DIR, 0777);
    FILE* f = std::fopen(UI_LOG_PATH, "ab");
    if (!f) return;
    std::fprintf(f, "[%s] %s\n", level, msg.c_str());
    std::fflush(f);
    std::fclose(f);
}

void uiLogReset() {
    std::lock_guard<std::mutex> lk(uiLogMutex());
    mkdir("/switch", 0777);
    mkdir(CONFIG_DIR, 0777);
    FILE* f = std::fopen(UI_LOG_PATH, "wb");
    if (!f) return;
    std::fprintf(f, "=== OpenPak Switch Patcher v%s ===\n", OPENPAK_VERSION);
    std::fflush(f);
    std::fclose(f);
}

NVGcolor subtitleColor() {
    return brls::Application::getTheme()["brls/header/subtitle"];
}

static bool g_assets_ready = false;

#ifdef __SWITCH__
extern "C" {
void userAppInit(void) {
    appletLockExit();
    g_assets_ready = R_SUCCEEDED(romfsInit());
    openpak_i18n_init();
    plInitialize(PlServiceType_User);
    setsysInitialize();
    setInitialize();
    psmInitialize();
    nifmInitialize(NifmServiceType_User);
    lblInitialize();
    openpak_report_init("borealis");
}

void userAppExit(void) {
    lblExit();
    nifmExit();
    psmExit();
    setExit();
    setsysExit();
    plExit();
    if (g_assets_ready) romfsExit();
    appletUnlockExit();
}
}
#endif

void rebootConsole() {
#ifdef __SWITCH__
    if (R_FAILED(spsmInitialize())) return;
    spsmShutdown(true);
    spsmExit();
#endif
}

bool fileExists(const char* path) {
    struct stat st{};
    return stat(path, &st) == 0;
}

std::string loadConfiguredIp() {
    const char* from_profile = openpak_active_policy()->address;
    std::string ip = (from_profile && from_profile[0]) ? from_profile : OPENPAK_SERVER;
    FILE* f = std::fopen(CONFIG_PATH, "rb");
    if (!f) return ip;
    char saved[64]{};
    if (std::fgets(saved, sizeof(saved), f)) {
        saved[std::strcspn(saved, "\r\n")] = '\0';
        if (saved[0]) ip = saved;
    }
    std::fclose(f);
    return ip;
}

bool redirectsChanged(const std::string& ip) {
    if (openpak_fetchd_active()) return false;
    char installed[65]{}, pending[65]{};
    if (!openpak_installed_digest(installed)) return false;
    openpak_pending_digest(ip.c_str(), pending);
    return pending[0] && std::strcmp(installed, pending) != 0;
}

const char* sourceLabel(openpak_source s) {
    switch (s) {
        case OPENPAK_SOURCE_CACHE:         return openpak_tr(STR_SOURCE_CACHE);
        case OPENPAK_SOURCE_ROMFS:         return openpak_tr(STR_SOURCE_ROMFS);
        case OPENPAK_SOURCE_PROFILE:       return openpak_tr(STR_SOURCE_PROFILE);
        case OPENPAK_SOURCE_PROFILE_SAVED: return openpak_tr(STR_SOURCE_PROFILE_SAVED);
        default:                           return openpak_tr(STR_SOURCE_BUILTIN);
    }
}

std::string mmcTargetName(openpak_mmc_target t) {
    switch (t) {
        case OPENPAK_MMC_EMUMMC: return "emuMMC Only";
        case OPENPAK_MMC_SYSMMC: return "sysMMC Only";
        case OPENPAK_MMC_BOTH:
        default:                 return "Both";
    }
}

std::string stockStateLabel(openpak_stock_state st, const std::string& ver) {
    switch (st) {
        case OPENPAK_STOCK_OK:
            return "Official Atmosphère 1.12.3 (5a18bc2f0)";
        case OPENPAK_STOCK_OUTDATED:
            return ver.empty() ? "Older official Atmosphère" : ("Atmosphère " + ver + " (outdated)");
        case OPENPAK_STOCK_MISSING:
            return "Missing (/atmosphere/package3)";
        case OPENPAK_STOCK_WRONG_SIZE:
            return "Unexpected file size (/atmosphere/package3)";
        case OPENPAK_STOCK_CUSTOM:
        default:
            return "Custom / modified Atmosphère";
    }
}

std::string customHomeLabel(const openpak_home_info& h) {
    if (h.kind == OPENPAK_HOME_STOCK) {
        return "Stock HOME (OpenPak branding ready)";
    }
    std::string base = h.name[0] ? std::string(h.name) : std::string("Custom HOME");
    if (h.kind == OPENPAK_HOME_REPLACEMENT) {
        return base + " (HOME replacement)";
    }
    if (h.qlaunch_romfs && h.overlay_romfs) {
        return base + " (HOME + overlay theme)";
    }
    if (h.qlaunch_romfs) {
        return base + " (HOME theme)";
    }
    return base;
}

std::string customHomeMissingFeatures(const openpak_home_info& h) {
    if (h.kind == OPENPAK_HOME_REPLACEMENT) {
        return h.overlay_romfs
            ? "OpenPak HOME icons/labels, stock shortcuts & DM toast styling"
            : "OpenPak HOME icons/labels & stock eShop/Community shortcuts";
    }
    if (h.kind == OPENPAK_HOME_THEME) {
        if (h.qlaunch_romfs && h.overlay_romfs) {
            return "OpenPak HOME button icons & Community DM toast styling";
        }
        if (h.qlaunch_romfs) {
            return "OpenPak HOME button icons (your theme stays untouched)";
        }
        return "OpenPak Community DM toast styling (your overlay stays untouched)";
    }
    return "None";
}

bool isDescendantOf(brls::View* node, brls::View* ancestor) {
    while (node) {
        if (node == ancestor) return true;
        node = node->getParent();
    }
    return false;
}

void safeClearBox(brls::Box* box, brls::View* fallbackFocus) {
    if (!box) return;
    brls::View* cur = brls::Application::getCurrentFocus();
    if (cur && isDescendantOf(cur, box) && fallbackFocus) {
        brls::Application::giveFocus(fallbackFocus);
    }
    box->clearViews(true);
}

brls::DetailCell* makeInfoRow(const std::string& label, const std::string& value) {
    auto* cell = new brls::DetailCell();
    cell->setText(label);
    cell->setDetailText(value);
    cell->setFocusable(true);
    return cell;
}

void openGuideModal(const GuideEntry& guide) {
    auto* root = new brls::Box(brls::Axis::COLUMN);
    root->setAlignItems(brls::AlignItems::STRETCH);
    root->setPadding(24, 28, 20, 28);
    root->setWidth(760);

    auto* title = new brls::Label();
    title->setText(guide.title);
    title->setFontSize(22);
    title->setMarginBottom(6);
    root->addView(title);

    std::string lang = activeGuideLang();
    bool cached = !findLocalGuideVideo(guide.slug, lang).empty();
    auto* meta = new brls::Label();
    meta->setText(std::string(guide.category) + "  ·  Language: " + lang +
                  (cached ? "  ·  Cached on SD" : "  ·  Downloads on play"));
    meta->setFontSize(15);
    meta->setTextColor(subtitleColor());
    meta->setMarginBottom(12);
    root->addView(meta);

    auto* summary = new brls::Label();
    summary->setText(guide.summary);
    summary->setFontSize(17);
    summary->setMarginBottom(14);
    root->addView(summary);

    auto* stepsHdr = new brls::Header();
    stepsHdr->setTitle("Quick Fix Steps");
    root->addView(stepsHdr);

    auto* stepsLbl = new brls::Label();
    stepsLbl->setText(guide.steps);
    stepsLbl->setFontSize(16);
    stepsLbl->setMarginBottom(14);
    root->addView(stepsLbl);

    auto* comm = new brls::Label();
    comm->setText("Still need help? Open OpenPak Community and ask in " + communityHelpChannel() + ".");
    comm->setFontSize(15);
    comm->setTextColor(subtitleColor());
    root->addView(comm);

    auto* dialog = new brls::Dialog(root);
    dialog->setCancelable(true);
    dialog->addButton("Play Video Guide", [guide, lang]() {
        brls::Application::pushActivity(new VideoGuideActivity(guide, lang));
    });
    dialog->addButton("Close", []() {});
    dialog->open();
}

void showSdToolFixDialog(openpak_stock_state st, const std::string& ver) {
    auto* root = new brls::Box(brls::Axis::COLUMN);
    root->setAlignItems(brls::AlignItems::STRETCH);
    root->setPadding(24, 28, 20, 28);
    root->setWidth(780);

    auto* title = new brls::Label();
    title->setText("Switch to Official Atmosphère on PC");
    title->setFontSize(22);
    title->setMarginBottom(8);
    root->addView(title);

    auto* why = new brls::Label();
    if (st == OPENPAK_STOCK_CUSTOM) {
        why->setText("Replacing a custom Atmosphère pack from inside the console can cause boot failures "
                     "if Hekate, sysmodules, or KIPs are out of sync. Update safely from a PC instead.");
    } else if (st == OPENPAK_STOCK_OUTDATED) {
        why->setText("Your SD card currently has Atmosphère " + (ver.empty() ? std::string("an older version") : ver) +
                     ". Update to official Atmosphère 1.12.3 (5a18bc2f0) and Hekate 6.5.6 from a PC.");
    } else {
        why->setText("Official Atmosphère 1.12.3 (5a18bc2f0) is needed in /atmosphere/package3 before OpenPak "
                     "can build its boot package.");
    }
    why->setFontSize(16);
    why->setTextColor(subtitleColor());
    why->setMarginBottom(14);
    root->addView(why);

    auto* stepsHdr = new brls::Header();
    stepsHdr->setTitle("Recommended: OpenPak SD Tool (PC)");
    root->addView(stepsHdr);

    auto* steps = new brls::Label();
    steps->setText(
        "1. Power off your Switch and insert the microSD card into your PC.\n"
        "2. Open OpenPak SD Tool (docs.openpak.org) and select your SD card.\n"
        "3. Choose Prepare / Update SD and enable Official Atmosphère 1.12.3 + Hekate 6.5.6.\n"
        "   SD Tool automatically backs up replaced files and verifies SHA-256 checksums.\n"
        "4. Safely eject the SD card, boot your Switch, and run Switch Patcher again.");
    steps->setFontSize(16);
    steps->setMarginBottom(14);
    root->addView(steps);

    auto* manual = new brls::Label();
    manual->setText("Prefer manual setup? Back up your SD card, install official Atmosphère 1.12.3 (5a18bc2f0) "
                    "and Hekate 6.5.6, and check docs.openpak.org for help in " + communityHelpChannel() + ".");
    manual->setFontSize(15);
    manual->setTextColor(subtitleColor());
    root->addView(manual);

    auto* dlg = new brls::Dialog(root);
    dlg->setCancelable(true);
    if (const auto* g = findGuideBySlug("03-fix-unknown-package3")) {
        dlg->addButton("Watch Fix Video", [g]() { openGuideModal(*g); });
    }
    dlg->addButton("Close", []() {});
    dlg->open();
}

// ============================================================================
// Shared Patcher State & Managed Background Workers
// ============================================================================
struct PatcherState {
    std::mutex mu;
    bool assets_ready = false;
    bool hoc_recovered = true;
    bool hoc_active = false;
    bool enabled = false;
    bool fw_supported = false;
    std::string firmware;
    int running_emummc = -1;
    bool emummc_configured = false;
    int pkg_outdated = 0;
    openpak_stock_state stock_state = OPENPAK_STOCK_OK;
    std::string stock_version;
    openpak_home_info home_info{};
    bool pending_reboot = false;
    bool net_refresh_done = false;

    std::string ip = OPENPAK_SERVER;
    std::string net_note;
    std::string loader_note;
    std::string album_note;
    bool album_ok = false;
    std::string ksp_note;
    std::string fetchd_note;

    bool has_saved_report = false;
    std::string saved_report_msg;

    struct Listener {
        std::shared_ptr<std::atomic<bool>> alive;
        std::function<void()> cb;
    };
    std::vector<Listener> listeners;

    struct WorkerSlot {
        std::thread th;
        std::shared_ptr<std::atomic<bool>> done;
    };
    std::mutex workers_mu;
    std::vector<WorkerSlot> workers;
    std::atomic<bool> shutting_down{false};

    void addListener(std::shared_ptr<std::atomic<bool>> alive, std::function<void()> cb) {
        std::lock_guard<std::mutex> lk(mu);
        listeners.push_back({ std::move(alive), std::move(cb) });
    }

    void notify() {
        if (shutting_down.load()) return;
        std::vector<Listener> snap;
        {
            std::lock_guard<std::mutex> lk(mu);
            listeners.erase(
                std::remove_if(listeners.begin(), listeners.end(),
                    [](const Listener& l) { return l.alive && !l.alive->load(); }),
                listeners.end());
            snap = listeners;
        }
        brls::sync([snap = std::move(snap)]() {
            for (const auto& l : snap) {
                if (!l.alive || l.alive->load()) l.cb();
            }
        });
    }

    void spawnWorker(std::function<void()> fn) {
        std::lock_guard<std::mutex> lk(workers_mu);
        if (shutting_down.load()) return;
        for (auto it = workers.begin(); it != workers.end(); ) {
            if (it->done && it->done->load()) {
                if (it->th.joinable()) it->th.join();
                it = workers.erase(it);
            } else {
                ++it;
            }
        }
        auto done = std::make_shared<std::atomic<bool>>(false);
        std::thread th([fn = std::move(fn), done]() {
            try {
                fn();
            } catch (const std::exception& e) {
                uiLog("WORKER_EX", e.what());
            } catch (...) {
                uiLog("WORKER_EX", "unknown exception");
            }
            done->store(true);
        });
        workers.push_back({ std::move(th), std::move(done) });
    }

    void joinWorkers() {
        shutting_down.store(true);
        std::vector<WorkerSlot> snap;
        {
            std::lock_guard<std::mutex> lk(workers_mu);
            snap = std::move(workers);
            workers.clear();
        }
        for (auto& w : snap) {
            if (w.th.joinable()) w.th.join();
        }
    }

    void initAtLaunch() {
        assets_ready = g_assets_ready;
        hoc_recovered = openpak_hoc_recover();
        hoc_active = openpak_hoc_active();
        enabled = openpak_enabled();

        char fw[64]{};
        fw_supported = openpak_firmware_supported(fw, sizeof(fw));
        firmware = fw;
        running_emummc = openpak_running_emummc();
        emummc_configured = openpak_emummc_configured();
        pkg_outdated = enabled ? openpak_package_outdated() : 0;
        refreshStockPackage();
        openpak_custom_home_detect(&home_info);
        ip = loadConfiguredIp();

        char rep_buf[384]{};
        if (openpak_report_offer(rep_buf, sizeof(rep_buf), openpak_tr(STR_REPORT_SAVED))) {
            has_saved_report = true;
            saved_report_msg = rep_buf;
        }
    }

    void refreshStockPackage() {
        char ver[32]{};
        openpak_stock_state st = openpak_stock_package_check(ver, sizeof(ver));
        std::lock_guard<std::mutex> lk(mu);
        stock_state = st;
        stock_version = ver;
    }

    void startBackgroundRefresh() {
        spawnWorker([this]() {
            char note[256]{};
            {
                std::lock_guard<std::mutex> nlk(networkMutex());
                openpak_network_refresh(note, sizeof(note));
            }
            std::string fresh_ip = loadConfiguredIp();
            {
                std::lock_guard<std::mutex> lk(mu);
                net_note = note;
                ip = fresh_ip;
                net_refresh_done = true;
            }
            notify();
        });
    }
};

// ============================================================================
// Secondary View: Network Diagnostics (opened via Y button)
// ============================================================================
class DiagnosticsView : public brls::Box {
public:
    explicit DiagnosticsView(PatcherState* state)
        : m_state(state), m_alive(std::make_shared<std::atomic<bool>>(true)) {
        this->setAxis(brls::Axis::COLUMN);
        this->setAlignItems(brls::AlignItems::STRETCH);

        auto* scroll = new brls::ScrollingFrame();
        scroll->setGrow(1.0f);

        auto* content = new brls::Box(brls::Axis::COLUMN);
        content->setPadding(24, 60, 32, 60);

        auto* bar = new brls::Box(brls::Axis::ROW);
        bar->setMarginBottom(16);
        bar->setAlignItems(brls::AlignItems::CENTER);

        m_retestBtn = new brls::Button();
        m_retestBtn->setStyle(&brls::BUTTONSTYLE_PRIMARY);
        m_retestBtn->setText(openpak_tr(STR_HINT_RETEST));
        m_retestBtn->setMarginRight(12);
        m_retestBtn->registerClickAction([this](brls::View*) {
            runDiagnosticsAsync();
            return true;
        });
        bar->addView(m_retestBtn);

        m_repairBtn = new brls::Button();
        m_repairBtn->setStyle(&brls::BUTTONSTYLE_DEFAULT);
        m_repairBtn->setText(openpak_tr(STR_HINT_REPAIR_NET));
        m_repairBtn->setMarginRight(12);
        m_repairBtn->registerClickAction([this](brls::View*) {
            confirmRepairDialog();
            return true;
        });
        bar->addView(m_repairBtn);

        m_saveBtn = new brls::Button();
        m_saveBtn->setStyle(&brls::BUTTONSTYLE_BORDERED);
        m_saveBtn->setText(openpak_tr(STR_HINT_SAVE_REPORT));
        m_saveBtn->registerClickAction([this](brls::View*) {
            saveDiagnosticsReport();
            return true;
        });
        bar->addView(m_saveBtn);
        content->addView(bar);

        m_recommendBox = new brls::Box(brls::Axis::COLUMN);
        content->addView(m_recommendBox);

        auto* hdr = new brls::Header();
        hdr->setTitle(openpak_tr(STR_DIAG_TITLE));
        content->addView(hdr);

        for (int i = 0; i < DIAG_ROWS; ++i) {
            m_rows[i] = makeInfoRow(diag_label_ui(i), "Checking...");
            content->addView(m_rows[i]);
        }

        auto* adviceHdr = new brls::Header();
        adviceHdr->setTitle("Summary");
        adviceHdr->setMarginTop(14);
        content->addView(adviceHdr);

        m_adviceLbl = new brls::Label();
        m_adviceLbl->setText(openpak_tr(STR_TESTING_NET));
        m_adviceLbl->setFontSize(17);
        m_adviceLbl->setMarginTop(4);
        content->addView(m_adviceLbl);

        m_disclaimerLbl = new brls::Label();
        m_disclaimerLbl->setText(openpak_tr(STR_DIAG_DISCLAIMER));
        m_disclaimerLbl->setFontSize(14);
        m_disclaimerLbl->setTextColor(subtitleColor());
        m_disclaimerLbl->setMarginTop(6);
        content->addView(m_disclaimerLbl);

        auto* infoHdr = new brls::Header();
        infoHdr->setTitle("Console & Network Information");
        content->addView(infoHdr);

        std::string fw, net_note, stock_ver;
        int emu = -1;
        openpak_stock_state stock_st = OPENPAK_STOCK_OK;
        openpak_home_info home_inf{};
        {
            std::lock_guard<std::mutex> lk(m_state->mu);
            fw = m_state->firmware;
            emu = m_state->running_emummc;
            net_note = m_state->net_note;
            stock_st = m_state->stock_state;
            stock_ver = m_state->stock_version;
            home_inf = m_state->home_info;
        }
        const openpak_policy* pol = openpak_active_policy();
        long long ceil_ver = openpak_ceiling_current()->version;

        content->addView(makeInfoRow("Patcher Version", "v" OPENPAK_VERSION));
        content->addView(makeInfoRow("Switch Firmware", fw.empty() ? "Unknown" : fw));
        content->addView(makeInfoRow("Stock Atmosphère", stockStateLabel(stock_st, stock_ver)));
        content->addView(makeInfoRow("HOME Menu", customHomeLabel(home_inf)));
        content->addView(makeInfoRow("Boot Environment", emu == 1 ? "emuMMC" : emu == 0 ? "sysMMC" : "Unknown"));
        content->addView(makeInfoRow("System Language", activeGuideLang()));

        char rules_buf[160];
        if (pol->sequence) {
            std::snprintf(rules_buf, sizeof(rules_buf), "%d rules (%s, rev %lld)",
                          pol->count, sourceLabel(pol->source), static_cast<long long>(pol->sequence));
        } else {
            std::snprintf(rules_buf, sizeof(rules_buf), "%d rules (%s)",
                          pol->count, sourceLabel(pol->source));
        }
        content->addView(makeInfoRow("Active Network Rules", rules_buf));
        content->addView(makeInfoRow("Signed Ceiling", ceil_ver ? ("v" + std::to_string(ceil_ver)) : "Built-in"));
        if (!net_note.empty()) {
            content->addView(makeInfoRow("Last Online Check", net_note));
        }

        int consent_idx = 0;
        report_consent cur_c = openpak_report_consent();
        if (cur_c == REPORT_ALWAYS) consent_idx = 1;
        else if (cur_c == REPORT_NEVER) consent_idx = 2;

        auto* consentCell = new brls::SelectorCell();
        consentCell->init(
            "Crash & Failure Reports",
            { "Ask every time", "Always send", "Never send" },
            consent_idx,
            [](int idx) {
                if (idx == 0) openpak_report_set_consent(REPORT_ASK);
                else if (idx == 1) openpak_report_set_consent(REPORT_ALWAYS);
                else if (idx == 2) openpak_report_set_consent(REPORT_NEVER);
                brls::Application::notify("Report preference updated.");
            });
        content->addView(consentCell);

        scroll->setContentView(content);
        this->addView(scroll);

        registerAction(openpak_tr(STR_HINT_RETEST), brls::ControllerButton::BUTTON_Y, [this](brls::View*) {
            runDiagnosticsAsync();
            return true;
        });

        runDiagnosticsAsync();
    }

    ~DiagnosticsView() override {
        m_alive->store(false);
    }

private:
    PatcherState* m_state = nullptr;
    std::shared_ptr<std::atomic<bool>> m_alive;
    diagnostics m_result{};
    bool m_hasResult = false;

    brls::Button* m_retestBtn = nullptr;
    brls::Button* m_repairBtn = nullptr;
    brls::Button* m_saveBtn = nullptr;
    brls::Box* m_recommendBox = nullptr;
    brls::DetailCell* m_rows[DIAG_ROWS]{};
    brls::Label* m_adviceLbl = nullptr;
    brls::Label* m_disclaimerLbl = nullptr;

    void runDiagnosticsAsync() {
        m_adviceLbl->setText(openpak_tr(STR_TESTING_NET));
        for (int i = 0; i < DIAG_ROWS; ++i) {
            m_rows[i]->setDetailText("Checking...");
        }
        safeClearBox(m_recommendBox, m_retestBtn);

        bool enabled = false, pending = false;
        std::string ip;
        {
            std::lock_guard<std::mutex> lk(m_state->mu);
            enabled = m_state->enabled;
            pending = m_state->pending_reboot;
            ip = m_state->ip;
        }

        auto alive = m_alive;
        m_state->spawnWorker([this, alive, enabled, pending, ip]() {
            diagnostics res{};
            res.enabled = enabled;
            res.hosts_ok = enabled && openpak_hosts_match(ip.c_str());
            res.reboot = pending;
            {
                std::lock_guard<std::mutex> nlk(networkMutex());
                diag_run(&res);
            }
            brls::sync([this, alive, res]() {
                if (!alive->load()) return;
                m_result = res;
                m_hasResult = true;
                renderDiagnostics();
            });
        });
    }

    void renderDiagnostics() {
        for (int i = 0; i < DIAG_ROWS; ++i) {
            m_rows[i]->setDetailText(diag_value_ui(&m_result, i));
        }
        m_adviceLbl->setText(diag_advice_ui(&m_result));

        bool fw_ok = false, enabled = false, assets = false, pending = false;
        int pkg_old = 0;
        openpak_stock_state stock_st = OPENPAK_STOCK_OK;
        std::string ksp_n, loader_n;
        {
            std::lock_guard<std::mutex> lk(m_state->mu);
            fw_ok = m_state->fw_supported;
            enabled = m_state->enabled;
            assets = m_state->assets_ready;
            pending = m_state->pending_reboot;
            pkg_old = m_state->pkg_outdated;
            stock_st = m_state->stock_state;
            ksp_n = m_state->ksp_note;
            loader_n = m_state->loader_note;
        }
        m_repairBtn->setVisibility((enabled && assets && fw_ok && !pending)
            ? brls::Visibility::VISIBLE : brls::Visibility::GONE);

        safeClearBox(m_recommendBox, m_retestBtn);
        const GuideEntry* rec = recommendGuideForDiagnostics(&m_result, fw_ok, pkg_old, ksp_n, loader_n);
        if (!rec && stock_st != OPENPAK_STOCK_OK) {
            rec = findGuideBySlug("03-fix-unknown-package3");
        }
        if (rec) {
            auto* recHdr = new brls::Header();
            recHdr->setTitle(std::string("Suggested Fix Guide: ") + rec->title);
            m_recommendBox->addView(recHdr);

            auto* desc = new brls::Label();
            desc->setText(std::string(rec->summary) + "\nStill stuck? Ask in OpenPak Community (" + communityHelpChannel() + ").");
            desc->setFontSize(15);
            desc->setTextColor(subtitleColor());
            desc->setMarginBottom(8);
            m_recommendBox->addView(desc);

            auto* btn = new brls::Button();
            btn->setStyle(&brls::BUTTONSTYLE_DEFAULT);
            btn->setText("Watch Fix Video");
            btn->setMarginBottom(16);
            btn->registerClickAction([rec](brls::View*) { openGuideModal(*rec); return true; });
            m_recommendBox->addView(btn);
        }
    }

    void confirmRepairDialog() {
        auto* dlg = new brls::Dialog(
            std::string(openpak_tr(STR_DIAG_CONFIRM_REPAIR)) + "\n\n" + openpak_tr(STR_DIAG_CONFIRM_BAK));
        dlg->setCancelable(true);
        dlg->addButton(openpak_tr(STR_HINT_CONFIRM_REPAIR), [this]() {
            std::string ip;
            {
                std::lock_guard<std::mutex> lk(m_state->mu);
                ip = m_state->ip;
            }
            char err[256]{};
            if (openpak_enable(ip.c_str(), err, sizeof(err)) && openpak_hosts_match(ip.c_str())) {
                {
                    std::lock_guard<std::mutex> lk(m_state->mu);
                    m_state->pending_reboot = true;
                }
                brls::Application::notify(openpak_tr(STR_DIAG_REPAIRED));
                runDiagnosticsAsync();
            } else {
                brls::Application::notify(openpak_tr(STR_DIAG_REPAIR_INCOMPLETE));
            }
        });
        dlg->addButton(openpak_tr(STR_HINT_CANCEL), []() {});
        dlg->open();
    }

    void saveDiagnosticsReport() {
        if (!m_hasResult) {
            brls::Application::notify("Run Diagnostics first.");
            return;
        }
        char report[768]{}, err[128]{};
        diag_report(&m_result, report, sizeof(report));
        mkdir(CONFIG_DIR, 0777);
        bool saved = openpak_write_file_atomic(
            CONFIG_DIR "/diagnostics.txt", report, std::strlen(report), err, sizeof(err));
        brls::Application::notify(openpak_tr(saved ? STR_DIAG_SAVED_OK : STR_DIAG_SAVE_FAILED));
    }
};

class DiagnosticsActivity : public brls::Activity {
public:
    explicit DiagnosticsActivity(std::shared_ptr<PatcherState> state)
        : m_state(std::move(state)) {}

    brls::View* createContentView() override {
        auto* frame = new brls::AppletFrame(new DiagnosticsView(m_state.get()));
        frame->setTitle(openpak_tr(STR_DIAG_TITLE));
        return frame;
    }

private:
    std::shared_ptr<PatcherState> m_state;
};

// ============================================================================
// Main Full-Screen Setup Wizard
// ============================================================================
class WizardView : public brls::Box {
public:
    explicit WizardView(std::shared_ptr<PatcherState> state)
        : m_state(std::move(state)), m_alive(std::make_shared<std::atomic<bool>>(true)) {
        this->setAxis(brls::Axis::COLUMN);
        this->setAlignItems(brls::AlignItems::STRETCH);

        {
            std::lock_guard<std::mutex> lk(m_state->mu);
            m_wantOpenPak = true;
            m_wantHoc = m_state->hoc_active;
            if (m_state->enabled) {
                m_mmcTarget = openpak_detected_mmc_target();
            } else if (m_state->running_emummc == 1 || m_state->emummc_configured) {
                m_mmcTarget = OPENPAK_MMC_EMUMMC;
            } else if (m_state->running_emummc == 0) {
                m_mmcTarget = OPENPAK_MMC_SYSMMC;
            } else {
                m_mmcTarget = OPENPAK_MMC_BOTH;
            }
        }

        auto* scroll = new brls::ScrollingFrame();
        scroll->setGrow(1.0f);

        auto* content = new brls::Box(brls::Axis::COLUMN);
        content->setPadding(36, 92, 32, 92);

        m_alertBox = new brls::Box(brls::Axis::COLUMN);
        content->addView(m_alertBox);

        m_progress = new brls::Label();
        m_progress->setFontSize(22);
        getAppletFrameItem()->setHintView(m_progress);

        m_stepHeader = new brls::Label();
        m_stepHeader->setFontSize(28);
        m_stepHeader->setMarginBottom(18);
        content->addView(m_stepHeader);

        m_summary = new brls::Label();
        m_summary->setFontSize(18);
        m_summary->setMarginBottom(22);
        content->addView(m_summary);

        m_stepBody = new brls::Box(brls::Axis::COLUMN);
        content->addView(m_stepBody);

        m_description = new brls::Label();
        m_description->setFontSize(18);
        m_description->setTextColor(subtitleColor());
        m_description->setMarginTop(24);
        m_description->setMarginLeft(16);
        content->addView(m_description);

        scroll->setContentView(content);
        this->addView(scroll);

        m_scroll = scroll;
        scroll->registerAction(openpak_tr(STR_HINT_DIAGNOSTICS), brls::ControllerButton::BUTTON_Y, [this](brls::View*) {
            brls::Application::pushActivity(new DiagnosticsActivity(m_state));
            return true;
        });

        // B goes back inside the wizard; on Step 1 lets AppletFrame handle exit
        scroll->registerAction(openpak_tr(STR_HINT_BACK), brls::ControllerButton::BUTTON_B, [this](brls::View*) {
            if (m_step == STEP_ATMOSPHERE_CHECK || m_step == STEP_CUSTOM_HOME_WARN) {
                m_step = STEP_NETWORK;
                renderStep(true);
                return true;
            }
            if (m_step == STEP_EXPERIENCE) {
                m_step = STEP_NETWORK;
                renderStep(true);
                return true;
            }
            if (m_step == STEP_MMC) {
                m_step = STEP_EXPERIENCE;
                renderStep(true);
                return true;
            }
            if (m_step == STEP_EXTRAS_REVIEW) {
                m_step = m_wantOpenPak ? STEP_MMC : STEP_NETWORK;
                renderStep(true);
                return true;
            }
            this->dismiss();
            return true;
        });

        m_state->addListener(m_alive, [this]() {
            refreshStatusAndAlerts();
        });

        refreshStatusAndAlerts();
        renderStep(false);
    }

    ~WizardView() override {
        m_alive->store(false);
    }

private:
    enum Step {
        STEP_NETWORK = 0,
        STEP_EXPERIENCE = 1,
        STEP_MMC = 2,
        STEP_EXTRAS_REVIEW = 3,
        STEP_ATMOSPHERE_CHECK = 4,
        STEP_CUSTOM_HOME_WARN = 5,
        STEP_APPLYING = 6,
        STEP_DONE = 7,
    };

    std::shared_ptr<PatcherState> m_state;
    std::shared_ptr<std::atomic<bool>> m_alive;

    Step m_step = STEP_NETWORK;
    bool m_wantOpenPak = true;
    bool m_wantHoc = false;
    bool m_hocAccepted = false;
    bool m_hocImportTuning = false;
    HocPreview m_hocPreview{};
    bool m_hasHocPreview = false;
    openpak_mmc_target m_mmcTarget = OPENPAK_MMC_EMUMMC;
    bool m_optAlbum = true;
    bool m_optFetchd = true;

    bool m_lastSuccess = false;
    std::string m_lastHeadline;
    std::string m_lastError;

    brls::Label* m_summary = nullptr;
    brls::Label* m_description = nullptr;
    brls::Box* m_alertBox = nullptr;
    brls::ScrollingFrame* m_scroll = nullptr;
    brls::Box* m_statusPage = nullptr;
    brls::Label* m_progress = nullptr;
    brls::Label* m_stepHeader = nullptr;
    brls::Box* m_stepBody = nullptr;
    brls::View* m_selectedOption = nullptr;

    brls::View* addOptionRow(
        const std::string& heading,
        const std::string& detail,
        const std::string& desc,
        bool selected,
        std::function<void()> onClick) {
        auto* cell = new brls::RadioCell();
        cell->title->setText(heading);
        if (!detail.empty()) {
            auto* value = new brls::Label();
            value->setText(detail);
            value->setFontSize(18);
            value->setMarginRight(18);
            value->setTextColor(subtitleColor());
            cell->addView(value, 1);
        }
        cell->getFocusEvent()->subscribe([this, desc](brls::View*) {
            m_description->setText(desc);
        });
        cell->setSelected(selected);
        cell->registerClickAction([cb = std::move(onClick)](brls::View*) {
            cb();
            return true;
        });
        cell->updateActionHint(brls::BUTTON_A, "Next");
        m_stepBody->addView(cell);
        if (selected) m_selectedOption = cell;

        return cell;
    }

    void refreshStatusAndAlerts() {
        bool enabled = false, fw_ok = false, assets = false, hoc_rec = true;
        bool has_rep = false, net_done = false;
        int pkg_old = 0;
        std::string fw, ip, rep_msg;
        {
            std::lock_guard<std::mutex> lk(m_state->mu);
            enabled = m_state->enabled;
            fw_ok = m_state->fw_supported;
            assets = m_state->assets_ready;
            hoc_rec = m_state->hoc_recovered;
            pkg_old = m_state->pkg_outdated;
            fw = m_state->firmware;
            ip = m_state->ip;
            has_rep = m_state->has_saved_report;
            rep_msg = m_state->saved_report_msg;
            net_done = m_state->net_refresh_done;
        }

        safeClearBox(m_alertBox, m_stepBody);

        auto addAlert = [this](const std::string& text, const GuideEntry* guide) {
            auto* lbl = new brls::Label();
            lbl->setText(text);
            lbl->setFontSize(16);
            lbl->setMarginBottom(guide ? 6 : 12);
            m_alertBox->addView(lbl);

            if (guide) {
                auto* btn = new brls::Button();
                btn->setStyle(&brls::BUTTONSTYLE_DEFAULT);
                btn->setText(std::string("Watch Fix Video: ") + guide->title);
                btn->setMarginBottom(14);
                btn->registerClickAction([guide](brls::View*) {
                    openGuideModal(*guide);
                    return true;
                });
                m_alertBox->addView(btn);
            }
        };

        if (!hoc_rec) {
            addAlert(openpak_tr(STR_HOC_RECOVERY_FAILED), findGuideBySlug("10-openpak-hoc"));
        } else if (!assets) {
            addAlert(openpak_tr(STR_ASSETS_MISSING), nullptr);
        } else if (enabled && !fw_ok) {
            char buf[256];
            std::snprintf(buf, sizeof(buf), openpak_tr(STR_UNSUPPORTED_FW_LAUNCH), fw.c_str());
            addAlert(buf, findGuideBySlug("02-update-firmware-atmosphere"));
        } else if (enabled && pkg_old > 0) {
            addAlert(openpak_tr(STR_BOOT_PKG_OUTDATED), findGuideBySlug("03-fix-unknown-package3"));
        } else if (enabled && net_done && redirectsChanged(ip)) {
            addAlert(openpak_tr(STR_REDIRECTS_CHANGED), nullptr);
        }

        if (has_rep) {
            auto* lbl = new brls::Label();
            lbl->setText(rep_msg);
            lbl->setFontSize(16);
            lbl->setMarginBottom(8);
            m_alertBox->addView(lbl);

            auto* row = new brls::Box(brls::Axis::ROW);
            row->setMarginBottom(14);

            auto* sendBtn = new brls::Button();
            sendBtn->setStyle(&brls::BUTTONSTYLE_PRIMARY);
            sendBtn->setText(openpak_tr(STR_HINT_SEND));
            sendBtn->setMarginRight(10);
            sendBtn->registerClickAction([this](brls::View*) { handleReportAction(1); return true; });
            row->addView(sendBtn);

            auto* alwaysBtn = new brls::Button();
            alwaysBtn->setStyle(&brls::BUTTONSTYLE_DEFAULT);
            alwaysBtn->setText(openpak_tr(STR_HINT_ALWAYS));
            alwaysBtn->setMarginRight(10);
            alwaysBtn->registerClickAction([this](brls::View*) { handleReportAction(2); return true; });
            row->addView(alwaysBtn);

            auto* dropBtn = new brls::Button();
            dropBtn->setStyle(&brls::BUTTONSTYLE_BORDERED);
            dropBtn->setText(openpak_tr(STR_HINT_DONT_SEND));
            dropBtn->setMarginRight(10);
            dropBtn->registerClickAction([this](brls::View*) { handleReportAction(3); return true; });
            row->addView(dropBtn);

            auto* neverBtn = new brls::Button();
            neverBtn->setStyle(&brls::BUTTONSTYLE_BORDERED);
            neverBtn->setText(openpak_tr(STR_HINT_NEVER));
            neverBtn->registerClickAction([this](brls::View*) { handleReportAction(4); return true; });
            row->addView(neverBtn);

            m_alertBox->addView(row);
        }
    }

    void handleReportAction(int action) {
        if (action == 3) {
            openpak_report_discard_all();
            {
                std::lock_guard<std::mutex> lk(m_state->mu);
                m_state->has_saved_report = false;
            }
            brls::Application::notify(openpak_tr(STR_REPORT_DISCARDED));
            refreshStatusAndAlerts();
            return;
        }
        if (action == 4) {
            openpak_report_set_consent(REPORT_NEVER);
            openpak_report_discard_all();
            {
                std::lock_guard<std::mutex> lk(m_state->mu);
                m_state->has_saved_report = false;
            }
            brls::Application::notify(openpak_tr(STR_REPORT_DISABLED));
            refreshStatusAndAlerts();
            return;
        }
        if (action == 2) {
            openpak_report_set_consent(REPORT_ALWAYS);
        }
        brls::Application::notify(openpak_tr(STR_REPORT_SENDING));
        auto alive = m_alive;
        m_state->spawnWorker([this, alive]() {
            char msg[256]{};
            {
                std::lock_guard<std::mutex> nlk(networkMutex());
                openpak_report_send_all(msg, sizeof(msg));
            }
            {
                std::lock_guard<std::mutex> lk(m_state->mu);
                m_state->has_saved_report = false;
            }
            brls::sync([this, alive, msg_s = std::string(msg)]() {
                if (!alive->load()) return;
                brls::Application::notify(msg_s.empty() ? openpak_tr(STR_REPORT_SENT) : msg_s);
                refreshStatusAndAlerts();
            });
        });
    }

    void showHocDisclosureDialog(std::function<void()> onAccepted) {
        auto* root = new brls::Box(brls::Axis::COLUMN);
        root->setPadding(22, 26, 18, 26);
        root->setWidth(760);

        auto* title = new brls::Label();
        title->setText(openpak_tr(STR_HOC_WARN_TITLE));
        title->setFontSize(22);
        title->setMarginBottom(10);
        root->addView(title);

        static constexpr openpak_str_id kLines[] = {
            STR_HOC_WARN_L1, STR_HOC_WARN_L2, STR_HOC_WARN_L3,
            STR_HOC_WARN_L4, STR_HOC_WARN_L5, STR_HOC_WARN_L6,
        };
        for (auto id : kLines) {
            auto* l = new brls::Label();
            l->setText(openpak_tr(id));
            l->setFontSize(16);
            l->setMarginBottom(6);
            root->addView(l);
        }

        auto* dlg = new brls::Dialog(root);
        dlg->setCancelable(true);
        dlg->addButton(openpak_tr(STR_HINT_HOC_ACCEPT), [this, cb = std::move(onAccepted)]() {
            m_hocAccepted = true;
            cb();
        });
        dlg->addButton(openpak_tr(STR_HINT_CANCEL), []() {});
        dlg->open();
    }

    void showHocImportDialog(const HocPreview& p, std::function<void(bool importExisting)> onChosen) {
        auto* root = new brls::Box(brls::Axis::COLUMN);
        root->setPadding(22, 26, 18, 26);
        root->setWidth(760);

        auto* title = new brls::Label();
        title->setText(openpak_tr(STR_HOC_IMP_TITLE));
        title->setFontSize(22);
        title->setMarginBottom(8);
        root->addView(title);

        auto* pathLbl = new brls::Label();
        pathLbl->setText(p.path ? p.path : "");
        pathLbl->setFontSize(15);
        pathLbl->setTextColor(subtitleColor());
        pathLbl->setMarginBottom(10);
        root->addView(pathLbl);

        if (p.valid) {
            char buf[256];
            std::snprintf(buf, sizeof(buf), openpak_tr(STR_HOC_IMP_DIFF), p.build ? p.build : "");
            auto* l1 = new brls::Label(); l1->setText(buf); l1->setFontSize(16); l1->setMarginBottom(6); root->addView(l1);
            std::snprintf(buf, sizeof(buf), openpak_tr(STR_HOC_IMP_ROW1), p.timing, p.voltage);
            auto* l2 = new brls::Label(); l2->setText(buf); l2->setFontSize(16); l2->setMarginBottom(4); root->addView(l2);
            std::snprintf(buf, sizeof(buf), openpak_tr(STR_HOC_IMP_ROW2), p.uv, p.other);
            auto* l3 = new brls::Label(); l3->setText(buf); l3->setFontSize(16); l3->setMarginBottom(8); root->addView(l3);
            auto* l4 = new brls::Label(); l4->setText(openpak_tr(STR_HOC_IMP_RISK)); l4->setFontSize(15); l4->setTextColor(subtitleColor()); root->addView(l4);
        } else {
            auto* l1 = new brls::Label();
            l1->setText(openpak_tr(STR_HOC_IMP_UNAVAIL));
            l1->setFontSize(16);
            l1->setMarginBottom(6);
            root->addView(l1);
            auto* l2 = new brls::Label();
            l2->setText(openpak_tr(p.build ? STR_HOC_IMP_LIMITS : STR_HOC_IMP_UNKNOWN));
            l2->setFontSize(15);
            l2->setTextColor(subtitleColor());
            root->addView(l2);
        }

        auto* dlg = new brls::Dialog(root);
        dlg->setCancelable(true);
        if (p.valid) {
            dlg->addButton(openpak_tr(STR_HINT_IMPORT_TUNING), [cb = onChosen]() { cb(true); });
        }
        dlg->addButton(openpak_tr(STR_HINT_USE_BUNDLED), [cb = onChosen]() { cb(false); });
        dlg->addButton(openpak_tr(STR_HINT_CANCEL), []() {});
        dlg->open();
    }

    void renderStep(bool refocus) {
        const bool numbered = m_step <= STEP_EXTRAS_REVIEW &&
                              (m_step != STEP_EXTRAS_REVIEW || m_wantOpenPak);
        m_progress->setText(numbered ? std::to_string(m_step + 1) + "/4" : "");

        if (m_step == STEP_APPLYING || m_step == STEP_DONE) {
            showStatusPage();
            return;
        }
        m_scroll->setVisibility(brls::Visibility::VISIBLE);
        m_selectedOption = nullptr;
        safeClearBox(m_stepBody, this);

        bool enabled = false, hoc = false, fw_ok = false, assets = false, emu_cfg = false;
        int run_emu = -1;
        openpak_stock_state stock_st = OPENPAK_STOCK_OK;
        openpak_home_info home_inf{};
        std::string fw, stock_ver;
        {
            std::lock_guard<std::mutex> lk(m_state->mu);
            enabled = m_state->enabled;
            hoc = m_state->hoc_active;
            fw_ok = m_state->fw_supported;
            assets = m_state->assets_ready;
            emu_cfg = m_state->emummc_configured;
            run_emu = m_state->running_emummc;
            fw = m_state->firmware;
            stock_st = m_state->stock_state;
            stock_ver = m_state->stock_version;
            home_inf = m_state->home_info;
        }

        brls::View* firstFocus = nullptr;
        m_description->setText("");
        m_description->setVisibility(m_step == STEP_EXTRAS_REVIEW ? brls::Visibility::GONE : brls::Visibility::VISIBLE);
        m_summary->setVisibility(m_step >= STEP_MMC ? brls::Visibility::VISIBLE : brls::Visibility::GONE);

        if (m_step == STEP_NETWORK) {
            m_stepHeader->setText("Choose a network");

            std::string openpakDetail = enabled ? "Current" : "Recommended";
            std::string openpakDesc = "Play online and use OpenPak services.";
            if (stock_st == OPENPAK_STOCK_CUSTOM) {
                openpakDetail = "Custom Atmosphère";
                openpakDesc = "Custom Atmosphère detected. Official Atmosphère 1.12.3 is required before enabling OpenPak.";
            } else if (stock_st == OPENPAK_STOCK_OUTDATED) {
                openpakDetail = "Update needed";
                openpakDesc = "Older Atmosphère detected on SD. Update to official Atmosphère 1.12.3 before enabling OpenPak.";
            } else if (stock_st == OPENPAK_STOCK_MISSING || stock_st == OPENPAK_STOCK_WRONG_SIZE) {
                openpakDetail = "Atmosphère required";
                openpakDesc = "Official Atmosphère 1.12.3 is required in /atmosphere/package3 before enabling OpenPak.";
            } else if (home_inf.kind != OPENPAK_HOME_STOCK) {
                openpakDesc = std::string("Play online and use OpenPak services. (") +
                              (home_inf.name[0] ? home_inf.name : "Custom HOME") +
                              " detected — some HOME branding will be skipped.)";
            }

            firstFocus = addOptionRow(
                "OpenPak",
                openpakDetail,
                openpakDesc,
                m_wantOpenPak,
                [this, stock_st, home_kind = home_inf.kind]() {
                    m_wantOpenPak = true;
                    if (stock_st != OPENPAK_STOCK_OK) {
                        m_step = STEP_ATMOSPHERE_CHECK;
                    } else if (home_kind != OPENPAK_HOME_STOCK) {
                        m_step = STEP_CUSTOM_HOME_WARN;
                    } else {
                        m_step = STEP_EXPERIENCE;
                    }
                    renderStep(true);
                });

            addOptionRow(
                "Nintendo",
                !enabled ? "Current" : "",
                "Remove OpenPak and reconnect to Nintendo.",
                !m_wantOpenPak,
                [this]() {
                    m_wantOpenPak = false;
                    m_wantHoc = false;
                    m_step = STEP_EXTRAS_REVIEW;
                    renderStep(true);
                });
        } else if (m_step == STEP_ATMOSPHERE_CHECK) {
            if (stock_st == OPENPAK_STOCK_CUSTOM) {
                m_stepHeader->setText("Custom Atmosphère detected");
                m_summary->setText(
                    "OpenPak found a custom or modified /atmosphere/package3 on your SD card. "
                    "OpenPak requires official Atmosphère 1.12.3 (5a18bc2f0) and will not overwrite "
                    "custom CFW files on the console to avoid boot issues.");
            } else if (stock_st == OPENPAK_STOCK_OUTDATED) {
                m_stepHeader->setText("Outdated Atmosphère detected");
                m_summary->setText(
                    "Your SD card has Atmosphère " +
                    (stock_ver.empty() ? std::string("an older version") : stock_ver) +
                    " in /atmosphere/package3. Update to official Atmosphère 1.12.3 (5a18bc2f0) "
                    "from a PC before enabling OpenPak.");
            } else if (stock_st == OPENPAK_STOCK_WRONG_SIZE) {
                m_stepHeader->setText("Unsupported Atmosphère package");
                m_summary->setText(
                    "/atmosphere/package3 does not match the expected size. Restore official "
                    "Atmosphère 1.12.3 (5a18bc2f0) from a PC before enabling OpenPak.");
            } else {
                m_stepHeader->setText("Official Atmosphère missing");
                m_summary->setText(
                    "/atmosphere/package3 was not found on your SD card. Install official "
                    "Atmosphère 1.12.3 (5a18bc2f0) from a PC before enabling OpenPak.");
            }

            m_stepBody->addView(makeInfoRow("Detected on SD", stockStateLabel(stock_st, stock_ver)));
            m_stepBody->addView(makeInfoRow("Required", "Official Atmosphère 1.12.3 (5a18bc2f0)"));
            m_stepBody->addView(makeInfoRow("Recommended fix", "OpenPak SD Tool on PC (backs up SD first)"));

            auto* actions = new brls::Box(brls::Axis::ROW);
            actions->setMarginTop(24);
            actions->setAlignItems(brls::AlignItems::CENTER);

            const std::string pcDesc = "View step-by-step instructions to back up your SD card and install official Atmosphère with OpenPak SD Tool on PC.";
            auto* pcBtn = new brls::Button();
            pcBtn->setStyle(&brls::BUTTONSTYLE_PRIMARY);
            pcBtn->setText("PC Fix Steps");
            pcBtn->setMarginRight(12);
            pcBtn->getFocusEvent()->subscribe([this, pcDesc](brls::View*) {
                m_description->setText(pcDesc);
            });
            pcBtn->registerClickAction([stock_st, stock_ver](brls::View*) {
                showSdToolFixDialog(stock_st, stock_ver);
                return true;
            });
            actions->addView(pcBtn);
            firstFocus = pcBtn;
            m_description->setText(pcDesc);

            if (const auto* guide = findGuideBySlug("03-fix-unknown-package3")) {
                auto* videoBtn = new brls::Button();
                videoBtn->setStyle(&brls::BUTTONSTYLE_DEFAULT);
                videoBtn->setText("Watch Fix Video");
                videoBtn->setMarginRight(12);
                videoBtn->getFocusEvent()->subscribe([this](brls::View*) {
                    m_description->setText("Watch the guided walkthrough for restoring official Atmosphère 1.12.3.");
                });
                videoBtn->registerClickAction([guide](brls::View*) {
                    openGuideModal(*guide);
                    return true;
                });
                actions->addView(videoBtn);
            }

            auto* secondaryBtn = new brls::Button();
            secondaryBtn->setStyle(&brls::BUTTONSTYLE_BORDERED);
            if (enabled) {
                secondaryBtn->setText("Switch to Nintendo");
                secondaryBtn->getFocusEvent()->subscribe([this](brls::View*) {
                    m_description->setText("Remove OpenPak and reconnect to Nintendo's servers.");
                });
                secondaryBtn->registerClickAction([this](brls::View*) {
                    m_wantOpenPak = false;
                    m_wantHoc = false;
                    m_step = STEP_EXTRAS_REVIEW;
                    renderStep(true);
                    return true;
                });
            } else {
                secondaryBtn->setText(openpak_tr(STR_HINT_BACK));
                secondaryBtn->getFocusEvent()->subscribe([this](brls::View*) {
                    m_description->setText("Return to network selection.");
                });
                secondaryBtn->registerClickAction([this](brls::View*) {
                    m_step = STEP_NETWORK;
                    renderStep(true);
                    return true;
                });
            }
            actions->addView(secondaryBtn);

            m_stepBody->addView(actions);
        } else if (m_step == STEP_CUSTOM_HOME_WARN) {
            std::string homeName = home_inf.name[0] ? std::string(home_inf.name) : std::string("Custom HOME");
            m_stepHeader->setText(homeName + " detected");
            if (home_inf.kind == OPENPAK_HOME_REPLACEMENT) {
                m_summary->setText(
                    "OpenPak will keep " + homeName + " untouched, but some built-in HOME features "
                    "will not appear while a custom HOME menu replaces the stock HOME menu. "
                    "Online play and OpenPak services will still work.");
            } else {
                m_summary->setText(
                    "OpenPak will preserve your custom theme files, so OpenPak visual branding will "
                    "be skipped where your theme overrides the same files. Online play, OpenPak eShop, "
                    "and OpenPak Community will still work.");
            }

            m_stepBody->addView(makeInfoRow("Detected on SD", customHomeLabel(home_inf)));
            m_stepBody->addView(makeInfoRow("Missing features", customHomeMissingFeatures(home_inf)));
            m_stepBody->addView(makeInfoRow("Still works", "Online play, OpenPak eShop, Community, Cloud Saves & News"));

            auto* actions = new brls::Box(brls::Axis::ROW);
            actions->setMarginTop(24);
            actions->setAlignItems(brls::AlignItems::CENTER);

            const std::string contDesc = "Continue OpenPak setup while keeping your custom HOME menu or theme untouched.";
            auto* continueBtn = new brls::Button();
            continueBtn->setStyle(&brls::BUTTONSTYLE_PRIMARY);
            continueBtn->setText("Continue setup");
            continueBtn->setMarginRight(12);
            continueBtn->getFocusEvent()->subscribe([this, contDesc](brls::View*) {
                m_description->setText(contDesc);
            });
            continueBtn->registerClickAction([this](brls::View*) {
                m_step = STEP_EXPERIENCE;
                renderStep(true);
                return true;
            });
            actions->addView(continueBtn);
            firstFocus = continueBtn;
            m_description->setText(contDesc);

            auto* backBtn = new brls::Button();
            backBtn->setStyle(&brls::BUTTONSTYLE_BORDERED);
            backBtn->setText(openpak_tr(STR_HINT_BACK));
            backBtn->getFocusEvent()->subscribe([this](brls::View*) {
                m_description->setText("Return to network selection.");
            });
            backBtn->registerClickAction([this](brls::View*) {
                m_step = STEP_NETWORK;
                renderStep(true);
                return true;
            });
            actions->addView(backBtn);

            m_stepBody->addView(actions);
        } else if (m_step == STEP_EXPERIENCE) {
            m_stepHeader->setText("Choose your OpenPak setup");

            firstFocus = addOptionRow(
                "Standard",
                (enabled && !hoc) ? "Current" : "Recommended",
                "Use standard clock speeds.",
                !m_wantHoc,
                [this]() {
                    m_wantHoc = false;
                    m_hocImportTuning = false;
                    m_step = STEP_MMC;
                    renderStep(true);
                });

            addOptionRow(
                "Horizon-OC",
                (enabled && hoc) ? "Current · Experimental" : "Experimental",
                "Enable overclocking and memory tuning.",
                m_wantHoc,
                [this]() {
                    auto proceedHoc = [this]() {
                        m_wantHoc = true;
                        m_hasHocPreview = openpak_hoc_preview(&m_hocPreview);
                        if (m_hasHocPreview) {
                            showHocImportDialog(m_hocPreview, [this](bool importExisting) {
                                m_hocImportTuning = importExisting;
                                m_step = STEP_MMC;
                                renderStep(true);
                            });
                        } else {
                            m_hocImportTuning = false;
                            m_step = STEP_MMC;
                            renderStep(true);
                        }
                    };
                    if (!m_hocAccepted && !openpak_hoc_accepted()) {
                        showHocDisclosureDialog(proceedHoc);
                    } else {
                        proceedHoc();
                    }
                });

        } else if (m_step == STEP_MMC) {
            std::string det = "Running on ";
            det += (run_emu == 1) ? "emuMMC" : (run_emu == 0) ? "sysMMC" : "Unknown";
            det += emu_cfg ? "  ·  emuMMC configured" : "  ·  emuMMC not configured";

            m_stepHeader->setText("Where to use OpenPak");
            m_summary->setText(det);

            firstFocus = addOptionRow(
                "emuMMC Only",
                (run_emu == 1 || emu_cfg) ? "Recommended" : "",
                "Use OpenPak on the SD card system.",
                m_mmcTarget == OPENPAK_MMC_EMUMMC,
                [this]() {
                    m_mmcTarget = OPENPAK_MMC_EMUMMC;
                    m_step = STEP_EXTRAS_REVIEW;
                    renderStep(true);
                });

            addOptionRow(
                "sysMMC Only",
                (run_emu == 0 && !emu_cfg) ? "Detected" : "",
                "Use OpenPak on the internal system.",
                m_mmcTarget == OPENPAK_MMC_SYSMMC,
                [this]() {
                    m_mmcTarget = OPENPAK_MMC_SYSMMC;
                    m_step = STEP_EXTRAS_REVIEW;
                    renderStep(true);
                });

            addOptionRow(
                "Both",
                "",
                "Use OpenPak on both systems.",
                m_mmcTarget == OPENPAK_MMC_BOTH,
                [this]() {
                    m_mmcTarget = OPENPAK_MMC_BOTH;
                    m_step = STEP_EXTRAS_REVIEW;
                    renderStep(true);
                });

        } else if (m_step == STEP_EXTRAS_REVIEW) {
            m_stepHeader->setText(m_wantOpenPak ? "Review your setup" : "Restore Nintendo");
            if (!m_wantOpenPak) m_summary->setText("Remove OpenPak settings, certificates, boot files and optional modules from the SD card.");

            if (m_wantOpenPak) {
                auto* albumCell = new brls::BooleanCell();
                albumCell->init("Open Album normally (hold R for Homebrew Menu)", m_optAlbum, [this](bool v) {
                    m_optAlbum = v;
                });
                m_stepBody->addView(albumCell);
                firstFocus = albumCell;

                auto* fetchdCell = new brls::BooleanCell();
                fetchdCell->init("Update network settings automatically", m_optFetchd, [this](bool v) {
                    m_optFetchd = v;
                });
                m_stepBody->addView(fetchdCell);

                bool has_keys = fileExists("/switch/prod.keys") || fileExists("/bootloader/prod.keys");
                m_stepBody->addView(makeInfoRow(
                    "Cloud saves",
                    has_keys ? "Ready" : "Optional · prod.keys missing"));
            }

            if (m_wantOpenPak) {
                std::string summary = m_wantHoc ? "OpenPak + Horizon-OC" : "Standard OpenPak";
                if (m_wantHoc) summary += m_hocImportTuning ? " (existing tuning)" : " (defaults)";
                m_summary->setText(summary + "  ·  " + mmcTargetName(m_mmcTarget));
            }

            auto* applyBtn = new brls::Button();
            applyBtn->setStyle(&brls::BUTTONSTYLE_PRIMARY);
            applyBtn->setText(m_wantOpenPak ? "Apply setup" : "Remove OpenPak");
            applyBtn->setMarginTop(26);
            applyBtn->registerClickAction([this, fw_ok, assets, fw](brls::View*) {
                if (m_wantOpenPak && !assets) {
                    brls::Application::notify(openpak_tr(STR_ASSETS_MISSING_ENABLE));
                    return true;
                }
                if (m_wantOpenPak && !fw_ok) {
                    char buf[256];
                    std::snprintf(buf, sizeof(buf), openpak_tr(STR_UNSUPPORTED_FW_ENABLE), OPENPAK_FIRMWARE, fw.c_str());
                    brls::Application::notify(buf);
                    if (const auto* g = findGuideBySlug("02-update-firmware-atmosphere")) openGuideModal(*g);
                    return true;
                }
                startApplyAsync();
                return true;
            });
            applyBtn->updateActionHint(brls::BUTTON_A, m_wantOpenPak ? "Apply" : "Remove");
            m_stepBody->addView(applyBtn);
            if (!firstFocus) firstFocus = applyBtn;
        }

        if (m_selectedOption) firstFocus = m_selectedOption;
        if (refocus && firstFocus) {
            brls::Application::giveFocus(firstFocus);
        }
        if (m_statusPage) {
            removeView(m_statusPage);
            m_statusPage = nullptr;
        }
    }

    void showStatusPage() {
        const bool applying = m_step == STEP_APPLYING;
        auto* page = new brls::Box(brls::Axis::COLUMN);
        page->setGrow(1);
        page->setPadding(24, 80, 24, 80);
        page->setJustifyContent(brls::JustifyContent::CENTER);
        page->setFocusable(true);
        page->setHideHighlight(true);
        auto line = [page](const std::string& text, int size) {
            if (text.empty()) return;
            auto* label = new brls::Label();
            label->setFontSize(size);
            label->setHorizontalAlign(brls::HorizontalAlign::CENTER);
            label->setText(text);
            label->setMarginBottom(12);
            page->addView(label);
        };

        if (applying) {
            auto* spinner = new brls::ProgressSpinner(brls::ProgressSpinnerSize::LARGE);
            spinner->setAlignSelf(brls::AlignSelf::CENTER);
            spinner->setWidth(72);
            spinner->setHeight(72);
            spinner->setMarginBottom(24);
            page->addView(spinner);
            line(m_wantOpenPak ? "Applying setup…" : "Restoring Nintendo…", 32);
            line("Keep your console on.", 20);

        } else {
            line(m_lastSuccess ? "Setup complete" : "Setup failed", 32);
            line(m_lastHeadline, 20);
            const GuideEntry* guide = nullptr;
            if (m_lastSuccess) {
                std::lock_guard<std::mutex> lk(m_state->mu);
                line(m_state->loader_note, 16);
                line(m_state->album_note, 16);
                line(m_state->ksp_note, 16);
                line(m_state->fetchd_note, 16);
                if (!m_state->loader_note.empty())
                    guide = findGuideBySlug("06-fix-boot-config-changed");
                else if (m_state->ksp_note.find("prod.keys") != std::string::npos)
                    guide = findGuideBySlug("09-fix-cloud-saves-prodkeys");
                page->registerAction(openpak_tr(STR_HINT_REBOOT_NOW), brls::BUTTON_A,
                    [](brls::View*) { rebootConsole(); return true; });
                page->registerAction("Done", brls::BUTTON_B,
                    [](brls::View*) { brls::Application::quit(); return true; });
            } else {
                guide = recommendGuideForError(m_lastError);
                page->registerAction(openpak_tr(STR_HINT_BACK), brls::BUTTON_B, [this](brls::View*) {
                    m_step = STEP_EXTRAS_REVIEW;
                    renderStep(true);
                    return true;
                });
            }
            if (guide) {
                line(guide->title, 18);
                page->registerAction("Fix video", m_lastSuccess ? brls::BUTTON_X : brls::BUTTON_A,
                    [guide](brls::View*) { openGuideModal(*guide); return true; });
            }
        }

        m_scroll->setVisibility(brls::Visibility::GONE);
        addView(page);
        // Keep the native footer visible without allowing Back during SD writes.
        getAppletFrame()->setActionAvailable(brls::BUTTON_B, !applying);
        brls::Application::setGlobalQuit(!applying);
        brls::Application::giveFocus(page);
        if (m_statusPage) removeView(m_statusPage);
        m_statusPage = page;
    }

    void startApplyAsync() {
        m_step = STEP_APPLYING;
        renderStep(false);

        bool want_openpak = m_wantOpenPak;
        bool want_hoc = m_wantHoc;
        bool import_hoc = m_hocImportTuning && m_hasHocPreview;
        HocPreview preview_copy = m_hocPreview;
        openpak_mmc_target target = m_mmcTarget;
        bool opt_album = m_optAlbum;
        bool opt_fetchd = m_optFetchd;
        std::string ip;
        bool was_enabled = false, was_hoc = false;
        {
            std::lock_guard<std::mutex> lk(m_state->mu);
            ip = m_state->ip;
            was_enabled = m_state->enabled;
            was_hoc = m_state->hoc_active;
        }
        bool again = (want_openpak == was_enabled) && (!want_openpak || (want_hoc == was_hoc));
        const char* mode_label = !want_openpak ? "Nintendo" : (want_hoc ? "OpenPak + HOC" : "OpenPak");

        auto alive = m_alive;
        m_state->spawnWorker([this, alive, want_openpak, want_hoc, import_hoc, preview_copy, target, opt_album, opt_fetchd, ip, again, mode_label]() {
            char err[256]{};
            openpak_set_mmc_target(target);

            bool applied = openpak_hoc_begin_import(want_openpak && want_hoc, import_hoc ? &preview_copy : nullptr, err, sizeof(err));
            if (applied) {
                applied = want_openpak ? openpak_system_install(err, sizeof(err))
                                       : openpak_system_remove(err, sizeof(err));
            }
            if (applied) {
                if (want_openpak) {
                    int bundles = openpak_ca_install(err, sizeof(err));
                    int patches = openpak_patches_install();
                    {
                        char news_err[128]{};
                        openpak_news_reset_once(news_err, sizeof(news_err));
                    }
                    openpak_news_subscribe();
                    {
                        char ns_err[128]{};
                        openpak_nssettings_ensure(ns_err, sizeof(ns_err));
                    }
                    applied = bundles > 0 && patches > 0;
                    if (!applied) std::snprintf(err, sizeof(err), "%s", openpak_tr(STR_ERR_CERT_SYS_SETUP));
                } else {
                    openpak_ca_remove(err, sizeof(err));
                    openpak_patches_remove();
                    openpak_news_unsubscribe();
                }
            }
            if (applied) {
                applied = want_openpak ? openpak_enable(ip.c_str(), err, sizeof(err))
                                       : openpak_disable(err, sizeof(err));
            }
            applied = openpak_hoc_finish(applied, err, sizeof(err));
            bool now_hoc = openpak_hoc_active();

            char loader_n[320]{}, album_n[320]{}, ksp_n[320]{}, fetchd_n[320]{};
            bool album_ok = false;
            if (applied) {
                char kip[64]{};
                if (want_openpak && !now_hoc && openpak_loader_override(kip, sizeof(kip))) {
                    std::snprintf(loader_n, sizeof(loader_n), openpak_tr(STR_LOADER_OVERRIDE), kip);
                }
                if (want_openpak) {
                    if (opt_album) {
                        album_ok = openpak_album_install(album_n, sizeof(album_n));
                        if (album_ok) std::snprintf(album_n, sizeof(album_n), "%s", openpak_tr(STR_ALBUM_NOTE));
                    }
                    std::snprintf(ksp_n, sizeof(ksp_n), "%s", openpak_ksp_note());
                    if (opt_fetchd) {
                        openpak_fetchd_install(fetchd_n, sizeof(fetchd_n));
                    } else {
                        openpak_fetchd_remove(fetchd_n, sizeof(fetchd_n));
                    }
                } else {
                    album_ok = openpak_album_remove(album_n, sizeof(album_n));
                    if (album_ok) album_n[0] = '\0';
                    std::snprintf(ksp_n, sizeof(ksp_n), "%s", openpak_ksp_note());
                    openpak_fetchd_remove(fetchd_n, sizeof(fetchd_n));
                }
            } else {
                openpak_report_failure(want_openpak ? "install" : "remove", nullptr, err);
            }

            {
                std::lock_guard<std::mutex> lk(m_state->mu);
                m_state->hoc_active = now_hoc;
                if (applied) {
                    m_state->enabled = want_openpak;
                    m_state->pending_reboot = true;
                    m_state->pkg_outdated = want_openpak ? openpak_package_outdated() : 0;
                    m_state->loader_note = loader_n;
                    m_state->album_note = album_n;
                    m_state->album_ok = album_ok;
                    m_state->ksp_note = ksp_n;
                    m_state->fetchd_note = fetchd_n;
                } else {
                    char rep_buf[384]{};
                    if (openpak_report_offer(rep_buf, sizeof(rep_buf), openpak_tr(STR_REPORT_SAVED))) {
                        m_state->has_saved_report = true;
                        m_state->saved_report_msg = rep_buf;
                    }
                }
            }

            char headline[384]{};
            if (applied) {
                std::snprintf(headline, sizeof(headline),
                              openpak_tr(again ? STR_SETUP_UPDATED : STR_SETUP_SELECTED), mode_label);
            } else {
                std::snprintf(headline, sizeof(headline), openpak_tr(STR_FAILED_PREFIX), err);
            }

            std::string hl_s(headline);
            std::string err_s(err);
            m_state->notify();
            brls::sync([this, alive, applied, hl_s, err_s]() {
                if (!alive->load()) return;
                m_lastSuccess = applied;
                m_lastHeadline = hl_s;
                m_lastError = err_s;
                m_step = STEP_DONE;
                renderStep(true);
            });
        });
    }
};

// ============================================================================
// Main Activity
// ============================================================================
class PatcherActivity : public brls::Activity {
public:
    explicit PatcherActivity(std::shared_ptr<PatcherState> state)
        : m_state(std::move(state)) {}

    brls::View* createContentView() override {
        auto* frame = new brls::AppletFrame(new WizardView(m_state));
        frame->setTitle("OpenPak Switch Patcher");
        return frame;
    }

private:
    std::shared_ptr<PatcherState> m_state;
};

} // namespace

int main(int argc, char* argv[]) {
    (void)argc;
    (void)argv;

    uiLogReset();
    uiLog("BOOT", std::string("main start, romfs=") + (g_assets_ready ? "ok" : "FAIL"));

    brls::Logger::setLogLevel(brls::LogLevel::LOG_INFO);
    brls::Logger::getLogEvent()->subscribe([](brls::Logger::TimePoint, brls::LogLevel level, const std::string& log) {
        if (level > brls::LogLevel::LOG_INFO) return;
        const char* tag = "BRLS_INF";
        if (level == brls::LogLevel::LOG_ERROR) tag = "BRLS_ERR";
        else if (level == brls::LogLevel::LOG_WARNING) tag = "BRLS_WRN";
        uiLog(tag, log);
    });

    brls::Platform::APP_LOCALE_DEFAULT = brls::LOCALE_EN_US;

    auto state = std::make_shared<PatcherState>();
    bool app_inited = false;
    bool exited_cleanly = false;

    try {
        if (!brls::Application::init()) {
            uiLog("FATAL", "brls::Application::init() returned false");
            openpak_report_failure("startup", nullptr, "Could not start the Borealis display");
            return EXIT_FAILURE;
        }
        app_inited = true;

        brls::Application::createWindow("OpenPak Switch Patcher");
        brls::Application::setGlobalQuit(true);

        state->initAtLaunch();

        brls::Application::pushActivity(new PatcherActivity(state));
        state->startBackgroundRefresh();

        while (brls::Application::mainLoop()) {
        }
        exited_cleanly = true;
    } catch (const std::exception& e) {
        uiLog("EXCEPTION", e.what());
        openpak_report_failure("ui_exception", nullptr, e.what());
    } catch (...) {
        uiLog("EXCEPTION", "unknown C++ exception");
        openpak_report_failure("ui_exception", nullptr, "unknown C++ exception");
    }

    state->joinWorkers();
    if (app_inited && !exited_cleanly) {
        try {
            brls::Application::quit();
            brls::Application::mainLoop();
        } catch (...) {
            brls::Threading::stop();
        }
    }
    return exited_cleanly ? EXIT_SUCCESS : EXIT_FAILURE;
}
