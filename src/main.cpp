#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cctype>
#include <string>
#include <vector>
#include <algorithm>

#include "runtime.h"
#include "sha1.h"
#include "host_window.h"
#include "expansion_sha1.h"

#if defined(GBAGAME_NETPLAY)
#include "multiplayer_launch.h"
#include "gba_netplay_build_identity.h"
#endif

#if defined(GBAGAME_RECOMP_UI)
#include "game_launcher_boot.h"
#endif

#if defined(__SWITCH__)
#include <SDL.h>
#include <unistd.h>
#include <switch.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <fstream>
#include <iostream>
#include <stdio.h>
#include <cstdarg>
#include <exception>

void log_boot(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vfprintf(stdout, fmt, args);
    va_end(args);
    fflush(stdout);
}

// Dispatch table and native RAM declarations
extern "C" struct DispatchEntry { uint32_t addr; uint8_t thumb; uint8_t resume; void (*fn)(void); };
extern "C" const DispatchEntry kDispatchTable[];
extern "C" const unsigned kDispatchTableLen;
extern "C" void register_native_ram(void);

extern "C" const DispatchEntry metabee_kDispatchTable[];
extern "C" const unsigned metabee_kDispatchTableLen;
extern "C" void metabee_register_native_ram(void);

#if defined(MEDABOTS_HAS_EXPANSION)
extern "C" const DispatchEntry expansion_kDispatchTable[];
extern "C" const unsigned expansion_kDispatchTableLen;
extern "C" void expansion_register_native_ram(void);
#endif

extern "C" void runtime_set_cart_dispatch_table(const void* table, unsigned len);

extern "C" bool g_config_audio = true;
bool g_config_show_fps = false;

enum GameVersion {
    GAME_UNKNOWN = 0,
    GAME_ROKUSHO,
    GAME_METABEE,
    GAME_EXPANSION
};

constexpr const char* kRokushoSha1    = "c4572428ea97b302f699a3b4eba2a1f0e87c1c9c";
constexpr const char* kMetabeeSha1    = "cd3d674e88f40a0707b150c4293588a659001d29";
constexpr const char* kMetabeeUsaSha1 = "fee2d1db994e1a13fc2bc9943198136192412185";
constexpr size_t kVanillaRomSize      = 8u * 1024u * 1024u;
constexpr size_t kMaxExpansionRomSize = 32u * 1024u * 1024u;

static std::string g_last_game_id = "rokusho";

static const char* version_id_str(GameVersion v) {
    switch (v) {
        case GAME_METABEE:   return "metabee";
        case GAME_EXPANSION: return "expansion";
        case GAME_ROKUSHO:
        default:             return "rokusho";
    }
}

static const char* aspect_token(int mode) {
    switch (mode) {
        case MEDABOTS_ASPECT_FULL_HEIGHT:  return "full_height";
        case MEDABOTS_ASPECT_CLASSIC_4_3:  return "classic_4_3";
        case MEDABOTS_ASPECT_STRETCH_16_9: return "stretch_16_9";
        default:                           return "pixel_perfect";
    }
}

static const char* filter_token(int f) {
    switch (f) {
        case MEDABOTS_FILTER_BILINEAR: return "bilinear";
        case MEDABOTS_FILTER_SHARP4X:  return "sharp4x";
        case MEDABOTS_FILTER_LCD_GRID: return "lcd_grid";
        default:                       return "nearest";
    }
}

extern "C" void save_medabots_config(void) {
    g_config_audio = (g_medabots_qol.audio_enabled != 0);
    g_config_show_fps = (g_medabots_qol.show_fps != 0);
    const char* path = (g_medabots_qol.config_path[0] != '\0')
        ? g_medabots_qol.config_path
        : "sdmc:/switch/medabots_nx/config.txt";
    std::ofstream out(path, std::ios::trunc);
    if (!out.is_open()) return;
    out << "aspect_mode = " << aspect_token(g_medabots_qol.aspect_mode) << "\n";
    out << "video_filter = " << filter_token(g_medabots_qol.video_filter) << "\n";
    out << "linear_filter = " << (g_medabots_qol.video_filter == MEDABOTS_FILTER_BILINEAR ? 1 : 0) << "\n";
    out << "color_correction = " << (g_medabots_qol.color_correction ? 1 : 0) << "\n";
    out << "fast_forward_speed = " << g_medabots_qol.fast_forward_speed << "\n";
    out << "show_fps = " << (g_medabots_qol.show_fps ? 1 : 0) << "\n";
    out << "audio = " << (g_medabots_qol.audio_enabled ? 1 : 0) << "\n";
    out << "vsync = " << (g_medabots_qol.vsync ? 1 : 0) << "\n";
    out << "uncapped = " << (g_medabots_qol.uncapped ? 1 : 0) << "\n";
    out << "cpu_boost = " << g_medabots_qol.cpu_boost << "\n";
    out << "last_game = " << g_last_game_id << "\n";
}

struct DetectedRom {
    GameVersion version = GAME_UNKNOWN;
    std::string path;
    std::string sha1;
    std::string title;
    std::string subtitle;
    bool has_save = false;
};

struct GameThreadArgs {
    int argc;
    char** argv;
    gbarecomp::RunOptions* opts;
    int return_code;
};

static void game_runner_thread(void* arg) {
    auto* ctx = static_cast<GameThreadArgs*>(arg);
    const Result affinity_rc =
        svcSetThreadCoreMask(threadGetSelf()->handle, 1, 1u << 1);
    log_boot("Game thread affinity=0x%x rc=0x%08x on Core %u\n",
             1u << 1, affinity_rc, svcGetCurrentProcessorNumber());
    try {
        log_boot("Starting gbarecomp runtime inside 32 MiB stack thread...\n");
        ctx->return_code = gbarecomp::run_game(ctx->argc, ctx->argv, *ctx->opts);
        log_boot("Exited gbarecomp runtime cleanly with code %d.\n", ctx->return_code);
    } catch (const std::exception& e) {
        log_boot("FATAL EXCEPTION in game thread: %s\n", e.what());
        ctx->return_code = 1;
    } catch (...) {
        log_boot("FATAL UNKNOWN EXCEPTION in game thread!\n");
        ctx->return_code = 1;
    }
}

#endif

int main(int argc, char** argv) {
#if defined(__SWITCH__)
    std::set_terminate([]() {
        log_boot("FATAL: std::terminate() called!\n");
    });
    atexit([]() {
        log_boot("Application exited via atexit / end.\n");
    });

    mkdir("sdmc:/switch", 0777);
    mkdir("sdmc:/switch/medabots_nx", 0777);
    mkdir("sdmc:/switch/medabots_nx/save", 0777);
    mkdir("sdmc:/switch/medabots_nx/savestates", 0777);
    chdir("sdmc:/switch/medabots_nx");

    freopen("sdmc:/switch/medabots_nx/boot.log", "w", stdout);
    freopen("sdmc:/switch/medabots_nx/boot.log", "a", stderr);
    setvbuf(stdout, nullptr, _IONBF, 0);
    setvbuf(stderr, nullptr, _IONBF, 0);

    std::printf("--- Medabots NX Boot Log (v0.3.0) ---\n");
    std::fflush(stdout);

    setenv("GBARECOMP_BIOS_HLE", "1", 1);
    setenv("GBARECOMP_DIAGNOSTICS", "0", 1);
    setenv("GBARECOMP_LANGUAGE", "0", 1);
    // On Switch, default want_vsync = false to avoid blocking Core 1 on HDMI scanout
    setenv("GBARECOMP_NO_VSYNC", "1", 1);
    unsetenv("GBARECOMP_VSYNC");

    const bool romfs_mounted = R_SUCCEEDED(romfsInit());
    log_boot("Verified directories (RomFS: %s).\n", romfs_mounted ? "mounted" : "unavailable");

    SDL_LogSetOutputFunction([](void* userdata, int category, SDL_LogPriority priority, const char* message) {
        (void)userdata;
        (void)category;
        log_boot("[SDL] (%d) %s\n", priority, message);
    }, nullptr);

    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);

    auto file_exists = [](const char* path) -> bool {
        struct stat st{};
        return stat(path, &st) == 0 && st.st_size > 0;
    };

    auto compute_sha1 = [](const std::string& path, size_t* out_size) -> std::string {
        FILE* f = fopen(path.c_str(), "rb");
        if (!f) return {};
        fseek(f, 0, SEEK_END);
        long sz = ftell(f);
        if (sz <= 0) { fclose(f); return {}; }
        if (out_size) *out_size = static_cast<size_t>(sz);
        fseek(f, 0, SEEK_SET);
        std::vector<uint8_t> buf(static_cast<size_t>(sz));
        size_t n = fread(buf.data(), 1, buf.size(), f);
        fclose(f);
        if (n != buf.size()) return {};
        return gba::sha1(buf.data(), buf.size()).hex();
    };

    const std::vector<std::string> rom_search_paths = {
        "sdmc:/switch/medabots_nx/rokusho.gba",
        "sdmc:/switch/medabots_nx/rom.gba",
        "sdmc:/switch/medabots_nx/metabee.gba",
        "sdmc:/switch/medabots_nx/expansion.gba",
        "romfs:/rokusho.gba",
        "romfs:/rom.gba",
        "romfs:/metabee.gba",
        "romfs:/expansion.gba"
    };

    std::vector<DetectedRom> detected_roms;
    auto has_version = [&](GameVersion v) -> bool {
        for (const auto& r : detected_roms) {
            if (r.version == v) return true;
        }
        return false;
    };

    bool saw_expansion_candidate = false;
    std::string expansion_candidate_sha1;
    size_t expansion_candidate_size = 0;

    for (const auto& path : rom_search_paths) {
        size_t sz = 0;
        std::string h = compute_sha1(path, &sz);
        if (h.empty()) continue;
        log_boot("Inspecting %s: %zu bytes, SHA-1=%s\n", path.c_str(), sz, h.c_str());

        if (h == kRokushoSha1 && sz == kVanillaRomSize && !has_version(GAME_ROKUSHO)) {
            DetectedRom r;
            r.version = GAME_ROKUSHO;
            r.path = path;
            r.sha1 = h;
            r.title = "Medabots: Rokusho Version";
            r.subtitle = "USA  |  8 MB  |  save/rokusho.sav";
            r.has_save = file_exists("sdmc:/switch/medabots_nx/save/rokusho.sav") ||
                         file_exists("sdmc:/switch/medabots_nx/save/rom.sav");
            detected_roms.push_back(r);
            log_boot("Validated Medabots: Rokusho Version (USA) at %s\n", path.c_str());
        } else if ((h == kMetabeeSha1 || h == kMetabeeUsaSha1) && sz == kVanillaRomSize && !has_version(GAME_METABEE)) {
            DetectedRom r;
            r.version = GAME_METABEE;
            r.path = path;
            r.sha1 = h;
            r.title = "Medabots: Metabee Version";
            r.subtitle = (h == kMetabeeSha1)
                ? "EUR  |  8 MB  |  save/metabee.sav"
                : "USA  |  8 MB  |  save/metabee.sav";
            r.has_save = file_exists("sdmc:/switch/medabots_nx/save/metabee.sav");
            detected_roms.push_back(r);
            log_boot("Validated Medabots: Metabee Version (%s) at %s\n",
                     (h == kMetabeeSha1 ? "EUR" : "USA"), path.c_str());
        } else if (path.find("expansion.gba") != std::string::npos) {
            saw_expansion_candidate = true;
            expansion_candidate_sha1 = h;
            expansion_candidate_size = sz;
#if defined(MEDABOTS_HAS_EXPANSION)
            if (kExpansionSha1[0] != '\0' && h == kExpansionSha1 &&
                sz > 0 && sz <= kMaxExpansionRomSize && !has_version(GAME_EXPANSION)) {
                DetectedRom r;
                r.version = GAME_EXPANSION;
                r.path = path;
                r.sha1 = h;
                r.title = "Medabots: Rokusho Expansion";
                r.subtitle = "EXP  |  " + std::to_string(sz / (1024 * 1024)) + " MB  |  save/expansion.sav";
                r.has_save = file_exists("sdmc:/switch/medabots_nx/save/expansion.sav");
                detected_roms.push_back(r);
                log_boot("Validated Medabots: Rokusho Expansion at %s (%zu bytes)\n", path.c_str(), sz);
            } else {
                log_boot("Expansion ROM at %s did not match expected SHA-1 (%s) or size limit.\n",
                         path.c_str(), kExpansionSha1[0] ? kExpansionSha1 : "<unset>");
            }
#else
            log_boot("Expansion ROM found at %s, but this NRO was built without generated_expansion/ shards.\n",
                     path.c_str());
#endif
        }
    }

    if (detected_roms.empty()) {
        log_boot("FATAL: No valid Medabots ROM found!\n");
        consoleInit(NULL);
        printf("\x1b[1;31m====================================================\x1b[0m\n");
        printf("\x1b[1;37m             Medabots NX - Boot Error               \x1b[0m\n");
        printf("\x1b[1;31m====================================================\x1b[0m\n\n");
        printf("ROM file missing or SHA-1 mismatch!\n\n");
        printf("Supported versions:\n");
        printf("  - Medabots: Rokusho Version (USA, 8 MB)\n");
        printf("    File: rokusho.gba (or rom.gba)\n");
        printf("    SHA-1: %s\n\n", kRokushoSha1);
        printf("  - Medabots: Metabee Version (EUR / USA, 8 MB)\n");
        printf("    File: metabee.gba\n");
        printf("    SHA-1: %s\n\n", kMetabeeSha1);
        printf("  - Medabots: Rokusho Expansion (<= 32 MB)\n");
        printf("    File: expansion.gba\n");
        if (kExpansionSha1[0] != '\0') {
            printf("    Expected SHA-1: %s (%zu bytes)\n", kExpansionSha1, kExpansionRomSize);
        } else {
            printf("    Expected SHA-1: <not compiled in yet - run generator.sh>\n");
        }
        if (saw_expansion_candidate) {
            printf("    Found expansion.gba SHA-1: %s (%zu bytes)\n",
                   expansion_candidate_sha1.c_str(), expansion_candidate_size);
        }
        printf("\nPlace your ROM(s) in: sdmc:/switch/medabots_nx/\n\n");
        printf("Press PLUS (+) or B to return to Homebrew Menu.\n");
        consoleUpdate(NULL);

        PadState pad;
        padConfigureInput(1, HidNpadStyleSet_NpadStandard);
        padInitializeDefault(&pad);
        u64 start_tick = armGetSystemTick();
        u64 timeout = armGetSystemTickFreq() * 15;
        while (appletMainLoop()) {
            padUpdate(&pad);
            u64 kDown = padGetButtonsDown(&pad);
            if (kDown & (HidNpadButton_Plus | HidNpadButton_B)) break;
            if (armGetSystemTick() - start_tick > timeout) break;
            svcSleepThread(50000000ULL);
        }
        consoleExit(NULL);
        return 1;
    }

    FILE* bios = fopen("sdmc:/switch/medabots_nx/gba_bios.bin", "rb");
    if (bios) {
        fseek(bios, 0, SEEK_END);
        long size = ftell(bios);
        fclose(bios);
        log_boot("Found gba_bios.bin: %ld bytes.\n", size);
    } else {
        log_boot("ERROR: Missing sdmc:/switch/medabots_nx/gba_bios.bin!\n");
        consoleInit(NULL);
        printf("\x1b[1;31m====================================================\x1b[0m\n");
        printf("\x1b[1;37m             Medabots NX - Boot Error               \x1b[0m\n");
        printf("\x1b[1;31m====================================================\x1b[0m\n\n");
        printf("Missing GBA BIOS file!\n\n");
        printf("Please place 'gba_bios.bin' (16,384 bytes) in:\n");
        printf("'sdmc:/switch/medabots_nx/gba_bios.bin'\n\n");
        printf("Press PLUS (+) or B to return to Homebrew Menu.\n");
        consoleUpdate(NULL);

        PadState pad;
        padConfigureInput(1, HidNpadStyleSet_NpadStandard);
        padInitializeDefault(&pad);
        u64 start_tick = armGetSystemTick();
        u64 timeout = armGetSystemTickFreq() * 15;
        while (appletMainLoop()) {
            padUpdate(&pad);
            u64 kDown = padGetButtonsDown(&pad);
            if (kDown & (HidNpadButton_Plus | HidNpadButton_B)) break;
            if (armGetSystemTick() - start_tick > timeout) break;
            svcSleepThread(50000000ULL);
        }
        consoleExit(NULL);
        return 1;
    }

    int config_aspect_mode = MEDABOTS_ASPECT_PIXEL_PERFECT;
    int config_video_filter = MEDABOTS_FILTER_NEAREST;
    bool config_color_correction = false;
    int config_fast_forward_speed = 1;
    bool config_vsync = false;
    bool config_uncapped = false;
    int config_cpu_boost = 0;
    g_config_show_fps = false;
    g_config_audio = true;

    std::string config_paths[] = {
        "sdmc:/switch/medabots_nx/config.txt",
        "./config.txt"
    };

    std::string loaded_config_path;
    std::ifstream config_file;
    for (const auto& path : config_paths) {
        config_file.clear();
        config_file.open(path);
        if (config_file.is_open()) {
            loaded_config_path = path;
            break;
        }
    }

    if (config_file.is_open()) {
        log_boot("Loaded config from %s\n", loaded_config_path.c_str());
        bool saw_video_filter = false;
        std::string line;
        while (std::getline(config_file, line)) {
            size_t first = line.find_first_not_of(" \t\r\n");
            if (first == std::string::npos || line[first] == '#' || line[first] == ';') continue;
            line.erase(std::remove_if(line.begin(), line.end(), ::isspace), line.end());

            auto eq = line.find('=');
            if (eq == std::string::npos) continue;
            std::string key = line.substr(0, eq);
            std::string val = line.substr(eq + 1);
            for (auto& c : key) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            for (auto& c : val) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            const bool is_true = (val == "1" || val == "true" || val == "on" || val == "yes");
            const bool is_false = (val == "0" || val == "false" || val == "off" || val == "no");

            if (key == "aspect_mode" || key == "aspect") {
                if (val == "pixel_perfect" || val == "0") config_aspect_mode = MEDABOTS_ASPECT_PIXEL_PERFECT;
                else if (val == "full_height" || val == "1") config_aspect_mode = MEDABOTS_ASPECT_FULL_HEIGHT;
                else if (val == "classic_4_3" || val == "4:3" || val == "2") config_aspect_mode = MEDABOTS_ASPECT_CLASSIC_4_3;
                else if (val == "stretch_16_9" || val == "16:9" || val == "3") config_aspect_mode = MEDABOTS_ASPECT_STRETCH_16_9;
            } else if (key == "video_filter" || key == "videofilter") {
                saw_video_filter = true;
                if (val == "nearest" || val == "0") config_video_filter = MEDABOTS_FILTER_NEAREST;
                else if (val == "bilinear" || val == "1") config_video_filter = MEDABOTS_FILTER_BILINEAR;
                else if (val == "sharp4x" || val == "2") config_video_filter = MEDABOTS_FILTER_SHARP4X;
                else if (val == "lcd_grid" || val == "3") config_video_filter = MEDABOTS_FILTER_LCD_GRID;
            } else if (key == "linear_filter" || key == "linearfilter") {
                if (!saw_video_filter) {
                    if (is_true) config_video_filter = MEDABOTS_FILTER_BILINEAR;
                    else if (is_false) config_video_filter = MEDABOTS_FILTER_NEAREST;
                }
            } else if (key == "color_correction" || key == "colorcorrection") {
                if (is_true) config_color_correction = true;
                else if (is_false) config_color_correction = false;
            } else if (key == "fast_forward_speed" || key == "fast_forward") {
                if (val == "2" || val == "2x") config_fast_forward_speed = 2;
                else if (val == "3" || val == "3x") config_fast_forward_speed = 3;
                else config_fast_forward_speed = 1;
            } else if (key == "show_fps" || key == "showfps") {
                if (is_true) g_config_show_fps = true;
                else if (is_false) g_config_show_fps = false;
            } else if (key == "vsync") {
                if (is_true) config_vsync = true;
                else if (is_false) config_vsync = false;
            } else if (key == "uncapped") {
                if (is_true) config_uncapped = true;
                else if (is_false) config_uncapped = false;
            } else if (key == "cpu_boost" || key == "cpuboost") {
                config_cpu_boost = std::clamp(std::atoi(val.c_str()), 0, 2);
            } else if (key == "audio") {
                if (is_true) g_config_audio = true;
                else if (is_false) g_config_audio = false;
            } else if (key == "last_game") {
                if (val == "rokusho" || val == "metabee" || val == "expansion") {
                    g_last_game_id = val;
                }
            }
        }
    } else {
        loaded_config_path = "sdmc:/switch/medabots_nx/config.txt";
        log_boot("Config not found, creating default at %s\n", loaded_config_path.c_str());
    }

    g_medabots_qol.aspect_mode = config_aspect_mode;
    g_medabots_qol.video_filter = config_video_filter;
    g_medabots_qol.color_correction = config_color_correction ? 1 : 0;
    g_medabots_qol.fast_forward_speed = config_fast_forward_speed;
    g_medabots_qol.show_fps = g_config_show_fps ? 1 : 0;
    g_medabots_qol.vsync = config_vsync ? 1 : 0;
    g_medabots_qol.uncapped = config_uncapped ? 1 : 0;
    g_medabots_qol.cpu_boost = config_cpu_boost;
    g_medabots_qol.audio_enabled = g_config_audio ? 1 : 0;
    g_medabots_qol.can_switch_game = (detected_roms.size() >= 2) ? 1 : 0;
    g_medabots_qol.reset_requested = 0;
    g_medabots_qol.switch_game_requested = 0;
    std::snprintf(g_medabots_qol.config_path, sizeof(g_medabots_qol.config_path), "%s",
                  loaded_config_path.empty() ? "sdmc:/switch/medabots_nx/config.txt" : loaded_config_path.c_str());
    g_medabots_qol.save_config_fn = &save_medabots_config;
    if (!config_file.is_open()) {
        save_medabots_config();
    }

    ApmCpuBoostMode boost_mode = ApmCpuBoostMode_Normal;
    if (config_cpu_boost == 1) boost_mode = ApmCpuBoostMode_FastLoad;
    else if (config_cpu_boost == 2) boost_mode = ApmCpuBoostMode_Type2;
    const Result boost_rc = appletSetCpuBoostMode(boost_mode);
    log_boot("CPU boost mode %d rc=0x%08x\n", config_cpu_boost, boost_rc);
#endif

    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--version") == 0) {
            std::printf("Medabots NX v%s\n", MEDABOTS_VERSION);
            return 0;
        }
        if (std::strcmp(argv[i], "--help") == 0 ||
            std::strcmp(argv[i], "-h") == 0) {
            std::printf(
                "Medabots NX [--bios <path>] [--rom <path>] [game.toml]\n");
            return 0;
        }
    }

#if defined(__SWITCH__)
    int last_return_code = 0;
    int selected_idx = 0;
    bool need_selector = (detected_roms.size() >= 2);

    do {
        if (need_selector) {
            int initial_idx = 0;
            for (size_t i = 0; i < detected_roms.size(); ++i) {
                detected_roms[i].has_save = false;
                if (detected_roms[i].version == GAME_ROKUSHO) {
                    detected_roms[i].has_save = file_exists("sdmc:/switch/medabots_nx/save/rokusho.sav") ||
                                                file_exists("sdmc:/switch/medabots_nx/save/rom.sav");
                } else if (detected_roms[i].version == GAME_METABEE) {
                    detected_roms[i].has_save = file_exists("sdmc:/switch/medabots_nx/save/metabee.sav");
                } else if (detected_roms[i].version == GAME_EXPANSION) {
                    detected_roms[i].has_save = file_exists("sdmc:/switch/medabots_nx/save/expansion.sav");
                }
                if (g_last_game_id == version_id_str(detected_roms[i].version)) {
                    initial_idx = static_cast<int>(i);
                }
            }

            std::vector<MedabotsBootEntry> entries;
            entries.reserve(detected_roms.size());
            for (const auto& r : detected_roms) {
                MedabotsBootEntry e{};
                e.version_id = static_cast<int>(r.version);
                e.title = r.title.c_str();
                e.subtitle = r.subtitle.c_str();
                e.rom_path = r.path.c_str();
                e.has_save = r.has_save ? 1 : 0;
                entries.push_back(e);
            }
            selected_idx = medabots_run_boot_selector(
                entries.data(), static_cast<int>(entries.size()), initial_idx);
            if (selected_idx < 0 || selected_idx >= static_cast<int>(detected_roms.size())) {
                log_boot("User exited from Boot Version Selector.\n");
                return 0;
            }
        } else {
            selected_idx = 0;
        }

        const DetectedRom& active_rom = detected_roms[static_cast<size_t>(selected_idx)];
        g_last_game_id = version_id_str(active_rom.version);
        save_medabots_config();

        gbarecomp::RunOptions opts;
        static std::string active_save_path;
        static std::string active_state_dir;

        if (active_rom.version == GAME_METABEE) {
            log_boot("Configuring runtime for Medabots: Metabee Version\n");
            runtime_set_cart_dispatch_table(metabee_kDispatchTable, metabee_kDispatchTableLen);
            metabee_register_native_ram();
            log_boot("Loaded Metabee dispatch table (%u entries)\n", metabee_kDispatchTableLen);
            opts.builtin_game_name = "Medabots: Metabee";
            opts.builtin_rom_sha1 = active_rom.sha1.c_str();
            opts.builtin_rom_crc32 = 0x50927f3eu;
            opts.mod_game_id = "medabots-metabee";
            opts.launcher_region = (active_rom.sha1 == kMetabeeSha1 ? "EUR" : "USA");
            active_save_path = "sdmc:/switch/medabots_nx/save/metabee.sav";
            active_state_dir = "sdmc:/switch/medabots_nx/savestates/metabee";
        }
#if defined(MEDABOTS_HAS_EXPANSION)
        else if (active_rom.version == GAME_EXPANSION) {
            log_boot("Configuring runtime for Medabots: Rokusho Expansion\n");
            runtime_set_cart_dispatch_table(expansion_kDispatchTable, expansion_kDispatchTableLen);
            expansion_register_native_ram();
            log_boot("Loaded Expansion dispatch table (%u entries)\n", expansion_kDispatchTableLen);
            opts.builtin_game_name = "Medabots: Rokusho Expansion";
            opts.builtin_rom_sha1 = active_rom.sha1.c_str();
            opts.builtin_rom_crc32 = 0xe144ded2u;
            opts.mod_game_id = "medabots-expansion";
            opts.launcher_region = "USA";
            active_save_path = "sdmc:/switch/medabots_nx/save/expansion.sav";
            active_state_dir = "sdmc:/switch/medabots_nx/savestates/expansion";
        }
#endif
        else {
            log_boot("Configuring runtime for Medabots: Rokusho Version\n");
            runtime_set_cart_dispatch_table(kDispatchTable, kDispatchTableLen);
            register_native_ram();
            log_boot("Loaded Rokusho dispatch table (%u entries)\n", kDispatchTableLen);
            opts.builtin_game_name = "Medabots: Rokusho";
            opts.builtin_rom_sha1 = kRokushoSha1;
            opts.builtin_rom_crc32 = 0xe144ded2u;
            opts.mod_game_id = "medabots-rokusho";
            opts.launcher_region = "USA";
            active_save_path = "sdmc:/switch/medabots_nx/save/rokusho.sav";
            active_state_dir = "sdmc:/switch/medabots_nx/savestates/rokusho";

            // Migrate legacy save/rom.sav to save/rokusho.sav if rokusho.sav does not exist yet
            FILE* cur_sav = fopen("sdmc:/switch/medabots_nx/save/rokusho.sav", "rb");
            if (cur_sav) {
                fclose(cur_sav);
            } else {
                FILE* src_sav = fopen("sdmc:/switch/medabots_nx/save/rom.sav", "rb");
                if (src_sav) {
                    FILE* dst_sav = fopen("sdmc:/switch/medabots_nx/save/rokusho.sav", "wb");
                    if (dst_sav) {
                        char chunk[4096];
                        size_t n;
                        while ((n = fread(chunk, 1, sizeof(chunk), src_sav)) > 0) {
                            fwrite(chunk, 1, n, dst_sav);
                        }
                        fclose(dst_sav);
                        log_boot("Migrated legacy save/rom.sav to save/rokusho.sav\n");
                    }
                    fclose(src_sav);
                }
            }
        }

        mkdir(active_state_dir.c_str(), 0777);
        std::snprintf(g_medabots_qol.savestate_dir, sizeof(g_medabots_qol.savestate_dir),
                      "%s", active_state_dir.c_str());

        opts.launcher_save_path = active_save_path.c_str();
        opts.mod_owns_adaptive_view = false;

        // Clean native 3:2 (240x160) presentation
        opts.max_view_width = 240;
        opts.max_resize_view_width = 240;
        opts.resize_driven_view = false;
        opts.extended_view_init = nullptr;
        opts.high_resolution_affine_provider = nullptr;

        static const char* const view_labels[] = {"Native (3:2)"};
        static const uint16_t view_widths[] = {240};
        opts.launcher_aspect_labels = view_labels;
        opts.launcher_aspect_view_widths = view_widths;
        opts.launcher_num_aspects = 1;
        opts.launcher_expose_widescreen = false;
        opts.launcher_expose_adaptive_view = false;
        opts.launcher_expose_sharp_filter = true;
        opts.launcher_default_sharp_filter = true;
        opts.launcher_expose_affine_filter = false;
        opts.launcher_default_affine_filter = false;

        do {
            g_medabots_qol.reset_requested = 0;
            g_medabots_qol.switch_game_requested = 0;
            g_config_audio = (g_medabots_qol.audio_enabled != 0);
            g_config_show_fps = (g_medabots_qol.show_fps != 0);
            opts.show_fps_by_default = g_config_show_fps;

            if (g_medabots_qol.vsync) {
                setenv("GBARECOMP_VSYNC", "1", 1);
                unsetenv("GBARECOMP_NO_VSYNC");
            } else {
                setenv("GBARECOMP_NO_VSYNC", "1", 1);
                unsetenv("GBARECOMP_VSYNC");
            }
            if (g_config_show_fps) {
                setenv("GBARECOMP_SHOW_FPS", "1", 1);
            } else {
                setenv("GBARECOMP_SHOW_FPS", "0", 1);
            }

            static char arg_prog[]          = "medabots_nx";
            static char arg_bios_flag[]     = "--bios";
            static char arg_bios_path[]     = "sdmc:/switch/medabots_nx/gba_bios.bin";
            static char arg_rom_flag[]      = "--rom";
            static char arg_rom_path[256];
            std::snprintf(arg_rom_path, sizeof(arg_rom_path), "%s", active_rom.path.c_str());
            static char arg_save_flag[]     = "--save";
            static char arg_save_path[256];
            std::snprintf(arg_save_path, sizeof(arg_save_path), "%s", active_save_path.c_str());
            static char arg_state_flag[]    = "--state-dir";
            static char arg_state_dir[256];
            std::snprintf(arg_state_dir, sizeof(arg_state_dir), "%s", active_state_dir.c_str());
            static char arg_linear_flag[]   = "--linear-filter";
            static char arg_uncapped_flag[] = "--uncapped";
            static char arg_hle[]           = "--bios-hle";

            std::vector<char*> av;
            av.push_back(argv && argv[0] ? argv[0] : arg_prog);
            av.push_back(arg_bios_flag);
            av.push_back(arg_bios_path);
            av.push_back(arg_rom_flag);
            av.push_back(arg_rom_path);
            av.push_back(arg_save_flag);
            av.push_back(arg_save_path);
            av.push_back(arg_state_flag);
            av.push_back(arg_state_dir);
            av.push_back(arg_hle);

            if (g_medabots_qol.video_filter == MEDABOTS_FILTER_BILINEAR) {
                av.push_back(arg_linear_flag);
            }
            if (g_medabots_qol.uncapped) {
                av.push_back(arg_uncapped_flag);
            }
            av.push_back(nullptr);

            GameThreadArgs thread_args;
            thread_args.argc = static_cast<int>(av.size() - 1);
            thread_args.argv = av.data();
            thread_args.opts = &opts;
            thread_args.return_code = 0;

            Thread game_thread;
            constexpr size_t kStackSize = 32 * 1024 * 1024; // 32 MiB stack
            Result rc = threadCreate(&game_thread, game_runner_thread, &thread_args, nullptr, kStackSize, 0x2C, 1);
            if (R_FAILED(rc)) {
                log_boot("ERROR: Failed to create game thread (rc=0x%x)!\n", rc);
                return 1;
            }

            log_boot("Launching game thread...\n");
            rc = threadStart(&game_thread);
            if (R_FAILED(rc)) {
                log_boot("ERROR: Failed to start game thread (rc=0x%x)!\n", rc);
                threadClose(&game_thread);
                return 1;
            }

            threadWaitForExit(&game_thread);
            threadClose(&game_thread);
            last_return_code = thread_args.return_code;
            if (g_medabots_qol.reset_requested) {
                log_boot("Reset requested from QoL menu; rebooting runtime...\n");
            }
        } while (g_medabots_qol.reset_requested != 0);

        need_selector = (g_medabots_qol.switch_game_requested != 0 && detected_roms.size() >= 2);
        if (need_selector) {
            log_boot("Switch Game requested; returning to Boot Version Selector...\n");
        }
    } while (need_selector);

    return last_return_code;
#else
    gbarecomp::RunOptions opts;
    std::vector<std::string> args(argv, argv + argc);
    opts.builtin_game_name = "Medabots";
    opts.builtin_rom_sha1 = "c4572428ea97b302f699a3b4eba2a1f0e87c1c9c";
    opts.builtin_rom_crc32 = 0xe144ded2u;
    opts.mod_game_id = "medabots";
    opts.launcher_save_path = "saves/rom.sav";
    opts.mod_owns_adaptive_view = false;
    opts.max_view_width = 240;
    opts.max_resize_view_width = 240;
    opts.resize_driven_view = false;
    opts.extended_view_init = nullptr;
    opts.high_resolution_affine_provider = nullptr;
    static const char* const view_labels[] = {"Native (3:2)"};
    static const uint16_t view_widths[] = {240};
    opts.launcher_aspect_labels = view_labels;
    opts.launcher_aspect_view_widths = view_widths;
    opts.launcher_num_aspects = 1;
    opts.launcher_expose_widescreen = false;
    opts.launcher_expose_adaptive_view = false;
    opts.launcher_expose_sharp_filter = true;
    opts.launcher_default_sharp_filter = true;
    opts.launcher_expose_affine_filter = false;
    opts.launcher_default_affine_filter = false;
    opts.launcher_game_config = "game.toml";
#if defined(GBARECOMP_RECOMP_UI)
    if (game_launcher_preboot(args, opts)) return 0;
#endif
    std::vector<char*> av;
    av.reserve(args.size());
    for (auto& arg : args) av.push_back(arg.data());
    return gbarecomp::run_game(static_cast<int>(av.size()), av.data(), opts);
#endif
}
