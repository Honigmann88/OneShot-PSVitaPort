#include "binding-util.h"
#include "util/debugwriter.h"

#include <zlib.h>
#include <cstdint>
#include <string>
#ifdef __vita__
#include <psp2/io/stat.h>
#endif

namespace {

std::string s_yesText("Yes");
std::string s_noText("No");
std::string s_journalPage;
std::string s_journalLang("en");
bool s_obscuredCleared = false;
bool s_allowExit = true;
bool s_exiting = false;

enum OneshotMsgType {
    MSG_INFO = 0,
    MSG_YESNO = 1,
    MSG_WARN = 2,
    MSG_ERR = 3
};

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
    std::string bodyStr(RSTRING_PTR(body), RSTRING_LEN(body));
    std::string titleStr = NIL_P(title) ? "" : std::string(RSTRING_PTR(title), RSTRING_LEN(title));
    Debug() << "[OneShot] msgbox type=" << type << " title=" << titleStr << " body=" << bodyStr;
    return Qtrue;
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
    s_obscuredCleared = false;
    return Qnil;
}

RB_METHOD(oneshotObscuredCleared) {
    RB_UNUSED_PARAM;
    return rb_bool_new(s_obscuredCleared);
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
    Debug() << "[OneShot] shake (stub)";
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

// ---------------------------------------------------------------- Wallpaper

RB_METHOD(wallpaperSet) {
    RB_UNUSED_PARAM;
    const char *name;
    int color = 0;
    rb_get_args(argc, argv, "z|i", &name, &color RB_ARG_END);
    Debug() << "[OneShot] Wallpaper.set name=" << name << " color=" << color;
    return Qnil;
}

RB_METHOD(wallpaperReset) {
    RB_UNUSED_PARAM;
    Debug() << "[OneShot] Wallpaper.reset";
    return Qnil;
}

// ---------------------------------------------------------------- Journal

RB_METHOD(journalSet) {
    RB_UNUSED_PARAM;
    const char *name;
    rb_get_args(argc, argv, "z", &name RB_ARG_END);
    s_journalPage = name;
    Debug() << "[OneShot] Journal.set page=" << s_journalPage;
    return Qnil;
}

RB_METHOD(journalActive) {
    RB_UNUSED_PARAM;
    return Qfalse;
}

RB_METHOD(journalSetLang) {
    RB_UNUSED_PARAM;
    const char *lang;
    rb_get_args(argc, argv, "z", &lang RB_ARG_END);
    s_journalLang = lang;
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
    return Qfalse;
}

RB_METHOD(steamUnlock) {
    RB_UNUSED_PARAM;
    const char *name;
    rb_get_args(argc, argv, "z", &name RB_ARG_END);
    Debug() << "[OneShot] Steam.unlock name=" << name;
    return Qnil;
}

RB_METHOD(steamLock) {
    RB_UNUSED_PARAM;
    const char *name;
    rb_get_args(argc, argv, "z", &name RB_ARG_END);
    Debug() << "[OneShot] Steam.lock name=" << name;
    return Qnil;
}

RB_METHOD(steamUnlocked) {
    RB_UNUSED_PARAM;
    const char *name;
    rb_get_args(argc, argv, "z", &name RB_ARG_END);
    return Qfalse;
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
#ifdef __vita__
    sceIoMkdir("ux0:/data/hardrpg/oneshot_save", 0777);
    sceIoMkdir("ux0:/data/hardrpg/oneshot_docs", 0777);
#endif
    VALUE oneshot = rb_define_module("Oneshot");
    VALUE msg = rb_define_module_under(oneshot, "Msg");

    rb_const_set(oneshot, rb_intern("OS"), rb_utf8_str_new_cstr("vita"));
    rb_const_set(oneshot, rb_intern("DE"), rb_utf8_str_new_cstr("vita"));
    rb_const_set(oneshot, rb_intern("USER_NAME"), rb_utf8_str_new_cstr("Player"));
    rb_const_set(oneshot, rb_intern("SAVE_PATH"), rb_utf8_str_new_cstr("ux0:/data/hardrpg/oneshot_save"));
    rb_const_set(oneshot, rb_intern("DOCS_PATH"), rb_utf8_str_new_cstr("ux0:/data/hardrpg/oneshot_docs"));
    rb_const_set(oneshot, rb_intern("GAME_PATH"), rb_utf8_str_new_cstr("ux0:/data/hardrpg/oneshot_docs"));
    rb_const_set(oneshot, rb_intern("JOURNAL"), rb_utf8_str_new_cstr("README.txt"));
    rb_const_set(oneshot, rb_intern("LANG"), rb_utf8_str_new_cstr("en"));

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
    rb_const_set(steam, rb_intern("USER_NAME"), Qnil);
    rb_const_set(steam, rb_intern("LANG"), Qnil);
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
