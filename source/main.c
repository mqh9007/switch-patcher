// OpenPak Switch Patcher — flips a CFW Switch between Nintendo's servers and OpenPak's.
//
// Selecting Network writes a marked block of dns_mitm host rules (or takes it back out) and
// then offers the reboot that makes it live. The address lives in /switch/openpak/server.txt
// and is edited with the system keyboard.
//
// Ships as the OpenPak eShop title 01FE000000000000 (an NSP); the eShop delivers its updates.
// Drawn straight to the framebuffer with FreeType text: no SDL, no EGL. Palette follows
// openpak.org's dark theme.
//
// Written from scratch against libnx: no code from any other homebrew.
#include "gfx.h"
#include "diagnostics.h"
#include "ca.h"
#include "system.h"
#include "hosts.h"
#include "netfetch.h"
#include "news.h"
#include "nssettings.h"
#include "installtrust.h"
#include "crash.h"
#include "logo.h"
#include "text.h"

#include <stdio.h>
#include <string.h>
#include <switch.h>
#include <sys/stat.h>

#define CONFIG_DIR  "/switch/openpak"
#define CONFIG_PATH CONFIG_DIR "/server.txt"
// OpenPak's server, baked in: the point of this tool is that nobody has to look an address
// up. Override at build time with -DOPENPAK_SERVER=\"1.2.3.4\".
#ifndef OPENPAK_SERVER
#define OPENPAK_SERVER "145.241.199.19"
#endif

// openpak.org's dark theme.
static const Color PAPER   = {0x10, 0x11, 0x14, 255};
static const Color RAISED  = {0x1c, 0x1e, 0x24, 255};
static const Color SELECT  = {0x23, 0x2a, 0x3d, 255};
static const Color LINE    = {0x26, 0x28, 0x2e, 255};
static const Color INK     = {0xe9, 0xea, 0xee, 255};
static const Color STRONG  = {0xff, 0xff, 0xff, 255};
static const Color MUTED   = {0x8a, 0x8e, 0x99, 255};
static const Color ACCENT  = {0x2f, 0x56, 0xd0, 255};
static const Color OK      = {0x3d, 0xc0, 0x7c, 255};
static const Color OK_BG   = {0x14, 0x2c, 0x20, 255};
static const Color WARN    = {0xe0, 0xa8, 0x50, 255};
static const Color WARN_BG = {0x2c, 0x24, 0x14, 255};

#define PX_DISPLAY 46
#define PX_TITLE   34
#define PX_BODY    24
#define PX_LABEL   19

// The whole tool is one choice: which network this console talks to. Choosing
// OpenPak installs everything OpenPak needs together — hosts, CA, News patches
// and the store-trust boot package; choosing Nintendo removes all of it.
enum { IT_NINTENDO, IT_OPENPAK, IT_HOC, IT_COUNT };
static const char *const item_labels[IT_COUNT] = {"Nintendo", "OpenPak", "OpenPak + HOC"};
static bool hoc_active;
static int current_mode(bool on) { return !on ? IT_NINTENDO : hoc_active ? IT_HOC : IT_OPENPAK; }

// server.txt when the user set one; otherwise the network profile's server address when
// there is one (so moving the server is not a new NRO), else the built-in one.
static void load_ip(char *ip, size_t len) {
    const char *from_profile = openpak_active_policy()->address;
    snprintf(ip, len, "%s", from_profile[0] ? from_profile : OPENPAK_SERVER);
    FILE *f = fopen(CONFIG_PATH, "rb");
    if (!f) return;                       // never configured: the default stands
    char saved[64] = {0};
    if (fgets(saved, sizeof(saved), f)) {
        saved[strcspn(saved, "\r\n")] = '\0';
        if (saved[0]) snprintf(ip, len, "%s", saved);
    }
    fclose(f);
}

// The console is only told, never changed: the hosts files stay as they are until the
// user selects OpenPak again (docs/signed-ceiling.md, client rule 5).
#define REDIRECTS_CHANGED "OpenPak updated the Switch's network redirects. Re-apply OpenPak and reboot to use them."
static bool redirects_changed(const char *ip) {
    // openpak-fetchd keeps the hosts block current on its own: nothing for the player to re-apply.
    if (openpak_fetchd_active()) return false;
    char installed[65], pending[65];
    if (!openpak_installed_digest(installed)) return false;
    openpak_pending_digest(ip, pending);
    return pending[0] && strcmp(installed, pending) != 0;
}

static void save_ip(const char *ip) {
    mkdir(CONFIG_DIR, 0777);
    FILE *f = fopen(CONFIG_PATH, "wb");
    if (!f) return;
    fprintf(f, "%s\n", ip);
    fclose(f);
}

// Kept for the config file and the build-time define; the interface never asks.
__attribute__((unused)) static bool prompt_ip(char *ip, size_t len) {
    SwkbdConfig kbd;
    if (R_FAILED(swkbdCreate(&kbd, 0))) return false;
    swkbdConfigMakePresetDefault(&kbd);
    swkbdConfigSetHeaderText(&kbd, "OpenPak server address");
    swkbdConfigSetSubText(&kbd, "IP or hostname of your OpenPak server");
    swkbdConfigSetInitialText(&kbd, ip);
    char out[64] = {0};
    Result rc = swkbdShow(&kbd, out, sizeof(out));
    swkbdClose(&kbd);
    if (R_FAILED(rc) || !out[0]) return false;
    snprintf(ip, len, "%s", out);
    return true;
}

// dns_mitm reads the hosts files at boot, so the tool offers the reboot itself rather than
// sending the user to the power menu.
static void reboot_console(void) {
    if (R_FAILED(spsmInitialize())) return;
    spsmShutdown(true);
    spsmExit();
}

// A button glyph and its caption, returning the width consumed so hints can flow.
static int draw_hint(int x, int y, const char *glyph, const char *caption) {
    const int r = 18;
    gfx_circle(x + r, y + r, r, RAISED);
    gfx_circle(x + r, y + r, r, RAISED);
    txt_draw(x + r, y + r - PX_LABEL / 2 - 3, PX_LABEL, TXT_CENTER, INK, "%s", glyph);
    int w = txt_draw(x + r * 2 + 12, y + r - PX_BODY / 2 - 2, PX_BODY, TXT_LEFT, MUTED, "%s", caption);
    return r * 2 + 12 + w + 38;
}

static void draw_item(int x, int y, int w, int h, bool selected,
                      const char *label, const char *value, Color value_color) {
    if (selected) {
        gfx_rounded(x, y, w, h, 12, SELECT);
        gfx_rounded(x, y + 10, 4, h - 20, 2, ACCENT);
    }
    txt_draw(x + 26, y + h / 2 - PX_BODY / 2 - 2, PX_BODY, TXT_LEFT, selected ? STRONG : INK, "%s", label);
    if (value && value[0])
        txt_draw(x + w - 26, y + h / 2 - PX_BODY / 2 - 2, PX_BODY, TXT_RIGHT, value_color, "%s", value);
}

// What the online check at launch had to say ("" = it went through).
static char net_note[128];
// Set after enable when a KIP in /atmosphere/kips takes the place of OpenPak's Loader.
static char loader_note[160];
// What the Album does now, after enable; why override_config.ini was left alone, after either.
#define ALBUM_NOTE "Album now opens the Album — hold R on Album for the Homebrew Menu"
static char album_note[160];
static bool album_ok;
// Why Save Data Cloud was not set up (or kept), after either; "" when it went through.
static char ksp_note[160];
// Why the hosts updater (openpak-fetchd) was not installed or not fully removed; "" when it went through.
static char fetchd_note[160];

static void render_hoc_preview(const HocPreview *p) {
    gfx_begin();
    gfx_clear(PAPER);
    draw_mark(72, 48, 56);
    txt_draw(146, 54, PX_TITLE, TXT_LEFT, STRONG, "Import HOC tuning?");
    gfx_rect(72, 132, GFX_W - 144, 1, LINE);
    txt_draw(72, 166, PX_BODY, TXT_LEFT, INK, "%s", p->path);
    if (p->valid) {
        txt_draw(72, 228, PX_BODY, TXT_LEFT, STRONG, "HOC %s  /  Differences from bundled settings", p->build);
        txt_draw(72, 284, PX_BODY, TXT_LEFT, INK, "RAM timings and latencies  %u      Voltages  %u", p->timing, p->voltage);
        txt_draw(72, 330, PX_BODY, TXT_LEFT, INK, "CPU/GPU undervolts  %u      Clocks and modes  %u", p->uv, p->other);
        txt_draw(72, 400, PX_BODY, TXT_LEFT, INK, "Fine tuning, SoC tables and Loader code stay at bundled defaults.");
        txt_draw(72, 454, PX_BODY, TXT_LEFT, WARN, "Old settings can prevent boot or corrupt data. Use a spare card.");
    } else {
        txt_draw(72, 242, PX_BODY, TXT_LEFT, WARN, "Import unavailable. No settings will transfer.");
        txt_draw(72, 304, PX_BODY, TXT_LEFT, INK, "%s", p->build ?
                 "Settings outside supported limits or bundled Loader unavailable." :
                 "Unknown build, unsupported edits or unreadable file.");
    }
    txt_draw(72, 530, PX_BODY, TXT_LEFT, INK, "The original file and clock profiles are preserved.");
    gfx_rect(72, 604, GFX_W - 144, 1, LINE);
    int x = 72;
    x += draw_hint(x, 628, "B", "Cancel");
    x += draw_hint(x, 628, "X", "Use bundled settings");
    if (p->valid) draw_hint(x, 628, "Y", "Import tuning");
    gfx_end();
}

static void render_hoc_warning(void) {
    gfx_begin();
    gfx_clear(PAPER);
    draw_mark(72, 48, 56);
    txt_draw(146, 54, PX_TITLE, TXT_LEFT, STRONG, "OpenPak + HOC");
    gfx_rect(72, 132, GFX_W - 144, 1, LINE);
    txt_draw(72, 172, PX_TITLE, TXT_LEFT, WARN, "Experimental overclocking");
    const char *lines[] = {
        "This installs Horizon-OC and hoc-clk 2.6.2. Works on emuMMC and sysMMC.",
        "Default clocks can change even without a profile. RAM overclocking can",
        "corrupt NAND or SD data. Make full NAND, PRODINFO and SD backups first.",
        "The files can affect other boot entries on this SD card.",
        "Existing hoc.kip and sys-clk files are moved to /switch/openpak/system/hoc.",
        "Select OpenPak or Nintendo to remove managed HOC. Backups stay inactive."
    };
    for (unsigned i = 0; i < sizeof(lines)/sizeof(lines[0]); ++i)
        txt_draw(72, 244 + i * 44, PX_BODY, TXT_LEFT, INK, "%s", lines[i]);
    gfx_rect(72, 604, GFX_W - 144, 1, LINE);
    int x = 72;
    x += draw_hint(x, 628, "B", "Cancel");
    draw_hint(x, 628, "Y", "I accept the risk and have backups");
    gfx_end();
}

static void render_diagnostics(const diagnostics *d, bool repairable, bool confirm, const char *note) {
    gfx_begin();
    gfx_clear(PAPER);
    draw_mark(72, 43, 56);
    txt_draw(146, 50, PX_TITLE, TXT_LEFT, STRONG, "Network Diagnostics");
    txt_draw(1208, 63, PX_LABEL, TXT_RIGHT, MUTED, "Switch Patcher %s", OPENPAK_VERSION);
    gfx_rounded(72, 116, 1136, 382, 18, RAISED);
    for (int i = 0; i < DIAG_ROWS; i++) {
        int y = 128 + 41 * i;
        txt_draw(98, y, PX_BODY, TXT_LEFT, INK, "%s", diag_labels[i]);
        txt_draw(1182, y, PX_BODY, TXT_RIGHT, STRONG, "%s", diag_value(d,i));
        if (i) gfx_rect(98, y - 9, 1084, 1, LINE);
    }
    txt_draw(72, 514, PX_BODY, TXT_LEFT, confirm ? WARN : INK, "%s",
             confirm ? "Replace managed hosts rules and set competing files aside? Reboot afterwards." : diag_advice(d));
    txt_draw(72, 554, PX_LABEL, TXT_LEFT, MUTED, "%s", confirm ? "Existing .bak backups are kept. Save any newer custom edits first." :
             *note ? note : "Tests reachability only. No account login, NAT grade or match guarantee.");
    gfx_rect(72, 604, 1136, 1, LINE);
    int x = 72;
    if (confirm) {
        x += draw_hint(x, 628, "A", "Confirm repair");
        draw_hint(x, 628, "B", "Cancel");
    } else {
        x += draw_hint(x, 628, "B", "Back");
        x += draw_hint(x, 628, "X", "Retest");
        x += draw_hint(x, 628, "Y", "Save report");
        if (repairable) draw_hint(x, 628, "A", "Repair network configuration");
    }
    gfx_end();
}

static void render(const char *ip, bool on, int sel, const char *status, bool confirming, bool asking) {
    const int margin = 72;
    const int card_w = GFX_W - margin * 2;

    gfx_begin();
    gfx_clear(PAPER);

    // Header
    draw_mark(margin, 48, 56);
    txt_draw(margin + 74, 50, PX_TITLE, TXT_LEFT, STRONG, "OpenPak Switch Patcher");
    txt_draw(margin + 76, 92, PX_LABEL, TXT_LEFT, MUTED, "Network selector");

    const char *pill = !on ? "NINTENDO" : hoc_active ? "OPENPAK + HOC" : "OPENPAK";
    int pill_w = txt_width(PX_LABEL, "%s", pill) + 40;
    gfx_rounded(GFX_W - margin - pill_w, 58, pill_w, 40, 20, on ? OK_BG : WARN_BG);
    gfx_rounded_outline(GFX_W - margin - pill_w, 58, pill_w, 40, 20, on ? OK : WARN);
    txt_draw(GFX_W - margin - pill_w / 2, 68, PX_LABEL, TXT_CENTER, on ? OK : WARN, "%s", pill);

    gfx_rect(margin, 132, card_w, 1, LINE);

    // The list
    const int row_h = 56;
    const int card_y = 144, card_h = row_h * IT_COUNT + 24;
    gfx_rounded(margin, card_y, card_w, card_h, 18, RAISED);
    gfx_rounded_outline(margin, card_y, card_w, card_h, 18, LINE);

    for (int i = 0; i < IT_COUNT; i++) {
        bool active = i == current_mode(on);
        int y = card_y + 12 + i * row_h;
        draw_item(margin + 12, y, card_w - 24, row_h, i == sel, item_labels[i],
                  active ? "Active" : i == IT_HOC ? "Experimental" : "", active ? (on ? OK : WARN) : i == IT_HOC ? WARN : MUTED);
        if (i + 1 < IT_COUNT) gfx_rect(margin + 38, y + row_h, card_w - 76, 1, LINE);
    }

    // Message line
    int msg_y = card_y + card_h + 26;
    if (status[0]) {
        gfx_rounded(margin, msg_y, card_w, 56, 12, RAISED);
        gfx_rounded_outline(margin, msg_y, card_w, 56, 12, (confirming || asking) ? WARN : ACCENT);
        txt_draw(margin + 24, msg_y + 16, PX_BODY, TXT_LEFT, INK, "%s", status);
        if (loader_note[0]) txt_draw(margin, msg_y + 76, PX_LABEL, TXT_LEFT, WARN, "%s", loader_note);
        int note_y = msg_y + (loader_note[0] ? 102 : 76);
        if (album_note[0]) {
            txt_draw(margin, note_y, PX_LABEL, TXT_LEFT, album_ok ? INK : WARN, "%s", album_note);
            note_y += 26;
        }
        if (ksp_note[0]) {
            txt_draw(margin, note_y, PX_LABEL, TXT_LEFT, WARN, "%s", ksp_note);
            note_y += 26;
        }
        if (fetchd_note[0]) txt_draw(margin, note_y, PX_LABEL, TXT_LEFT, WARN, "%s", fetchd_note);
    } else {
        txt_draw(margin, msg_y + 16, PX_LABEL, TXT_LEFT, MUTED,
                 "Changes apply at boot — dns_mitm reads the hosts files then.");
        // Say where the rules came from: "built in" means this console is running the
        // frozen fallback, which looks identical from here and is not the same thing.
        const openpak_policy *pol = openpak_active_policy();
        long long ceiling = openpak_ceiling_current()->version;
        char ceil_txt[48];
        if (ceiling) snprintf(ceil_txt, sizeof(ceil_txt), "signed ceiling v%lld", ceiling);
        else snprintf(ceil_txt, sizeof(ceil_txt), "built-in ceiling");
        if (pol->sequence)
            txt_draw(margin, msg_y + 42, PX_LABEL, TXT_LEFT, MUTED,
                     "%d host rules · %s · revision %lld · %s", pol->count,
                     openpak_source_name(pol->source), pol->sequence, ceil_txt);
        else
            txt_draw(margin, msg_y + 42, PX_LABEL, TXT_LEFT, MUTED,
                     "%d host rules · %s · %s", pol->count, openpak_source_name(pol->source), ceil_txt);
        if (net_note[0])
            txt_draw(margin, msg_y + 68, PX_LABEL, TXT_LEFT, MUTED, "%s", net_note);
        if (loader_note[0])
            txt_draw(margin, msg_y + 94, PX_LABEL, TXT_LEFT, WARN, "%s", loader_note);
        int note_y = msg_y + (loader_note[0] ? 120 : 94);
        if (album_note[0]) {
            txt_draw(margin, note_y, PX_LABEL, TXT_LEFT, album_ok ? INK : WARN, "%s", album_note);
            note_y += 26;
        }
        if (ksp_note[0]) {
            txt_draw(margin, note_y, PX_LABEL, TXT_LEFT, WARN, "%s", ksp_note);
            note_y += 26;
        }
        if (fetchd_note[0]) txt_draw(margin, note_y, PX_LABEL, TXT_LEFT, WARN, "%s", fetchd_note);
    }

    // Footer
    gfx_rect(margin, 604, card_w, 1, LINE);
    int x = margin;
    if (asking) {
        x += draw_hint(x, 628, "A", "Send");
        x += draw_hint(x, 628, "B", "Don't send");
        x += draw_hint(x, 628, "X", "Always");
        draw_hint(x, 628, "Y", "Never");
    } else if (confirming) {
        x += draw_hint(x, 628, "A", "Reboot now");
        draw_hint(x, 628, "B", "Later");
    } else {
        x += draw_hint(x, 628, "A", "Select");
        x += draw_hint(x, 628, "B", "Exit");
        draw_hint(x, 628, "X", "Network Diagnostics");
    }

    gfx_end();
}

int main(void) {
    // The Homebrew Menu build needs its embedded assets just like the HOME title.
    bool assets_ready = R_SUCCEEDED(romfsInit());
    plInitialize(PlServiceType_User);
    openpak_report_init("sdl");
    // A display that will not start is saved and offered on the next launch.
    if (!gfx_init()) { openpak_report_failure("startup", NULL, "Could not start the display"); plExit(); return 1; }
    if (!txt_init()) {
        openpak_report_failure("startup", NULL, "Could not load the system font");
        gfx_exit(); plExit(); return 1;
    }

    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);

    char ip[64];
    char status[192] = "";
    bool recovered = openpak_hoc_recover();
    hoc_active = openpak_hoc_active();
    bool hoc_prompt = false, import_prompt = false;
    HocPreview preview = {0};
    bool on = openpak_enabled();
    char firmware[64] = "";
    bool supported = openpak_firmware_supported(firmware, sizeof(firmware));
    bool deprecated = openpak_firmware_is_deprecated(firmware);
    // Online check first, so what the tool would install is openpak.org's current set.
    render(OPENPAK_SERVER, on, current_mode(on), "Checking openpak.org for network updates...", false, false);
    openpak_network_refresh(net_note, sizeof(net_note));
    load_ip(ip, sizeof(ip));
    bool confirm_reboot = false;
    int sel = current_mode(on);
    // A console that was on OpenPak and has since been updated to a firmware it does not know is in an
    // unsupported state: warn at launch and point at the fix (select Nintendo, which
    // removes cleanly on any firmware).
    if (!recovered)
        snprintf(status, sizeof(status), "HOC recovery failed. Check SD backups before rebooting.");
    else if (!assets_ready)
        snprintf(status, sizeof(status), "Cannot read app files. Reinstall the patcher. Nintendo recovery is available.");
    else if (on && !supported)
        snprintf(status, sizeof(status), "Unsupported firmware %s. Select Nintendo to remove OpenPak.", firmware);
    // An older OpenPak boot package: 1.11.2 cannot boot firmware 23, and one without the dns.mitm fix
    // lets firmware 23's system services reach Nintendo. Selecting OpenPak again rebuilds it.
    if (on && !status[0]) {
        int age = openpak_package_outdated();
        if (age)
            snprintf(status, sizeof(status), "%s", "Boot package out of date. Install Atmosphere 1.12.3 "
                     "(5a18bc2f0), select OpenPak again and restart before updating firmware.");
    }
    // Reports saved by an earlier run (a crash, a failed setup) are offered now.
    bool asking = openpak_report_offer(status, sizeof(status), "OpenPak saved a problem report last time.");
    if (!status[0] && redirects_changed(ip)) snprintf(status, sizeof(status), "%s", REDIRECTS_CHANGED);
    if (!status[0] && deprecated)
        snprintf(status, sizeof(status), "Firmware %s warning: this is the last patcher to support it. Update to 23.x.", firmware);

    bool testing = false, repair = false, pending = false;
    diagnostics result = {0};
    char note[128] = "";
    while (appletMainLoop()) {
        padUpdate(&pad);
        u64 down = padGetButtonsDown(&pad);
        char err[128] = "";

        bool accepted = false, reviewed = false;
        const HocPreview *import = NULL;
        if (import_prompt) {
            if (down & (HidNpadButton_B | HidNpadButton_Plus)) {
                down = 0;
            } else if ((down & HidNpadButton_X) || (preview.valid && (down & HidNpadButton_Y))) {
                if (!(down & HidNpadButton_X)) import = &preview;
                reviewed = accepted = true;
                down = HidNpadButton_A;
            } else {
                render_hoc_preview(&preview);
                continue;
            }
            import_prompt = false;
        }
        if (hoc_prompt) {
            if (down & (HidNpadButton_B | HidNpadButton_Plus)) {
                hoc_prompt = false;
                down = 0;
            } else if (down & HidNpadButton_Y) {
                hoc_prompt = false;
                accepted = true;
                down = HidNpadButton_A;
            } else {
                render_hoc_warning();
                continue;
            }
        }
        if (testing) {
            bool can_repair = on && assets_ready && supported && !pending;
            if (down & (HidNpadButton_B | HidNpadButton_Plus)) {
                if (repair) repair = false;
                else testing = false;
            } else if (repair) {
                if (down & HidNpadButton_A) {
                    repair = false;
                    if (can_repair && openpak_enable(ip, err, sizeof(err)) && openpak_hosts_match(ip)) {
                        pending = confirm_reboot = true;
                        testing = false;
                        snprintf(status, sizeof(status), "Network rules repaired. Reboot to apply?");
                    } else {
                        result.hosts_ok = false;
                        snprintf(note, sizeof(note), "Repair incomplete. Check SD card and backups before rebooting.");
                    }
                }
            } else if ((down & HidNpadButton_A) && can_repair) {
                repair = true;
            } else if (down & HidNpadButton_Y) {
                char report[768];
                diag_report(&result, report, sizeof(report));
                mkdir(CONFIG_DIR, 0777);
                bool saved = openpak_write_file_atomic(CONFIG_DIR "/diagnostics.txt", report, strlen(report), err, sizeof(err));
                snprintf(note, sizeof(note), "%s", saved ? "Saved /switch/openpak/diagnostics.txt on SD. Nothing uploaded." : "Save failed. Check SD card space.");
            }
            if (testing && (repair || !(down & HidNpadButton_X))) {
                render_diagnostics(&result, can_repair, repair, note);
                continue;
            }
            if (!testing) {
                render(ip, on, sel, status, confirm_reboot, asking);
                continue;
            }
        }
        if (!asking && !confirm_reboot && (down & HidNpadButton_X)) {
            testing = true;
            note[0] = 0;
            render(ip, on, sel, "Testing certificate, network and UDP connectivity...", false, false);
            result = (diagnostics){.enabled = on, .hosts_ok = on && openpak_hosts_match(ip), .reboot = pending};
            diag_run(&result);
            render_diagnostics(&result, on && assets_ready && supported && !pending, false, note);
            continue;
        }
        if (asking) {
            if (down & (HidNpadButton_A | HidNpadButton_X)) {
                if (down & HidNpadButton_X) openpak_report_set_consent(REPORT_ALWAYS);
                snprintf(status, sizeof(status), "Sending report...");
                render(ip, on, sel, status, false, false);
                openpak_report_send_all(status, sizeof(status));
                asking = false;
            } else if (down & HidNpadButton_B) {
                openpak_report_discard_all();
                snprintf(status, sizeof(status), "Report discarded.");
                asking = false;
            } else if (down & HidNpadButton_Y) {
                openpak_report_set_consent(REPORT_NEVER);
                snprintf(status, sizeof(status), "Reports turned off. Nothing was sent.");
                asking = false;
            }
        } else if (confirm_reboot) {
            if (down & HidNpadButton_A) reboot_console();
            else if (down & HidNpadButton_B) { confirm_reboot = false; status[0] = '\0'; }
        } else if (down & (HidNpadButton_Up | HidNpadButton_StickLUp)) {
            sel = (sel + IT_COUNT - 1) % IT_COUNT;
        } else if (down & (HidNpadButton_Down | HidNpadButton_StickLDown)) {
            sel = (sel + 1) % IT_COUNT;
        } else if (down & (HidNpadButton_B | HidNpadButton_Plus)) {
            break;
        } else if (down & HidNpadButton_A) {
            bool want_openpak = sel != IT_NINTENDO;
            // Installing on an unsupported firmware is refused before a
            // single file is written. Removal (Nintendo) is allowed on any firmware, so a
            // console updated after installing can always clean up.
            if (want_openpak && !assets_ready) {
                snprintf(status, sizeof(status), "Cannot read app files. Reinstall the patcher before enabling OpenPak.");
                render(ip, on, sel, status, confirm_reboot, asking);
                continue;
            }
            if (want_openpak && !supported) {
                snprintf(status, sizeof(status),
                         "OpenPak requires firmware " OPENPAK_FIRMWARE " — this console runs %s", firmware);
                render(ip, on, sel, status, confirm_reboot, asking);
                continue;
            }
            // Selecting the network already in use re-applies it rather than refusing: that is
            // how a console picks up a new CA or new host rules after the tool is updated.
            if (sel == IT_HOC && !accepted && !openpak_hoc_accepted()) {
                hoc_prompt = true;
                render_hoc_warning();
                continue;
            }
            if (sel == IT_HOC && !reviewed && openpak_hoc_preview(&preview)) {
                import_prompt = true;
                render_hoc_preview(&preview);
                continue;
            }
            bool again = sel == current_mode(on);
            snprintf(status, sizeof(status), "Applying %s setup...", item_labels[sel]);
            render(ip, on, sel, status, false, false);
            if (!openpak_hoc_begin_import(sel == IT_HOC, import, err, sizeof(err))) {
                snprintf(status, sizeof(status), "Failed: %s", err);
                render(ip, on, sel, status, false, false);
                continue;
            }
            bool applied = want_openpak ? openpak_system_install(err, sizeof(err))
                                        : openpak_system_remove(err, sizeof(err));
            if (applied) {
                if (want_openpak) {
                    int bundles = openpak_ca_install(err, sizeof(err));
                    int patches = openpak_patches_install();
                    // Old Nintendo news and subscriptions go first (backed up, once), then the
                    // News module is told to follow ours: it only fetches channels it follows.
                    {
                        char news_err[128] = "";
                        openpak_news_reset_once(news_err, sizeof(news_err));
                    }
                    openpak_news_subscribe();
                    // The version-list keys the server's push needs; ns reads them at boot,
                    // and the reboot offer below covers that. A failure is only logged.
                    {
                        char ns_err[128] = "";
                        openpak_nssettings_ensure(ns_err, sizeof(ns_err));
                    }
                    applied = bundles > 0 && patches > 0;
                    if (!applied) snprintf(err, sizeof(err), "Could not finish certificate and system setup");
                } else {
                    openpak_ca_remove(err, sizeof(err));
                    openpak_patches_remove();
                    openpak_news_unsubscribe();
                }
            }
            if (applied) applied = want_openpak ? openpak_enable(ip, err, sizeof(err))
                                               : openpak_disable(err, sizeof(err));
            applied = openpak_hoc_finish(applied, err, sizeof(err));
            hoc_active = openpak_hoc_active();
            if (applied) {
                on = want_openpak;
                pending = confirm_reboot = true;
                snprintf(status, sizeof(status),
                         (want_openpak && deprecated)
                             ? (again ? "%s updated. Warning: last patcher for 22.5.0. Reboot?"
                                      : "%s selected. Warning: last patcher for 22.5.0. Reboot?")
                             : (again ? "%s setup updated. Reboot to apply?"
                                      : "%s selected. Reboot to apply?"),
                         item_labels[sel]);
                // A warning, not a failure: everything else works, only store titles will not launch.
                char kip[64];
                if (want_openpak && !hoc_active && openpak_loader_override(kip, sizeof(kip)))
                    snprintf(loader_note, sizeof(loader_note),
                             "Store titles will not launch: /atmosphere/kips/%s replaces OpenPak's Loader.", kip);
                else
                    loader_note[0] = '\0';
                // Never fails the switch either: a file left as it is only gets a note.
                album_ok = want_openpak ? openpak_album_install(album_note, sizeof(album_note))
                                        : openpak_album_remove(album_note, sizeof(album_note));
                if (album_ok) snprintf(album_note, sizeof(album_note), "%s", want_openpak ? ALBUM_NOTE : "");
                snprintf(ksp_note, sizeof(ksp_note), "%s", openpak_ksp_note());
                // After the hosts files: the hosts updater only edits a block that exists. Gone with
                // the block on Nintendo, so no boot2 module of ours runs on a console not on OpenPak.
                if (want_openpak) openpak_fetchd_install(fetchd_note, sizeof(fetchd_note));
                else openpak_fetchd_remove(fetchd_note, sizeof(fetchd_note));
            } else {
                snprintf(status, sizeof(status), "Failed: %s", err);
                openpak_report_failure(want_openpak ? "install" : "remove", NULL, err);
                asking = openpak_report_offer(status, sizeof(status), status);
            }
        }
        render(ip, on, sel, status, confirm_reboot, asking);
    }

    txt_exit();
    gfx_exit();
    plExit();
    if (assets_ready) romfsExit();
    return 0;
}
