#pragma once
// HardRPG browser handoff, compiled with -Dproto_launcher=true.
#ifdef MKXPZ_PROTO_LAUNCHER

#include <string>
#include <vector>
#include <map>

// Returns the standalone OneShot game directory when xScripts.rxdata is found
// in ux0:/data/oneshot/ (preferred) or ux0:/data/hardrpg/games/OneShot/.
std::string standaloneOneshotFolder();

// Decides which project boots: standalone OneShot when installed, else the stub
// picker (app0:/stub) when no pick file exists, else a nested game under games/
// or a prepared ZIP under cache/.
// Always returns true. consume=false validates without removing the handoff.
bool protoLauncherPick(std::string &gameFolder, int &rgssVersion,
                       std::vector<std::string> &rtps, std::string &vitaConfigPath,
                       std::map<std::string, std::string> &rtpRoots, bool consume = true,
                       std::string *execName = nullptr);

#endif // MKXPZ_PROTO_LAUNCHER
