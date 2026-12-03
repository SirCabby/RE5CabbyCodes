// The mod ships as wmvcore.dll. Every function wmvcore.dll exports is a one-instruction thunk that jumps through a
// table of the real DLL's addresses - the stack and every register untouched, so the callee sees exactly the call
// that was made. None of the mod's work goes through them: what it needs of the game reaches it through the exe's own
// GetProcAddress import, which DllMain hooks (boot.cpp).
//
// Why wmvcore.dll (docs/engine.md "Why wmvcore.dll"): re5dx9.exe is wrapped by Enigma Protector, whose own import
// table names one function of each DLL the game needs, so those DLLs load - and their DllMains run - before the
// wrapper has unpacked anything. The mod has to be one of them to hook that GetProcAddress in time (the game's
// steam_api.dll is carried inside the exe, so there is no Steam DLL to stand in for). Of them, wmvcore.dll - the
// Windows Media Format runtime, the game's movie reader - loads from the game's folder with no launch option, and no
// other mod uses its name:
// - Windows looks in the program's folder first (it is not a known DLL);
// - Proton's own wmvcore.dll gives way to one beside the exe: Valve's Wine builds it --prefer-native (Proton 6.3 to
//   11, GE-Proton too; 5.13 by the older DLL_WINE_PREATTACH), where its d3d9.dll gives way only to the d3d9=n Proton
//   sets for DXVK. (wine-staging 11.21 prefers one beside the exe that carries no version resource - the mod has
//   none, and must keep it so; a Wine with neither rule wants WINEDLLOVERRIDES="wmvcore=n,b".)
// - d3d9.dll is ReShade's (and dgVoodoo's, DXVK's, the RE5 VR mod's), dinput8.dll an ASI loader's, xinput1_3.dll
//   RE5Patch's, RE3Controls' and x360ce's; version, winmm, dsound and msvfw32 are an ASI loader's other names. The mod
//   was d3d9.dll until 2026-12-02, and another mod's d3d9.dll had to be renamed d3d9_orig.dll beside it.
//
// The real wmvcore.dll is the system's (Windows' own, or Wine's under Proton), loaded by its full path - or, when the
// player already had another wmvcore.dll in the folder, that one renamed wmvcore_orig.dll.
//
// The game's Direct3DCreate9 is still the mod's own (overlay_dx9.cpp; boot.cpp's hook hands it to the game). It calls
// on to another mod's d3d9.dll in the folder when the loader loaded one, else to the one Enigma resolved (the
// system's): d3d9_create9 below. Its log line names the file, and ReShade by its version (2026-12-03: RE6CabbyCodes'
// players' crash at the start was ReShade 6.8.0's d3d9.dll meeting the adopt path this mod shares - adopt.cpp).

#include "proxy.h"

#include <cstdio>
#include <cstring>

#include "log.h"
#include "mem.h"
#include "proxy_exports.inc"

// Plain C symbols so the assembly below can name them (with the 32-bit underscore).
extern "C" {
void* g_proxy_orig[PROXY_EXPORT_COUNT] = {};
}

// One thunk per export: `jmp [g_proxy_orig + i*4]`, defined at file scope in
// assembly so no prologue or epilogue is ever emitted around the jump.
#define PROXY_THUNK(i, name, args)                             \
  asm(".text\n"                                                \
      ".globl _wmvcore_" #i "\n"                               \
      "_wmvcore_" #i ":\n"                                     \
      "\tjmp *_g_proxy_orig+" #i "*4\n");
PROXY_EXPORTS(PROXY_THUNK)
#undef PROXY_THUNK

// What a function the real DLL lacks answers: E_NOTIMPL in eax, its arguments
// taken off the stack (wmvcore's exports are __stdcall and answer HRESULTs). The
// game imports none that one lacks, so only something resolving a name at run
// time can get here (Wine's has no WMCreateLicenseRevocationAgentPrivate).
#define PROXY_STUB(i, name, args)                              \
  asm(".text\n"                                                \
      ".globl _wmvcore_missing_" #i "\n"                       \
      "_wmvcore_missing_" #i ":\n"                             \
      "\tmovl $0x80004001, %eax\n"                             \
      "\tret $" #args "\n");
PROXY_EXPORTS(PROXY_STUB)
#undef PROXY_STUB

extern "C" {
#define PROXY_DECL(i, name, args) void wmvcore_missing_##i();
PROXY_EXPORTS(PROXY_DECL)
#undef PROXY_DECL
}

namespace re5cc::proxy {
namespace {

constexpr const char* const kNames[] = {
#define PROXY_NAME(i, name, args) name,
    PROXY_EXPORTS(PROXY_NAME)
#undef PROXY_NAME
};
void* const kMissing[] = {
#define PROXY_MISSING(i, name, args) reinterpret_cast<void*>(&wmvcore_missing_##i),
    PROXY_EXPORTS(PROXY_MISSING)
#undef PROXY_MISSING
};
// What re5dx9.exe imports from wmvcore.dll (build 11465250): without it the game
// cannot run, with the mod or without it.
constexpr const char* const kGameImports[] = {"WMCreateSyncReader"};

// In every build of the mod: its log's first line, its message boxes' title (and
// what `make install` looks for in a file).
constexpr char kModName[] = "RE5CabbyCodes";

char g_failure[1024] = "";

// The module this code is in: the mod's DLL.
HMODULE self() {
  HMODULE m = nullptr;
  GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                     reinterpret_cast<LPCSTR>(&self), &m);
  return m;
}

bool exists(const char* path) { return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES; }

// "C:\...\d3d9.dll+0x1A2B" for a function's address, for the log.
void describe(void* fn, char* out, size_t n) {
  HMODULE m = nullptr;
  char path[MAX_PATH] = "?";
  if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                         reinterpret_cast<LPCSTR>(fn), &m) &&
      GetModuleFileNameA(m, path, MAX_PATH))
    std::snprintf(out, n, "%s+0x%X", path,
                  static_cast<unsigned>(reinterpret_cast<uintptr_t>(fn) - reinterpret_cast<uintptr_t>(m)));
  else
    std::snprintf(out, n, "%p", fn);
}

// ReShade's d3d9.dll names itself: its ReShadeVersion export points at its version's text ("6.8.0"). Empty for any
// other DLL.
void reshade_version(void* fn, char* out, size_t n) {
  out[0] = '\0';
  HMODULE m = nullptr;
  if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          reinterpret_cast<LPCSTR>(fn), &m) ||
      !m)
    return;
  const auto* named = reinterpret_cast<const char* const*>(GetProcAddress(m, "ReShadeVersion"));
  if (!named || !mem::readable(named, sizeof(*named)) || !*named) return;
  size_t i = 0;
  for (const char* c = *named; i + 1 < n && mem::readable(c, 1) && *c; ++c) out[i++] = *c;
  out[i] = '\0';
}

}  // namespace

const char* failure() { return g_failure; }

bool file_is_mod(const char* path) {
  HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                         OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (f == INVALID_HANDLE_VALUE) return false;
  bool found = false;
  LARGE_INTEGER size{};
  if (GetFileSizeEx(f, &size) && size.QuadPart > 0 && size.QuadPart < (256LL << 20)) {
    if (HANDLE map = CreateFileMappingA(f, nullptr, PAGE_READONLY, 0, 0, nullptr)) {
      if (const auto* p = static_cast<const char*>(MapViewOfFile(map, FILE_MAP_READ, 0, 0, 0))) {
        const char* const end = p + static_cast<size_t>(size.QuadPart);
        const size_t k = sizeof(kModName) - 1;
        for (const char* at = p; !found && end - at >= static_cast<ptrdiff_t>(k); ++at) {
          at = static_cast<const char*>(std::memchr(at, kModName[0], static_cast<size_t>(end - at)));
          if (!at || end - at < static_cast<ptrdiff_t>(k)) break;
          found = !std::memcmp(at, kModName, k);
        }
        UnmapViewOfFile(p);
      }
      CloseHandle(map);
    }
  }
  CloseHandle(f);
  return found;
}

Folder check_folder(const char* dir, char* message, size_t size) {
  if (size) message[0] = '\0';
  char d3d9[MAX_PATH], d3d9_orig[MAX_PATH], wmv_orig[MAX_PATH];
  std::snprintf(d3d9, sizeof(d3d9), "%sd3d9.dll", dir);
  std::snprintf(d3d9_orig, sizeof(d3d9_orig), "%sd3d9_orig.dll", dir);
  std::snprintf(wmv_orig, sizeof(wmv_orig), "%swmvcore_orig.dll", dir);

  // The exe imports d3d9.dll, so an earlier version there has been loaded with this one.
  if (GetModuleHandleA(d3d9) && file_is_mod(d3d9)) {
    std::snprintf(message, size,
                  "RE5CabbyCodes: an earlier version of this mod is still in the game's folder, as d3d9.dll. This "
                  "version is wmvcore.dll, and the two cannot run together: this time the earlier version runs as "
                  "before, and this one does nothing.\n\n"
                  "To use this version, delete d3d9.dll from the game's folder. If you had renamed another mod's "
                  "d3d9.dll (ReShade, say) to d3d9_orig.dll for the earlier version, rename it back to d3d9.dll: it "
                  "keeps its own name now.");
    return Folder::earlier_version;
  }

  char said[1024] = "";
  auto say = [&](const char* text) {
    const size_t at = std::strlen(said);
    std::snprintf(said + at, sizeof(said) - at, "%s%s", at ? "\n\n" : "", text);
  };
  if (exists(d3d9_orig) && !exists(d3d9)) {
    if (file_is_mod(d3d9_orig))
      say("d3d9_orig.dll in the game's folder is a copy of this mod (an earlier version, renamed). Nothing loads it: "
          "delete it.");
    else
      say("d3d9_orig.dll is in the game's folder: an earlier version of this mod had you rename another mod's "
          "d3d9.dll (ReShade, say) to that. This version is wmvcore.dll and leaves d3d9.dll to other mods, so nothing "
          "loads d3d9_orig.dll now.\n\nTo use that mod again, rename d3d9_orig.dll back to d3d9.dll (or delete it, "
          "if you no longer use it).");
  }
  if (exists(wmv_orig) && file_is_mod(wmv_orig))
    say("wmvcore_orig.dll in the game's folder is a copy of this mod (renamed), not another mod's wmvcore.dll, so the "
        "mod passes it over. Delete it.");
  if (!said[0]) return Folder::fine;
  std::snprintf(message, size, "RE5CabbyCodes: %s\n\nThe mod works as usual meanwhile.", said);
  return Folder::notice;
}

bool load_original(const char* dir) {
  g_failure[0] = '\0';

  // Another wmvcore.dll the player had in the folder, renamed: it stays in front
  // of the system's, as it was before the mod came. A copy of the mod under that
  // name is not one (check_folder says so to the player).
  char path[MAX_PATH] = {};
  std::snprintf(path, sizeof(path), "%swmvcore_orig.dll", dir);
  const bool chained = exists(path) && !file_is_mod(path);
  if (!chained) {
    char sys[MAX_PATH] = {};
    const UINT n = GetSystemDirectoryA(sys, MAX_PATH);
    if (!n || n >= MAX_PATH) {
      logf("FATAL: GetSystemDirectory failed (GetLastError=%lu)", GetLastError());
      std::snprintf(g_failure, sizeof(g_failure),
                    "RE5CabbyCodes: Windows did not say where its system folder is, so the mod cannot find the "
                    "real wmvcore.dll to pass the game's calls on to.\n\nTo play without the mod, delete the mod's "
                    "wmvcore.dll from the game's folder.");
      return false;
    }
    std::snprintf(path, sizeof(path), "%s\\wmvcore.dll", sys);
  }
  HMODULE orig = LoadLibraryA(path);
  if (!orig || orig == self()) {
    const DWORD error = orig ? 0 : GetLastError();
    logf("FATAL: could not load the real wmvcore.dll from %s (%s)", path,
         orig ? "it is the mod itself" : "LoadLibrary failed");
    if (chained)
      std::snprintf(g_failure, sizeof(g_failure),
                    "RE5CabbyCodes: wmvcore_orig.dll could not be loaded%s.\n\n"
                    "The mod passes the game's calls into wmvcore.dll on to wmvcore_orig.dll when there is one beside "
                    "it - another mod's wmvcore.dll you had in the game's folder, renamed. %s\n\n"
                    "To fix it: delete wmvcore_orig.dll (or put a working copy of that mod's wmvcore.dll back under "
                    "that name).",
                    orig ? " - it is a copy of the mod itself" : "", orig ? "" : "Windows could not load it.");
    else
      std::snprintf(g_failure, sizeof(g_failure),
                    "RE5CabbyCodes: Windows' own wmvcore.dll could not be loaded (%s, error %lu).\n\n"
                    "The game plays its movies with it and cannot run without it - with the mod or without it. On an "
                    "\"N\" edition of Windows it comes with the Media Feature Pack.",
                    path, error);
    return false;
  }
  // Pin it: nothing may drop the last reference while the game still uses it.
  HMODULE pinned = nullptr;
  GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                     reinterpret_cast<LPCSTR>(orig), &pinned);

  for (const char* name : kGameImports) {
    if (GetProcAddress(orig, name)) continue;
    logf("FATAL: %s has no %s, which the game imports", path, name);
    std::snprintf(g_failure, sizeof(g_failure),
                  "RE5CabbyCodes: %s has no %s, which the game needs.\n\n%s", path, name,
                  chained ? "It is not a working wmvcore.dll. To fix it: delete wmvcore_orig.dll."
                          : "This wmvcore.dll cannot run the game, with the mod or without it.");
    return false;
  }

  int n_missing = 0;
  char listed[200] = "";  // the first few missing, for the log
  for (int i = 0; i < PROXY_EXPORT_COUNT; ++i) {
    void* fn = reinterpret_cast<void*>(GetProcAddress(orig, kNames[i]));
    if (!fn) {
      fn = kMissing[i];
      if (++n_missing <= 4) {
        const size_t at = std::strlen(listed);
        std::snprintf(listed + at, sizeof(listed) - at, "%s%s", at ? ", " : "", kNames[i]);
      }
    }
    g_proxy_orig[i] = fn;
  }
  char real_path[MAX_PATH] = "?";
  GetModuleFileNameA(orig, real_path, MAX_PATH);
  logf("proxy: forwarding wmvcore.dll to %s%s (%d of %d functions there%s%s%s)", real_path,
       chained ? " - another wmvcore.dll the player had, renamed wmvcore_orig.dll" : "", PROXY_EXPORT_COUNT - n_missing,
       PROXY_EXPORT_COUNT, n_missing ? "; missing, answering E_NOTIMPL: " : "", listed, n_missing > 4 ? ", ..." : "");
  return true;
}

void* d3d9_create9(const char* dir, void* resolved) {
  char path[MAX_PATH] = {};
  std::snprintf(path, sizeof(path), "%sd3d9.dll", dir);
  void* fn = nullptr;
  const char* whose = "";
  // Another mod's d3d9.dll beside the exe, which the loader loaded for the exe's
  // own import of d3d9.dll: it goes in front of the system's, as it would
  // without the mod. (Enigma resolves the game's imports against the system's
  // d3d9.dll whatever is in the folder - every log so far: "resolved through
  // LdrGetProcedureAddress (from C:\windows\system32\d3d9.dll)".)
  if (HMODULE folder = GetModuleHandleA(path)) {
    if (file_is_mod(path))
      logf("proxy: %s is an earlier version of the mod - passed over", path);
    else if ((fn = reinterpret_cast<void*>(GetProcAddress(folder, "Direct3DCreate9"))))
      whose = " - another mod's d3d9.dll in the game's folder, in front of the system's";
    else
      logf("proxy: %s has no Direct3DCreate9 - passed over", path);
  }
  if (!fn && resolved) {
    fn = resolved;
    whose = " - the one Enigma's loader resolved for the game";
  }
  if (!fn) {
    // The loader hook hands the game the mod's Direct3DCreate9 only as it
    // resolves the real one, so this is for safety's sake: the system's.
    char sys[MAX_PATH] = {};
    const UINT n = GetSystemDirectoryA(sys, MAX_PATH);
    if (n && n < MAX_PATH) {
      std::snprintf(path, sizeof(path), "%s\\d3d9.dll", sys);
      if (HMODULE m = LoadLibraryA(path)) fn = reinterpret_cast<void*>(GetProcAddress(m, "Direct3DCreate9"));
      whose = " - the system's, loaded by the mod";
    }
  }
  if (!fn) {
    logf("ERROR: proxy: no Direct3DCreate9 to pass the game's call on to - the game gets no Direct3D");
    return nullptr;
  }
  char where[MAX_PATH + 32], version[40];
  describe(fn, where, sizeof(where));
  reshade_version(fn, version, sizeof(version));
  logf("proxy: the game's Direct3DCreate9 goes on to %s%s%s%s", where, whose, version[0] ? ": ReShade " : "", version);
  return fn;
}

}  // namespace re5cc::proxy
