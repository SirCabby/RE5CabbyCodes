#pragma once

#include <windows.h>

#include <cstddef>

namespace re5cc::proxy {

// The mod ships as wmvcore.dll (proxy.cpp says why). Load the real one - wmvcore_orig.dll from `dir` (absolute path,
// trailing separator) when there is one (another mod's wmvcore.dll the player had there, renamed; a copy of this mod
// under that name is passed over), else the system's - pin it, and point every thunk at its function of the same
// name, or at a stub that answers E_NOTIMPL for one it lacks. False when the game cannot run with it: nothing
// loadable, or one without WMCreateSyncReader, which re5dx9.exe imports. The caller shows failure() and refuses to
// load.
bool load_original(const char* dir);

const char* failure();  // why the load failed, written for the player (a message box)

// What in the game's folder the player has to sort out, checked as the DLL loads, before anything of the mod's runs
// (its log included). `message` gets what to do, written for the player (a message box).
enum class Folder {
  fine,
  // An earlier version of the mod - it was d3d9.dll - is still there, and loaded: it runs as before, and this one only
  // passes the calls into wmvcore.dll on (two would hook the same things).
  earlier_version,
  // Something to tell the player, then run as usual: d3d9_orig.dll with no d3d9.dll (an earlier version had another
  // mod's d3d9.dll renamed to it, and nothing loads it now), or a copy of this mod as d3d9_orig.dll or
  // wmvcore_orig.dll (passed over).
  notice,
};
Folder check_folder(const char* dir, char* message, size_t size);

// The Direct3DCreate9 the mod's own calls on to, once the game asks for one: another mod's d3d9.dll in `dir` when the
// loader loaded it for the exe (ReShade, dgVoodoo, DXVK on Windows: the exe imports d3d9.dll, so it still loads from
// the game's folder), else `resolved` - the one Enigma's loader resolved for the game, the system's - else the
// system's d3d9.dll's. Logged. Null when there is none.
void* d3d9_create9(const char* dir, void* resolved);

// A file of this mod's own build - an earlier version, or a copy under another name: it holds the mod's name.
bool file_is_mod(const char* path);

}  // namespace re5cc::proxy
