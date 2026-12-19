#include "binding-util.h"
#include "config.h"
#include "display/graphics.h"
#include "sharedstate.h"
#include "util/debugwriter.h"

#include <ruby/thread.h>
#include <sys/stat.h>
#include <zlib.h>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#ifdef __vita__
#include <psp2/apputil.h>
#include <psp2/io/stat.h>
#include <psp2/system_param.h>

/* Defined in binding/binding-mri.cpp */
bool hardrpgSteamAchievement(const char *id, bool unlock);
bool hardrpgSteamAchievementLock(const char *id);
void hardrpgRegisterAchievements();
#endif

namespace {

std::string s_yesText("Yes");
std::string s_noText("No");
std::mutex s_obscuredMutex;
std::vector<uint8_t> s_obscuredMap(static_cast<size_t>(ONESHOT_OBSCURED_W) * ONESHOT_OBSCURED_H, 255);
size_t s_obscuredRemaining = static_cast<size_t>(ONESHOT_OBSCURED_W) * ONESHOT_OBSCURED_H;
std::atomic<bool> s_obscuredCleared{false};
std::atomic<uint64_t> s_obscuredVersion{1};
bool s_allowExit = true;
bool s_exiting = false;

std::mutex s_wallpaperMutex;
OneshotWallpaperState s_wallpaperState;
bool s_wallpaperLoaded = false;

std::mutex s_journalMutex;
OneshotJournalState s_journalState{"", "en", "", 0};
bool s_journalLoaded = false;
bool s_journalLangPersisted = false;
std::atomic<bool> s_journalOverlayOpen{false};
std::atomic<bool> s_journalCloseRequested{false};

const char *wallpaperStateFilePath() {
#ifdef __vita__
    return "ux0:/data/hardrpg/oneshot_save/wallpaper_state.txt";
#else
    return "wallpaper_state.txt";
#endif
}

const char *journalStateFilePath() {
#ifdef __vita__
    return "ux0:/data/hardrpg/oneshot_save/journal_state.txt";
#else
    return "journal_state.txt";
#endif
}

std::string toLowerAscii(std::string s) {
    for (char &ch : s)
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return s;
}

std::string toUpperAscii(std::string s) {
    for (char &ch : s)
        ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    return s;
}

bool isRegularFilePath(const std::string &path) {
    if (path.empty())
        return false;
    struct stat st;
    return stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

std::string resolveWallpaperImagePath(const std::string &rawName) {
    if (rawName.empty())
        return "";

    std::string name = rawName;
    for (char &ch : name) {
        if (ch == '\\')
            ch = '/';
    }

    // Match oneshot-ref non-Windows lookup: replace "w32" with "unix" for .png.
    std::string nameFix = name;
    const size_t w32Pos = nameFix.find("w32");
    if (w32Pos != std::string::npos && w32Pos + 3 <= nameFix.size()) {
        nameFix.replace(w32Pos, 3, "unix");
    }

    std::string gameFolder;
    if (shState) {
        gameFolder = shState->config().gameFolder;
        while (!gameFolder.empty() && (gameFolder.back() == '/' || gameFolder.back() == '\\'))
            gameFolder.pop_back();
    }

    std::vector<std::string> dirs;
    if (!gameFolder.empty()) {
        dirs.push_back(gameFolder + "/Wallpaper/");
        dirs.push_back(gameFolder + "/wallpaper/");
    }
    dirs.push_back("Wallpaper/");
    dirs.push_back("wallpaper/");
#ifdef __vita__
    dirs.push_back("ux0:/data/hardrpg/oneshot_docs/Wallpaper/");
#endif

    const std::string suffixes[] = {
        nameFix + ".png",
        name + ".png",
        name + ".bmp",
        nameFix + ".bmp",
        nameFix + ".jpg",
        name + ".jpg",
        nameFix + ".jpeg",
        name + ".jpeg",
        name,
        nameFix
    };

    for (const std::string &dir : dirs) {
        for (const std::string &sfx : suffixes) {
            const std::string candidate = dir + sfx;
            if (isRegularFilePath(candidate))
                return candidate;
        }
    }

    if (!gameFolder.empty()) {
        const std::string direct = gameFolder + "/" + name;
        if (isRegularFilePath(direct))
            return direct;
        return gameFolder + "/Wallpaper/" + nameFix + ".png";
    }
    if (isRegularFilePath(name))
        return name;
    return "Wallpaper/" + nameFix + ".png";
}

void saveWallpaperStateLocked() {
#ifdef __vita__
    sceIoMkdir("ux0:/data/hardrpg", 0777);
    sceIoMkdir("ux0:/data/hardrpg/oneshot_save", 0777);
#endif
    FILE *fp = std::fopen(wallpaperStateFilePath(), "wb");
    if (!fp)
        return;
    if (s_wallpaperState.active) {
        std::fprintf(fp, "active=1\nname=%s\npath=%s\ncolor=%06x\n",
                     s_wallpaperState.name.c_str(),
                     s_wallpaperState.imagePath.c_str(),
                     static_cast<unsigned int>(s_wallpaperState.color & 0xFFFFFFu));
    } else {
        std::fprintf(fp, "active=0\n");
    }
    std::fclose(fp);
}

void loadWallpaperStateLocked() {
    s_wallpaperLoaded = true;
    FILE *fp = std::fopen(wallpaperStateFilePath(), "rb");
    if (!fp)
        return;

    OneshotWallpaperState loaded;
    char buf[1024];
    while (std::fgets(buf, sizeof(buf), fp)) {
        std::string line(buf);
        while (!line.empty() && (line.back() == '\n' || line.back() == '\r'))
            line.pop_back();
        if (line.rfind("active=", 0) == 0) {
            loaded.active = (line.substr(7) == "1");
        } else if (line.rfind("name=", 0) == 0) {
            loaded.name = line.substr(5);
        } else if (line.rfind("path=", 0) == 0) {
            loaded.imagePath = line.substr(5);
        } else if (line.rfind("color=", 0) == 0) {
            loaded.color = static_cast<uint32_t>(std::strtoul(line.c_str() + 6, nullptr, 16)) & 0xFFFFFFu;
        }
    }
    std::fclose(fp);

    if (loaded.active) {
        if (!isRegularFilePath(loaded.imagePath) && !loaded.name.empty()) {
            loaded.imagePath = resolveWallpaperImagePath(loaded.name);
        }
        s_wallpaperState = std::move(loaded);
    } else {
        s_wallpaperState = OneshotWallpaperState{};
    }
}

std::string resolveJournalImagePath(const std::string &rawName, const std::string &rawLang) {
    if (rawName.empty())
        return "";

    std::string name = rawName;
    for (char &ch : name) {
        if (ch == '\\')
            ch = '/';
    }
    while (!name.empty() && std::isspace(static_cast<unsigned char>(name.front())))
        name.erase(name.begin());
    while (!name.empty() && std::isspace(static_cast<unsigned char>(name.back())))
        name.pop_back();
    if (name.empty())
        return "";

    std::string lang = rawLang;
    while (!lang.empty() && std::isspace(static_cast<unsigned char>(lang.front())))
        lang.erase(lang.begin());
    while (!lang.empty() && std::isspace(static_cast<unsigned char>(lang.back())))
        lang.pop_back();

    std::vector<std::string> langDirs;
    auto addLangDir = [&](const std::string &cand) {
        if (cand.empty())
            return;
        const std::string low = toLowerAscii(cand);
        if (low == "en" || low == "en_us")
            return;
        for (const auto &existing : langDirs) {
            if (existing == cand)
                return;
        }
        langDirs.push_back(cand);
    };
    if (!lang.empty()) {
        addLangDir(toLowerAscii(lang));
        addLangDir(lang);
        addLangDir(toUpperAscii(lang));
        const size_t us = lang.find('_');
        if (us != std::string::npos && us > 0)
            addLangDir(toLowerAscii(lang.substr(0, us)));
    }

    std::string gameFolder;
    if (shState) {
        gameFolder = shState->config().gameFolder;
        while (!gameFolder.empty() && (gameFolder.back() == '/' || gameFolder.back() == '\\'))
            gameFolder.pop_back();
    }

    std::vector<std::string> dirs;
    if (!gameFolder.empty()) {
        dirs.push_back(gameFolder + "/Graphics/Journal/");
        dirs.push_back(gameFolder + "/Journal/");
    }
    dirs.push_back("Graphics/Journal/");
    dirs.push_back("Journal/");

    auto tryBaseInDir = [&](const std::string &dir, const std::string &base, std::string &out) -> bool {
        const std::string bmp = dir + base + ".bmp";
        if (isRegularFilePath(bmp)) {
            out = bmp;
            return true;
        }
        const std::string png = dir + base + ".png";
        if (isRegularFilePath(png)) {
            out = png;
            return true;
        }
        if (base.find('.') != std::string::npos) {
            const std::string exact = dir + base;
            if (isRegularFilePath(exact)) {
                out = exact;
                return true;
            }
        }
        return false;
    };

    std::string found;
    // Match oneshot-ref journal.c lookup: Graphics/Journal/<lang>/<name>.bmp
    // then fall back to root Graphics/Journal/<name>.bmp (with .png fallback).
    for (const std::string &dir : dirs) {
        for (const std::string &ld : langDirs) {
            if (tryBaseInDir(dir + ld + "/", name, found))
                return found;
        }
        if (tryBaseInDir(dir, name, found))
            return found;
    }

    // Fallback if caller passed "name_lang" directly.
    const size_t us = name.find('_');
    if (us != std::string::npos && us > 0 && us + 1 < name.size()) {
        const std::string basePart = name.substr(0, us);
        const std::string langPart = name.substr(us + 1);
        const std::string langPartLow = toLowerAscii(langPart);
        for (const std::string &dir : dirs) {
            if (langPartLow != "en" && langPartLow != "en_us") {
                if (tryBaseInDir(dir + langPartLow + "/", basePart, found))
                    return found;
                if (langPart != langPartLow && tryBaseInDir(dir + langPart + "/", basePart, found))
                    return found;
            }
            if (tryBaseInDir(dir, basePart, found))
                return found;
        }
    }

    if (!gameFolder.empty())
        return gameFolder + "/Graphics/Journal/" + name + ".bmp";
    return "Graphics/Journal/" + name + ".bmp";
}

void saveJournalStateLocked() {
#ifdef __vita__
    sceIoMkdir("ux0:/data/hardrpg", 0777);
    sceIoMkdir("ux0:/data/hardrpg/oneshot_save", 0777);
#endif
    FILE *fp = std::fopen(journalStateFilePath(), "wb");
    if (!fp)
        return;
    std::fprintf(fp, "name=%s\nlang=%s\npath=%s\n",
                 s_journalState.name.c_str(),
                 s_journalState.lang.c_str(),
                 s_journalState.imagePath.c_str());
    std::fclose(fp);
}

void loadJournalStateLocked() {
    s_journalLoaded = true;
    s_journalLangPersisted = false;
    FILE *fp = std::fopen(journalStateFilePath(), "rb");
    if (!fp)
        return;

    OneshotJournalState loaded;
    loaded.lang = "en";
    char buf[1024];
    while (std::fgets(buf, sizeof(buf), fp)) {
        std::string line(buf);
        while (!line.empty() && (line.back() == '\n' || line.back() == '\r'))
            line.pop_back();
        if (line.rfind("name=", 0) == 0) {
            loaded.name = line.substr(5);
        } else if (line.rfind("lang=", 0) == 0) {
            std::string l = line.substr(5);
            if (!l.empty()) {
                loaded.lang = std::move(l);
                s_journalLangPersisted = true;
            }
        } else if (line.rfind("path=", 0) == 0) {
            loaded.imagePath = line.substr(5);
        }
    }
    std::fclose(fp);

    if (!loaded.name.empty()) {
        if (!isRegularFilePath(loaded.imagePath)) {
            loaded.imagePath = resolveJournalImagePath(loaded.name, loaded.lang);
        }
        loaded.revision = s_journalState.revision + 1;
    } else {
        loaded.imagePath.clear();
        loaded.revision = s_journalState.revision;
    }
    s_journalState = std::move(loaded);
}

enum OneshotMsgType {
    MSG_INFO = 0,
    MSG_YESNO = 1,
    MSG_WARN = 2,
    MSG_ERR = 3
};

std::string trimAsciiWhitespace(const std::string &s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start])))
        ++start;
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1])))
        --end;
    return s.substr(start, end - start);
}

std::string trimTrailingSpaces(std::string s) {
    while (!s.empty() && s.back() == ' ')
        s.pop_back();
    return s;
}

#ifdef __vita__
void ensureVitaAppUtilInit() {
    SceAppUtilInitParam initParam{};
    SceAppUtilBootParam bootParam{};
    sceAppUtilInit(&initParam, &bootParam);
}

std::string vitaSystemUserName() {
    SceChar8 buf[SCE_SYSTEM_PARAM_USERNAME_MAXSIZE + 1] = {};
    int rc = sceAppUtilSystemParamGetString(SCE_SYSTEM_PARAM_ID_USERNAME,
                                            buf, SCE_SYSTEM_PARAM_USERNAME_MAXSIZE);
    if (rc < 0) {
        ensureVitaAppUtilInit();
        std::memset(buf, 0, sizeof(buf));
        rc = sceAppUtilSystemParamGetString(SCE_SYSTEM_PARAM_ID_USERNAME,
                                            buf, SCE_SYSTEM_PARAM_USERNAME_MAXSIZE);
    }
    if (rc < 0)
        return "Player";
    buf[SCE_SYSTEM_PARAM_USERNAME_MAXSIZE] = 0;
    std::string name = trimAsciiWhitespace(reinterpret_cast<const char *>(buf));
    return name.empty() ? "Player" : name;
}

std::string vitaSystemLanguage() {
    int lang = SCE_SYSTEM_PARAM_LANG_ENGLISH_US;
    int rc = sceAppUtilSystemParamGetInt(SCE_SYSTEM_PARAM_ID_LANG, &lang);
    if (rc < 0) {
        ensureVitaAppUtilInit();
        lang = SCE_SYSTEM_PARAM_LANG_ENGLISH_US;
        rc = sceAppUtilSystemParamGetInt(SCE_SYSTEM_PARAM_ID_LANG, &lang);
    }
    if (rc < 0)
        return "en";
    switch (lang) {
        case SCE_SYSTEM_PARAM_LANG_JAPANESE:      return "ja";
        case SCE_SYSTEM_PARAM_LANG_FRENCH:        return "fr";
        case SCE_SYSTEM_PARAM_LANG_SPANISH:       return "es";
        case SCE_SYSTEM_PARAM_LANG_ITALIAN:       return "it";
        case SCE_SYSTEM_PARAM_LANG_RUSSIAN:       return "ru";
        case SCE_SYSTEM_PARAM_LANG_KOREAN:        return "ko";
        case SCE_SYSTEM_PARAM_LANG_PORTUGUESE_BR:
        case SCE_SYSTEM_PARAM_LANG_PORTUGUESE_PT: return "pt_BR";
        case SCE_SYSTEM_PARAM_LANG_CHINESE_S:     return "zh_CN";
        case SCE_SYSTEM_PARAM_LANG_CHINESE_T:     return "zh_CHT";
        default:                                  return "en";
    }
}

void ensureRegularFile(const char *path, const char *fallbackContent) {
    struct stat st;
    if (stat(path, &st) == 0 && S_ISREG(st.st_mode))
        return;
    FILE *fp = std::fopen(path, "wb");
    if (fp) {
        const size_t len = std::strlen(fallbackContent);
        std::fwrite(fallbackContent, 1, len, fp);
        std::fclose(fp);
    }
}
#endif

struct MsgBoxCallCtx {
    int type = 0;
    std::string title;
    std::string body;
    std::string yesLabel;
    std::string noLabel;
    bool result = true;
};

void *msgBoxWorkerFn(void *raw) {
    MsgBoxCallCtx *ctx = static_cast<MsgBoxCallCtx *>(raw);
    ctx->result = shState->graphics().showOneshotDialog(
        ctx->type, ctx->title, ctx->body, ctx->yesLabel, ctx->noLabel);
    return nullptr;
}

void msgBoxUbf(void *) {
    shState->graphics().cancelOneshotDialog();
}

} // namespace

// ---------------------------------------------------------------- Oneshot

RB_METHOD(oneshotSetYesNo) {
    RB_UNUSED_PARAM;
    const char *yes;
    const char *no;
    rb_get_args(argc, argv, "zz", &yes, &no RB_ARG_END);
    s_yesText = yes;
    s_noText = no;
    return Qnil;
}

RB_METHOD(oneshotMsgBox) {
    RB_UNUSED_PARAM;
    int type;
    VALUE body;
    VALUE title = Qnil;
    rb_get_args(argc, argv, "iS|S", &type, &body, &title RB_ARG_END);
    std::string bodyStr = trimTrailingSpaces(std::string(RSTRING_PTR(body), RSTRING_LEN(body)));
    std::string titleStr = NIL_P(title) ? "" : std::string(RSTRING_PTR(title), RSTRING_LEN(title));
    if (titleStr.empty())
        titleStr = "OneShot";
    Debug() << "[OneShot] msgbox type=" << type << " title=" << titleStr << " body=" << bodyStr;

    if (shState->graphics().isRenderThread()) {
        bool res = shState->graphics().showOneshotDialog(type, titleStr, bodyStr, s_yesText, s_noText);
        return rb_bool_new(res);
    }

    MsgBoxCallCtx ctx;
    ctx.type = type;
    ctx.title = titleStr;
    ctx.body = bodyStr;
    ctx.yesLabel = s_yesText;
    ctx.noLabel = s_noText;
    ctx.result = (type != MSG_YESNO);
    rb_thread_call_without_gvl(msgBoxWorkerFn, &ctx, msgBoxUbf, nullptr);
    return rb_bool_new(ctx.result);
}

RB_METHOD(oneshotTextInput) {
    RB_UNUSED_PARAM;
    VALUE prompt;
    int charLimit = 100;
    VALUE font = Qnil;
    rb_get_args(argc, argv, "S|iS", &prompt, &charLimit, &font RB_ARG_END);
    std::string promptStr(RSTRING_PTR(prompt), RSTRING_LEN(prompt));
    Debug() << "[OneShot] textinput prompt=" << promptStr << " limit=" << charLimit;
    return rb_utf8_str_new_cstr("Player");
}

RB_METHOD(oneshotResetObscured) {
    RB_UNUSED_PARAM;
    oneshotResetObscuredBuffer();
    return Qnil;
}

RB_METHOD(oneshotObscuredCleared) {
    RB_UNUSED_PARAM;
    return rb_bool_new(oneshotObscuredCleared());
}

RB_METHOD(oneshotAllowExit) {
    RB_UNUSED_PARAM;
    bool allowExit;
    rb_get_args(argc, argv, "b", &allowExit RB_ARG_END);
    s_allowExit = allowExit;
    return Qnil;
}

RB_METHOD(oneshotExiting) {
    RB_UNUSED_PARAM;
    bool exiting;
    rb_get_args(argc, argv, "b", &exiting RB_ARG_END);
    s_exiting = exiting;
    return Qnil;
}

RB_METHOD(oneshotShake) {
    RB_UNUSED_PARAM;
    if (shState)
        shState->graphics().runOneshotShake();
    return Qnil;
}

RB_METHOD(oneshotCRC32) {
    RB_UNUSED_PARAM;
    VALUE str;
    rb_get_args(argc, argv, "S", &str RB_ARG_END);
    uLong crc = ::crc32(0L, Z_NULL, 0);
    crc = ::crc32(crc,
                  reinterpret_cast<const Bytef *>(RSTRING_PTR(str)),
                  static_cast<uInt>(RSTRING_LEN(str)));
    return UINT2NUM(static_cast<uint32_t>(crc));
}

// ---------------------------------------------------------------- Obscured

void oneshotResetObscuredBuffer() {
    std::lock_guard<std::mutex> lock(s_obscuredMutex);
    const size_t total = static_cast<size_t>(ONESHOT_OBSCURED_W) * ONESHOT_OBSCURED_H;
    s_obscuredMap.assign(total, 255);
    s_obscuredRemaining = total;
    s_obscuredCleared.store(false, std::memory_order_release);
    s_obscuredVersion.fetch_add(1, std::memory_order_release);
}

bool oneshotObscuredCleared() {
    return s_obscuredCleared.load(std::memory_order_acquire);
}

uint64_t oneshotObscuredVersion() {
    return s_obscuredVersion.load(std::memory_order_acquire);
}

uint64_t oneshotCopyObscuredMap(std::vector<uint8_t> &out) {
    std::lock_guard<std::mutex> lock(s_obscuredMutex);
    const size_t total = static_cast<size_t>(ONESHOT_OBSCURED_W) * ONESHOT_OBSCURED_H;
    if (s_obscuredMap.size() != total) {
        s_obscuredMap.assign(total, 255);
        s_obscuredRemaining = total;
        s_obscuredCleared.store(false, std::memory_order_release);
    }
    out = s_obscuredMap;
    return s_obscuredVersion.load(std::memory_order_acquire);
}

void oneshotUpdateObscuredForFrameRect(float frameLeft, float frameTop,
                                       float frameW, float frameH,
                                       int screenW, int screenH) {
    if (frameW <= 0.f || frameH <= 0.f || screenW <= 0 || screenH <= 0)
        return;

    const float frameRight = frameLeft + frameW;
    const float frameBottom = frameTop + frameH;

    // Fast path: entire game frame is inside the Vita screen bounds.
    if (frameLeft >= 0.f && frameTop >= 0.f &&
        frameRight <= float(screenW) && frameBottom <= float(screenH)) {
        return;
    }

    const float visL = std::max(0.f, frameLeft);
    const float visT = std::max(0.f, frameTop);
    const float visR = std::min(float(screenW), frameRight);
    const float visB = std::min(float(screenH), frameBottom);

    int gx0 = 0, gx1 = 0, gy0 = 0, gy1 = 0;
    if (visR > visL && visB > visT) {
        const float u0 = (visL - frameLeft) / frameW;
        const float u1 = (visR - frameLeft) / frameW;
        const float v0 = (visT - frameTop) / frameH;
        const float v1 = (visB - frameTop) / frameH;

        gx0 = (frameLeft >= 0.f) ? 0
                                 : std::max(0, std::min(ONESHOT_OBSCURED_W, int(std::floor(u0 * ONESHOT_OBSCURED_W + 0.5f))));
        gx1 = (frameRight <= float(screenW)) ? ONESHOT_OBSCURED_W
                                             : std::max(0, std::min(ONESHOT_OBSCURED_W, int(std::floor(u1 * ONESHOT_OBSCURED_W + 0.5f))));
        gy0 = (frameTop >= 0.f) ? 0
                                : std::max(0, std::min(ONESHOT_OBSCURED_H, int(std::floor(v0 * ONESHOT_OBSCURED_H + 0.5f))));
        gy1 = (frameBottom <= float(screenH)) ? ONESHOT_OBSCURED_H
                                              : std::max(0, std::min(ONESHOT_OBSCURED_H, int(std::floor(v1 * ONESHOT_OBSCURED_H + 0.5f))));
        if (gx0 == 0 && gx1 == ONESHOT_OBSCURED_W &&
            gy0 == 0 && gy1 == ONESHOT_OBSCURED_H) {
            return;
        }
    }

    std::lock_guard<std::mutex> lock(s_obscuredMutex);
    const size_t total = static_cast<size_t>(ONESHOT_OBSCURED_W) * ONESHOT_OBSCURED_H;
    if (s_obscuredMap.size() != total) {
        s_obscuredMap.assign(total, 255);
        s_obscuredRemaining = total;
    }

    bool changed = false;
    auto clearSpan = [&](int y, int xStart, int xEnd) {
        if (xEnd <= xStart)
            return;
        uint8_t *row = s_obscuredMap.data() + static_cast<size_t>(y) * ONESHOT_OBSCURED_W;
        for (int x = xStart; x < xEnd; ++x) {
            if (row[x] != 0) {
                row[x] = 0;
                if (s_obscuredRemaining > 0)
                    --s_obscuredRemaining;
                changed = true;
            }
        }
    };

    if (gx1 <= gx0 || gy1 <= gy0) {
        for (int y = 0; y < ONESHOT_OBSCURED_H; ++y)
            clearSpan(y, 0, ONESHOT_OBSCURED_W);
    } else {
        for (int y = 0; y < gy0; ++y)
            clearSpan(y, 0, ONESHOT_OBSCURED_W);
        for (int y = gy0; y < gy1; ++y) {
            clearSpan(y, 0, gx0);
            clearSpan(y, gx1, ONESHOT_OBSCURED_W);
        }
        for (int y = gy1; y < ONESHOT_OBSCURED_H; ++y)
            clearSpan(y, 0, ONESHOT_OBSCURED_W);
    }

    if (changed) {
        s_obscuredCleared.store(s_obscuredRemaining == 0, std::memory_order_release);
        s_obscuredVersion.fetch_add(1, std::memory_order_release);
    }
}

// ---------------------------------------------------------------- Wallpaper

OneshotWallpaperState oneshotGetWallpaperState() {
    std::lock_guard<std::mutex> lock(s_wallpaperMutex);
    if (!s_wallpaperLoaded)
        loadWallpaperStateLocked();
    return s_wallpaperState;
}

RB_METHOD(wallpaperSet) {
    RB_UNUSED_PARAM;
    const char *name;
    int color = 0;
    rb_get_args(argc, argv, "z|i", &name, &color RB_ARG_END);
    const std::string nameStr = name ? name : "";
    const std::string resolvedPath = resolveWallpaperImagePath(nameStr);
    const uint32_t rgb = static_cast<uint32_t>(color) & 0xFFFFFFu;
    {
        std::lock_guard<std::mutex> lock(s_wallpaperMutex);
        s_wallpaperLoaded = true;
        s_wallpaperState.active = !nameStr.empty();
        s_wallpaperState.name = nameStr;
        s_wallpaperState.imagePath = resolvedPath;
        s_wallpaperState.color = rgb;
        saveWallpaperStateLocked();
    }
    Debug() << "[OneShot] Wallpaper.set name=" << nameStr
            << " path=" << resolvedPath
            << " color=" << color;
    return Qnil;
}

RB_METHOD(wallpaperReset) {
    RB_UNUSED_PARAM;
    {
        std::lock_guard<std::mutex> lock(s_wallpaperMutex);
        s_wallpaperLoaded = true;
        s_wallpaperState = OneshotWallpaperState{};
        saveWallpaperStateLocked();
    }
    Debug() << "[OneShot] Wallpaper.reset";
    return Qnil;
}

// ---------------------------------------------------------------- Journal

OneshotJournalState oneshotGetJournalState() {
    std::lock_guard<std::mutex> lock(s_journalMutex);
    if (!s_journalLoaded)
        loadJournalStateLocked();
    return s_journalState;
}

bool oneshotIsJournalOverlayOpen() {
    return s_journalOverlayOpen.load(std::memory_order_acquire);
}

void oneshotSetJournalOverlayOpen(bool open) {
    s_journalOverlayOpen.store(open, std::memory_order_release);
}

bool oneshotConsumeJournalCloseRequest() {
    return s_journalCloseRequested.exchange(false, std::memory_order_acq_rel);
}

RB_METHOD(journalSet) {
    RB_UNUSED_PARAM;
    const char *name;
    rb_get_args(argc, argv, "z", &name RB_ARG_END);
    const std::string nameStr = name ? name : "";
    std::string resolvedPath;
    std::string langCopy;
    {
        std::lock_guard<std::mutex> lock(s_journalMutex);
        if (!s_journalLoaded)
            loadJournalStateLocked();
        langCopy = s_journalState.lang;
        if (nameStr.empty()) {
            // Empty string is oneshot-ref's signifier to close the journal.
            s_journalCloseRequested.store(true, std::memory_order_release);
            s_journalOverlayOpen.store(false, std::memory_order_release);
            if (!s_exiting) {
                s_journalState.name.clear();
                s_journalState.imagePath.clear();
                ++s_journalState.revision;
                saveJournalStateLocked();
            }
        } else {
            s_journalCloseRequested.store(false, std::memory_order_release);
            resolvedPath = resolveJournalImagePath(nameStr, s_journalState.lang);
            s_journalState.name = nameStr;
            s_journalState.imagePath = resolvedPath;
            ++s_journalState.revision;
            saveJournalStateLocked();
        }
    }
    Debug() << "[OneShot] Journal.set name=" << nameStr
            << " lang=" << langCopy
            << " path=" << resolvedPath;
    return Qnil;
}

RB_METHOD(journalActive) {
    RB_UNUSED_PARAM;
    return rb_bool_new(oneshotIsJournalOverlayOpen());
}

RB_METHOD(journalSetLang) {
    RB_UNUSED_PARAM;
    const char *lang;
    rb_get_args(argc, argv, "z", &lang RB_ARG_END);
    const std::string langStr = (lang && lang[0]) ? std::string(lang) : std::string("en");
    std::string resolvedPath;
    {
        std::lock_guard<std::mutex> lock(s_journalMutex);
        if (!s_journalLoaded)
            loadJournalStateLocked();
        s_journalState.lang = langStr;
        s_journalLangPersisted = true;
        if (!s_journalState.name.empty()) {
            resolvedPath = resolveJournalImagePath(s_journalState.name, s_journalState.lang);
            s_journalState.imagePath = resolvedPath;
            ++s_journalState.revision;
            saveJournalStateLocked();
        }
    }
    Debug() << "[OneShot] Journal.setLang lang=" << langStr
            << " path=" << resolvedPath;
    return Qnil;
}

// ---------------------------------------------------------------- Niko

RB_METHOD(nikoGetReady) {
    RB_UNUSED_PARAM;
    return Qnil;
}

RB_METHOD(nikoDoYourThing) {
    RB_UNUSED_PARAM;
    Debug() << "[OneShot] Niko.do_your_thing (stub)";
    return Qnil;
}

// ---------------------------------------------------------------- Steam

RB_METHOD(steamEnabled) {
    RB_UNUSED_PARAM;
#if defined(__vita__) && defined(MKXPZ_NATIVE_LAUNCHER)
    return Qtrue;
#else
    return Qfalse;
#endif
}

RB_METHOD(steamUnlock) {
    RB_UNUSED_PARAM;
    const char *name;
    rb_get_args(argc, argv, "z", &name RB_ARG_END);
    Debug() << "[OneShot] Steam.unlock name=" << name;
#if defined(__vita__) && defined(MKXPZ_NATIVE_LAUNCHER)
    hardrpgSteamAchievement(name, true);
#endif
    return Qnil;
}

RB_METHOD(steamLock) {
    RB_UNUSED_PARAM;
    const char *name;
    rb_get_args(argc, argv, "z", &name RB_ARG_END);
    Debug() << "[OneShot] Steam.lock name=" << name;
#if defined(__vita__) && defined(MKXPZ_NATIVE_LAUNCHER)
    hardrpgSteamAchievementLock(name);
#endif
    return Qnil;
}

RB_METHOD(steamUnlocked) {
    RB_UNUSED_PARAM;
    const char *name;
    rb_get_args(argc, argv, "z", &name RB_ARG_END);
#if defined(__vita__) && defined(MKXPZ_NATIVE_LAUNCHER)
    return rb_bool_new(hardrpgSteamAchievement(name, false));
#else
    return Qfalse;
#endif
}

// ---------------------------------------------------------------- Chroma

RB_METHOD(chromaPlayAnim) {
    RB_UNUSED_PARAM;
    const char *animfile;
    bool loop = false;
    rb_get_args(argc, argv, "z|b", &animfile, &loop RB_ARG_END);
    return Qnil;
}

// ---------------------------------------------------------------- Screen

RB_METHOD(screenStart) {
    RB_UNUSED_PARAM;
    return Qnil;
}

RB_METHOD(screenFinish) {
    RB_UNUSED_PARAM;
    return Qnil;
}

RB_METHOD(screenSet) {
    RB_UNUSED_PARAM;
    const char *imageName;
    rb_get_args(argc, argv, "z", &imageName RB_ARG_END);
    return Qnil;
}

void oneshotBindingInit() {
    oneshotResetObscuredBuffer();
    std::string userName = "Player";
    std::string langCode = "en";

#ifdef __vita__
    sceIoMkdir("ux0:/data/hardrpg", 0777);
    sceIoMkdir("ux0:/data/hardrpg/oneshot_save", 0777);
    sceIoMkdir("ux0:/data/hardrpg/oneshot_save/save_backups", 0777);
    sceIoMkdir("ux0:/data/hardrpg/oneshot_docs", 0777);
    sceIoMkdir("ux0:/data/hardrpg/oneshot_docs/Oneshot", 0777);

    {
        std::lock_guard<std::mutex> lock(s_wallpaperMutex);
        loadWallpaperStateLocked();
    }

    userName = vitaSystemUserName();
    langCode = vitaSystemLanguage();

    s_journalOverlayOpen.store(false, std::memory_order_release);
    s_journalCloseRequested.store(false, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(s_journalMutex);
        loadJournalStateLocked();
        if (!s_journalLangPersisted) {
            s_journalState.lang = langCode;
            if (!s_journalState.name.empty()) {
                s_journalState.imagePath = resolveJournalImagePath(s_journalState.name, s_journalState.lang);
                ++s_journalState.revision;
            }
        }
    }

    struct stat st;
    const bool isOneShot = (stat("Data/xScripts.rxdata", &st) == 0 && S_ISREG(st.st_mode));
    if (isOneShot) {
        ensureRegularFile("README.txt", "OneShot PS Vita\n");
#ifdef MKXPZ_NATIVE_LAUNCHER
        hardrpgRegisterAchievements();
#endif
        rb_eval_string(
            "unless File.respond_to?(:_hardrpg_orig_chmod)\n"
            "  class << File\n"
            "    alias_method :_hardrpg_orig_chmod, :chmod if method_defined?(:chmod)\n"
            "    def chmod(mode, *files)\n"
            "      return files.length unless respond_to?(:_hardrpg_orig_chmod)\n"
            "      begin\n"
            "        _hardrpg_orig_chmod(mode, *files)\n"
            "      rescue SystemCallError, NotImplementedError\n"
            "        files.length\n"
            "      end\n"
            "    end\n"
            "    alias_method :_hardrpg_orig_symlink, :symlink if method_defined?(:symlink)\n"
            "    def symlink(old_name, new_name)\n"
            "      begin\n"
            "        return _hardrpg_orig_symlink(old_name, new_name) if respond_to?(:_hardrpg_orig_symlink)\n"
            "      rescue SystemCallError, NotImplementedError\n"
            "      end\n"
            "      if File.file?(old_name)\n"
            "        File.open(old_name, 'rb') do |inp|\n"
            "          File.open(new_name, 'wb') { |out| out.write(inp.read) }\n"
            "        end\n"
            "      end\n"
            "      0\n"
            "    end\n"
            "  end\n"
            "end\n");
    }
#endif

    VALUE oneshot = rb_define_module("Oneshot");
    VALUE msg = rb_define_module_under(oneshot, "Msg");

    rb_const_set(oneshot, rb_intern("OS"), rb_utf8_str_new_cstr("vita"));
    rb_const_set(oneshot, rb_intern("DE"), rb_utf8_str_new_cstr("vita"));
    rb_const_set(oneshot, rb_intern("USER_NAME"), rb_utf8_str_new_cstr(userName.c_str()));
    rb_const_set(oneshot, rb_intern("SAVE_PATH"), rb_utf8_str_new_cstr("ux0:/data/hardrpg/oneshot_save"));
    rb_const_set(oneshot, rb_intern("DOCS_PATH"), rb_utf8_str_new_cstr("ux0:/data/hardrpg/oneshot_docs"));
    rb_const_set(oneshot, rb_intern("GAME_PATH"), rb_utf8_str_new_cstr("ux0:/data/hardrpg/oneshot_docs"));
    rb_const_set(oneshot, rb_intern("JOURNAL"), rb_utf8_str_new_cstr("README.txt"));
    rb_const_set(oneshot, rb_intern("LANG"), rb_utf8_str_new_cstr(langCode.c_str()));

    rb_const_set(msg, rb_intern("INFO"), INT2FIX(MSG_INFO));
    rb_const_set(msg, rb_intern("YESNO"), INT2FIX(MSG_YESNO));
    rb_const_set(msg, rb_intern("WARN"), INT2FIX(MSG_WARN));
    rb_const_set(msg, rb_intern("ERR"), INT2FIX(MSG_ERR));

    _rb_define_module_function(oneshot, "set_yes_no", oneshotSetYesNo);
    _rb_define_module_function(oneshot, "msgbox", oneshotMsgBox);
    _rb_define_module_function(oneshot, "textinput", oneshotTextInput);
    _rb_define_module_function(oneshot, "reset_obscured", oneshotResetObscured);
    _rb_define_module_function(oneshot, "obscured_cleared?", oneshotObscuredCleared);
    _rb_define_module_function(oneshot, "allow_exit", oneshotAllowExit);
    _rb_define_module_function(oneshot, "exiting", oneshotExiting);
    _rb_define_module_function(oneshot, "shake", oneshotShake);
    _rb_define_module_function(oneshot, "crc32", oneshotCRC32);

    VALUE wallpaper = rb_define_module("Wallpaper");
    _rb_define_module_function(wallpaper, "set", wallpaperSet);
    _rb_define_module_function(wallpaper, "reset", wallpaperReset);

    VALUE journal = rb_define_module("Journal");
    _rb_define_module_function(journal, "set", journalSet);
    _rb_define_module_function(journal, "active?", journalActive);
    _rb_define_module_function(journal, "setLang", journalSetLang);

    VALUE niko = rb_define_module("Niko");
    _rb_define_module_function(niko, "get_ready", nikoGetReady);
    _rb_define_module_function(niko, "do_your_thing", nikoDoYourThing);

    VALUE steam = rb_define_module("Steam");
#if defined(__vita__) && defined(MKXPZ_NATIVE_LAUNCHER)
    rb_const_set(steam, rb_intern("USER_NAME"), rb_utf8_str_new_cstr(userName.c_str()));
    rb_const_set(steam, rb_intern("LANG"), rb_utf8_str_new_cstr(langCode.c_str()));
#else
    rb_const_set(steam, rb_intern("USER_NAME"), Qnil);
    rb_const_set(steam, rb_intern("LANG"), Qnil);
#endif
    _rb_define_module_function(steam, "enabled?", steamEnabled);
    _rb_define_module_function(steam, "unlock", steamUnlock);
    _rb_define_module_function(steam, "lock", steamLock);
    _rb_define_module_function(steam, "unlocked?", steamUnlocked);

    VALUE chroma = rb_define_module("Chroma");
    _rb_define_module_function(chroma, "playAnim", chromaPlayAnim);

    VALUE screen = rb_define_module("Screen");
    _rb_define_module_function(screen, "start", screenStart);
    _rb_define_module_function(screen, "finish", screenFinish);
    _rb_define_module_function(screen, "set", screenSet);
}
