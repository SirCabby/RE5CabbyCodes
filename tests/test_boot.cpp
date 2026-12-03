// Offline smoke test of the mod's DLL as the game loads it (build/wmvcore.dll, the real one): a stand-in for
// re5dx9.exe - importing wmvcore.dll (WMCreateSyncReader, as the game does), d3d9.dll and kernel32's GetProcAddress -
// is run under Wine beside a copy of the mod as wmvcore.dll and another mod's d3d9.dll (tests/fake_d3d9.cpp: what
// ReShade's does to the IDirect3D9, over a made-up Direct3D 9), so the mod's DllMain runs as the program loads,
// before this program's own code, as it does in the game. This program then does what Enigma's loader does for the
// game: it asks its own GetProcAddress import for ntdll's LdrGetProcedureAddress, resolves Direct3DCreate9 with that
// against the system's d3d9.dll, and calls what it got. Build, then run in an empty scratch dir - twice: as under
// Wine (the classes' vtables hooked), and with RE5CC_ADOPT=1, the way the mod takes on Windows (the game's D3D9
// objects given vtables of their own, adopt.cpp):
//
//   i686-w64-mingw32-g++ -std=c++20 -O1 -shared -static -Wl,--kill-at tests/fake_d3d9.cpp -o tests/build/fake_d3d9.dll
//   i686-w64-mingw32-g++ -std=c++20 -O1 -DWIN32_LEAN_AND_MEAN -DNOMINMAX -static tests/test_boot.cpp build/wmvcore.dll
//       -ld3d9 -o tests/build/test_boot.exe
//   cp tests/build/test_boot.exe build/wmvcore.dll <scratch>/; cp tests/build/fake_d3d9.dll <scratch>/d3d9.dll
//   cd <scratch> && WINEDLLOVERRIDES="d3d9,wmvcore=n,b" wine test_boot.exe
//   cd <scratch> && WINEDLLOVERRIDES="d3d9,wmvcore=n,b" RE5CC_ADOPT=1 wine test_boot.exe
//
// - the mod's DllMain ran first: this program's GetProcAddress import slot points into the mod (the loader hook);
// - asked for LdrGetProcedureAddress, the mod hands over its own, and Direct3DCreate9 resolved through that against
//   the system's d3d9.dll is the mod's (the game's way in: boot.cpp);
// - that Direct3DCreate9 goes on to the d3d9.dll in the folder - another mod's, standing in for ReShade, which the
//   log names (its file, ReShade's version); the mod's boot runs at it (its log says this program is not the game:
//   no discovery);
// - CreateDevice (for a window of the game's class, "MTFramework") goes through the mod's hook, then ReShade's, which
//   finds its original by the object's vtable - RE6CabbyCodes' players' crash (2026-12-03, in this same code): with
//   the IDirect3D9 on the mod's copy it found none and called address 0. Twice, the mod's hook in place after each;
//   the device's and its implicit swap chain's Presents through the mod's hooks reach their own;
// - the log (no crash in it) and the ini are written beside the DLL.
#include <windows.h>
#include <d3d9.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

// The game's import of wmvcore.dll (only its address is taken: the DLL loads as the game's does).
extern "C" void __cdecl WMCreateSyncReader();

namespace {
int g_fail = 0;
void check(bool ok, const char* what) {
  std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
  if (!ok) ++g_fail;
}

// Which module an address lies in.
std::string owner(const void* p) {
  HMODULE m = nullptr;
  if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          static_cast<LPCSTR>(p), &m) || !m)
    return "?";
  char path[MAX_PATH] = "?";
  GetModuleFileNameA(m, path, MAX_PATH);
  const char* leaf = std::strrchr(path, '\\');
  return leaf ? leaf + 1 : path;
}

// This program's import slot for dll!name: what it holds now.
void* slot(const char* dll, const char* name) {
  const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleA(nullptr));
  const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
  const IMAGE_DATA_DIRECTORY& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
  for (auto* imp = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress); imp->Name; ++imp) {
    if (_stricmp(reinterpret_cast<const char*>(base + imp->Name), dll)) continue;
    auto* names = reinterpret_cast<const IMAGE_THUNK_DATA*>(base + imp->OriginalFirstThunk);
    auto* slots = reinterpret_cast<IMAGE_THUNK_DATA*>(base + imp->FirstThunk);
    for (; names->u1.AddressOfData; ++names, ++slots)
      if (!IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal) &&
          !std::strcmp(reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData)->Name, name))
        return reinterpret_cast<void*>(slots->u1.Function);
  }
  return nullptr;
}

std::string read_file(const char* path) {
  std::string s;
  if (FILE* f = std::fopen(path, "rb")) {
    char buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) s.append(buf, n);
    std::fclose(f);
  }
  return s;
}

// A count the stand-in d3d9.dll keeps in this process's environment (0: none).
long env_count(const char* name) {
  char text[16] = {};
  return GetEnvironmentVariableA(name, text, sizeof(text)) ? std::strtol(text, nullptr, 10) : 0;
}

// The game's window, as the mod knows it: one of this process's of the class re5dx9.exe registers, "MTFramework".
// Message-only (no display needed).
HWND game_window() {
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = DefWindowProcW;
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.lpszClassName = L"MTFramework";
  RegisterClassExW(&wc);
  return CreateWindowExW(0, wc.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, wc.hInstance, nullptr);
}

// ntdll's LdrGetProcedureAddress, as Enigma's loader calls it.
struct AnsiString {
  USHORT length, maximum;
  const char* buffer;
};
using LdrGetProcFn = LONG(WINAPI*)(HMODULE, const AnsiString*, ULONG, void**);
using Create9Fn = IDirect3D9*(WINAPI*)(UINT);
}  // namespace

int main() {
  // The imports the game has (each used, so the linker keeps it).
  void* volatile keep = reinterpret_cast<void*>(&WMCreateSyncReader);
  volatile bool never = false;
  if (never) Direct3DCreate9(D3D_SDK_VERSION);  // never called: the game's comes through Enigma's loader
  (void)keep;
  check(owner(slot("kernel32.dll", "GetProcAddress")) == "wmvcore.dll",
        "GetProcAddress's slot points into the mod (its loader hook, from DllMain)");

  // Enigma's loader: LdrGetProcedureAddress through the exe's GetProcAddress, then the game's imports through that,
  // against the system's d3d9.dll (the folder's is loaded too, by the exe's own import of d3d9.dll).
  const auto ldr = reinterpret_cast<LdrGetProcFn>(
      reinterpret_cast<void*>(GetProcAddress(GetModuleHandleA("ntdll.dll"), "LdrGetProcedureAddress")));
  check(ldr && owner(reinterpret_cast<void*>(ldr)) == "wmvcore.dll",
        "asked for LdrGetProcedureAddress, the mod hands over its own (it sees the game's imports resolved)");
  char sys[MAX_PATH] = {};
  GetSystemDirectoryA(sys, MAX_PATH);
  HMODULE system = LoadLibraryA((std::string(sys) + "\\d3d9.dll").c_str());
  char me[MAX_PATH] = {};
  GetModuleFileNameA(nullptr, me, MAX_PATH);
  std::string here = me;
  here.resize(here.find_last_of('\\') + 1);
  HMODULE folder = GetModuleHandleA((here + "d3d9.dll").c_str());
  check(system && folder && system != folder,
        "the system's d3d9.dll loaded, and the other mod's d3d9.dll in the folder (by this program's import)");
  void* create = nullptr;
  const AnsiString name{15, 16, "Direct3DCreate9"};
  const LONG status = ldr && system ? ldr(system, &name, 0, &create) : -1;
  check(status >= 0 && create && owner(create) == "wmvcore.dll",
        "Direct3DCreate9 resolved through it against the system's d3d9.dll: the mod's");

  // The game's Direct3DCreate9: the mod's boot, then on to the other mod's d3d9.dll in the folder, which hooks the
  // IDirect3D9's CreateDevice as ReShade's does (over a made-up Direct3D 9: no display needed).
  const bool adopting = GetEnvironmentVariableA("RE5CC_ADOPT", nullptr, 0) != 0;
  std::printf("-- the D3D9 path: %s\n",
              adopting ? "Windows' (RE5CC_ADOPT: the objects adopted)" : "Wine's (the classes' vtables hooked)");
  IDirect3D9* d3d = create ? reinterpret_cast<Create9Fn>(create)(D3D_SDK_VERSION) : nullptr;
  char marker[32] = {};
  GetEnvironmentVariableA("RE5CC_FAKE_D3D9", marker, sizeof(marker));
  check(!std::strcmp(marker, "called"), "Direct3DCreate9 reached the other mod's d3d9.dll (ReShade's place) through the mod");
  check(d3d != nullptr, "the IDirect3D9 came back (the other mod's, its CreateDevice hooked as ReShade hooks it)");

  // CreateDevice for the game's window: the mod's hook, then ReShade's, which looks up its original by the address
  // of slot 16 in the object's vtable of the moment - the mod's copy, before the fix: nothing found, address 0 called.
  const HWND hwnd = game_window();
  D3DPRESENT_PARAMETERS pp{};
  pp.BackBufferWidth = 1920;
  pp.BackBufferHeight = 1080;
  pp.BackBufferFormat = D3DFMT_X8R8G8B8;
  pp.BackBufferCount = 1;
  pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
  pp.hDeviceWindow = hwnd;
  pp.Windowed = TRUE;
  IDirect3DDevice9* device = nullptr;
  HRESULT hr = d3d && hwnd ? d3d->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, hwnd, 0x46, &pp, &device) : E_FAIL;
  check(SUCCEEDED(hr) && device, "CreateDevice through the mod and the other mod's hook made the device");
  check(env_count("RE5CC_FAKE_D3D9_CREATES") == 1 && env_count("RE5CC_FAKE_D3D9_FOUND") == 1,
        "ReShade's CreateDevice hook found its original by the object's vtable (RE6's crash: none, 0 called)");
  // After the call the IDirect3D9's CreateDevice is the mod's again: in its copy (adopted), or in the class's
  // vtable, which the mod's hook went into (Wine).
  void** vt = d3d ? *reinterpret_cast<void***>(d3d) : nullptr;
  check(vt && owner(vt[16]) == "wmvcore.dll", "after the call the IDirect3D9's CreateDevice is the mod's again");
  if (adopting)
    check(vt && owner(vt) != "d3d9.dll", "after the call the IDirect3D9 is back on the mod's copy of its vtable");
  else
    check(vt && owner(vt) == "d3d9.dll", "the IDirect3D9 kept the vtable it came with (Wine: the class's, hooked)");
  // A second device: through the mod and the other mod's hook again.
  IDirect3DDevice9* second = nullptr;
  hr = d3d && hwnd ? d3d->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, hwnd, 0x46, &pp, &second) : E_FAIL;
  check(SUCCEEDED(hr) && second && env_count("RE5CC_FAKE_D3D9_CREATES") == 2 && env_count("RE5CC_FAKE_D3D9_FOUND") == 2 &&
            env_count("RE5CC_FAKE_D3D9_DEVICES") == 2,
        "a second CreateDevice: through the mod and the other mod's hook again, which found its original again");
  // The latest device's Present, and its implicit swap chain's (GetSwapChain(0) - the mod's answer when adopted):
  // through the mod's hooks (no back buffer here: no panel drawn) to their own.
  if (second) second->Present(nullptr, nullptr, nullptr, nullptr);
  check(env_count("RE5CC_FAKE_D3D9_PRESENTS") == 1, "the device's Present went through the mod's hook to the device's own");
  IDirect3DSwapChain9* chain = nullptr;
  if (second && SUCCEEDED(second->GetSwapChain(0, &chain)) && chain) {
    chain->Present(nullptr, nullptr, nullptr, nullptr, 0);
    chain->Release();
  }
  check(env_count("RE5CC_FAKE_D3D9_CHAIN_PRESENTS") == 1,
        "the implicit swap chain's Present went through the mod's hook to the chain's own");
  if (second) second->Release();
  if (device) device->Release();
  if (d3d) d3d->Release();

  const std::string log = read_file((here + "RE5CabbyCodes.log").c_str());
  const std::string ini = read_file((here + "RE5CabbyCodes.ini").c_str());
  check(log.find("loaded (wmvcore.dll proxy)") != std::string::npos &&
            log.find("proxy: forwarding wmvcore.dll to") != std::string::npos,
        "the log: loaded, forwarding wmvcore.dll to the system's");
  check(log.find("boot: the exe's GetProcAddress import (Enigma's loader's) hooked") != std::string::npos &&
            log.find("boot: Enigma's loader asked for LdrGetProcedureAddress - handed it the mod's") != std::string::npos,
        "the log: the loader hook at DllMain, and LdrGetProcedureAddress handed over");
  check(log.find("boot: the game's Direct3DCreate9 resolved through LdrGetProcedureAddress (from ") != std::string::npos &&
            log.find("d3d9.dll) - it gets the mod's") != std::string::npos,
        "the log: the game's Direct3DCreate9 resolved through the mod's LdrGetProcedureAddress");
  check(log.find("not the Steam version the mod was made for") != std::string::npos,
        "the log: this program is not the game (no discovery)");
  check(log.find("proxy: the game's Direct3DCreate9 goes on to ") != std::string::npos &&
            log.find("\\d3d9.dll+0x") != std::string::npos &&
            log.find(" - another mod's d3d9.dll in the game's folder, in front of the system's: ReShade 6.8.0 (a "
                     "stand-in: tests/fake_d3d9.cpp)") != std::string::npos,
        "the log: Direct3DCreate9 on to the d3d9.dll in the folder - its file, ReShade's version");
  if (adopting) {
    check(log.find("overlay: Wine, RE5CC_ADOPT set - the game's D3D9 device and its swap chains get vtables of their "
                   "own") != std::string::npos &&
              log.find("dx9: the game called Direct3DCreate9") != std::string::npos &&
              log.find("adopted - a vtable of its own with CreateDevice") != std::string::npos,
          "the log: the Windows path - the IDirect3D9 adopted (a vtable of its own with CreateDevice)");
    check(log.find("dx9: the game's CreateDevice (thread") != std::string::npos &&
              log.find("goes on to d3d9.dll+0x") != std::string::npos &&
              log.find("the IDirect3D9 back on the vtable it came with (d3d9.dll+0x") != std::string::npos,
          "the log: CreateDevice went on to the other mod's hook, the IDirect3D9 back on its own vtable for the call");
    check(log.find("adopted - a vtable of its own with Present/CreateAdditionalSwapChain/GetSwapChain/EndScene/Reset") !=
                  std::string::npos &&
              log.find("dx9: implicit swap chain") != std::string::npos,
          "the log: the device and its implicit swap chain adopted");
  } else {
    check(log.find("overlay: Wine - the device and swap chain class vtables are hooked") != std::string::npos &&
              log.find("hooked IDirect3D9::CreateDevice") != std::string::npos,
          "the log: the Wine path - IDirect3D9's CreateDevice hooked in its class's vtable");
    check(log.find("dx9: the game's CreateDevice (thread") != std::string::npos &&
              log.find("goes on to d3d9.dll+0x") != std::string::npos &&
              log.find("back on the vtable it came with") == std::string::npos,
          "the log: CreateDevice went on to the other mod's hook (no object to put back: none adopted)");
    check(log.find("hooked Present/CreateAdditionalSwapChain/EndScene/Reset") != std::string::npos &&
              log.find("implicit swap chain") != std::string::npos,
          "the log: the device's and its swap chain's class vtables hooked");
  }
  check(log.find("dx9: first IDirect3DDevice9::Present") != std::string::npos &&
            log.find("dx9: first IDirect3DSwapChain9::Present") != std::string::npos,
        "the log: the first Presents of the device and of its swap chain came through the mod");
  check(log.find("CRASH") == std::string::npos, "the log: no crash");
  check(ini.find("ToggleKey = 0x76") != std::string::npos && ini.find("\nGodMode = 0") != std::string::npos,
        "the ini written with every switch");
  std::printf("%s (%d failed)\n", g_fail ? "FAILED" : "all passed", g_fail);
  std::fflush(stdout);
  return g_fail ? 1 : 0;
}
