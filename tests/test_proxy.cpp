// Offline test of the DLL the mod ships as (src/proxy.cpp, built in, and the built build/wmvcore.dll): since
// 2026-12-02 it is wmvcore.dll, not d3d9.dll, so ReShade and the other graphics mods keep d3d9.dll beside it. The
// made-up DLL (FAKE below) stands for another mod's wmvcore.dll or d3d9.dll, and with the mod's name added to it, for
// an earlier version of the mod. Build (the mod's own flags), after `make`:
//
//   i686-w64-mingw32-g++ -std=c++20 -O2 -Wall -Wextra -Wno-cast-function-type -DWIN32_LEAN_AND_MEAN -DNOMINMAX
//       -Isrc -static tests/test_proxy.cpp -o tests/build/test_proxy.exe
//   i686-w64-mingw32-g++ -std=c++20 -O2 -DWIN32_LEAN_AND_MEAN -DNOMINMAX -DFAKE -shared -static -Wl,--kill-at
//       tests/test_proxy.cpp -o tests/build/proxy_fake.dll
//   WINEDLLOVERRIDES="d3d9,wmvcore=n,b" wine tests/build/test_proxy.exe [another build of wmvcore.dll]
//
// The overrides make any Wine load a d3d9.dll or wmvcore.dll from a folder as the file it is. wine-staging 11.21 does
// so by itself for one with no version resource (these have none); Proton's Wine keeps its own d3d9.dll unless told
// (Proton tells it, for DXVK), and its wmvcore.dll gives way by itself (--prefer-native: the game's case).
//
// - build/wmvcore.dll exports exactly Windows' 21 functions of wmvcore.dll, no Direct3DCreate9, and each export is
//   a jmp through its own slot of one table, in proxy_exports.inc's order;
// - with another mod's wmvcore.dll beside it (wmvcore_orig.dll) every call goes on to it with its arguments and
//   answer, the stack as the caller left it; a function it lacks answers E_NOTIMPL and takes its arguments off;
//   one without WMCreateSyncReader (the game's import) is refused, with what to do; a copy of the mod under that name
//   is passed over for the system's (Wine's: 20 of the 21);
// - the game's Direct3DCreate9 goes on to another mod's d3d9.dll in the folder when one is loaded, else to the one
//   Enigma resolved, else to the system's; never to an earlier version of the mod, nor to a d3d9.dll that is only
//   a file there; the log names it by its file (and ReShade by its version - a DLL without ReShade's export is not
//   taken for it);
// - the folder: an earlier version loaded as d3d9.dll (it runs, this one does nothing, the player told to delete
//   it); d3d9_orig.dll alone (rename it back); a copy of the mod as d3d9_orig.dll or wmvcore_orig.dll (delete it);
//   d3d9_orig.dll beside a d3d9.dll and an empty folder are left alone.

#ifdef FAKE

// Another mod's DLL: three functions of wmvcore.dll's, and a Direct3DCreate9 that counts its calls and passes them
// on to the system's d3d9.dll, as ReShade's does.
#include <windows.h>

extern "C" {
__declspec(dllexport) volatile DWORD g_seen[4] = {};
__declspec(dllexport) volatile LONG g_d3d9_calls = 0;
__declspec(dllexport) HRESULT WINAPI WMCreateSyncReader(void* cert, DWORD rights, void** reader) {
  g_seen[0] = reinterpret_cast<DWORD>(cert);
  g_seen[1] = rights;
  g_seen[2] = reinterpret_cast<DWORD>(reader);
  if (reader) *reader = reinterpret_cast<void*>(0x5EAD);
  return 0x00CAFE11;
}
__declspec(dllexport) HRESULT WINAPI WMCreateReader(void* cert, DWORD rights, void** reader) {
  g_seen[3] = rights + reinterpret_cast<DWORD>(cert) + reinterpret_cast<DWORD>(reader);
  return 0x00CAFE09;
}
__declspec(dllexport) HRESULT WINAPI WMIsContentProtected(const wchar_t* file, BOOL* is) {
  if (is) *is = file ? TRUE : FALSE;
  return 0x00CAFE19;
}
__declspec(dllexport) void* WINAPI Direct3DCreate9(UINT sdk) {
  InterlockedIncrement(&g_d3d9_calls);
  char path[MAX_PATH] = {};
  GetSystemDirectoryA(path, MAX_PATH);
  lstrcatA(path, "\\d3d9.dll");
  HMODULE real = LoadLibraryA(path);
  auto create = real ? reinterpret_cast<void*(WINAPI*)(UINT)>(GetProcAddress(real, "Direct3DCreate9")) : nullptr;
  return create ? create(sdk) : nullptr;
}
}

BOOL WINAPI DllMain(HINSTANCE, DWORD, LPVOID) { return TRUE; }

#else

#include "../src/proxy.cpp"

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace re5cc {
std::vector<std::string> g_log;
void logf(const char* fmt, ...) {
  char line[2048];
  va_list ap;
  va_start(ap, fmt);
  std::vsnprintf(line, sizeof(line), fmt, ap);
  va_end(ap);
  g_log.emplace_back(line);
}
}  // namespace re5cc

extern "C" {
#define DECL(i, name, args) void wmvcore_##i();
PROXY_EXPORTS(DECL)
#undef DECL
}

namespace {

int g_fail = 0;
void check(bool ok, const char* what) {
  std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
  if (!ok) ++g_fail;
}

struct Export {
  int index;
  const char* name;
  int args;
};
constexpr Export kExports[] = {
#define ROW(i, name, args) {i, name, args},
    PROXY_EXPORTS(ROW)
#undef ROW
};
// Windows' wmvcore.dll, from the Windows SDK's import library (not from proxy_exports.inc).
constexpr const char* const kWindows[] = {
    "DllRegisterServer",          "WMCheckURLExtension",       "WMCheckURLScheme",
    "WMCreateBackupRestorer",     "WMCreateBackupRestorerPrivate",
    "WMCreateEditor",             "WMCreateIndexer",           "WMCreateLicenseRevocationAgentPrivate",
    "WMCreateProfileManager",     "WMCreateReader",            "WMCreateReaderPriv",
    "WMCreateSyncReader",         "WMCreateSyncReaderPriv",    "WMCreateWriter",
    "WMCreateWriterFileSink",     "WMCreateWriterNetworkSink", "WMCreateWriterPriv",
    "WMCreateWriterPushSink",     "WMIsAvailableOffline",      "WMIsContentProtected",
    "WMValidateData"};
void* const kThunks[] = {
#define T(i, name, args) reinterpret_cast<void*>(&wmvcore_##i),
    PROXY_EXPORTS(T)
#undef T
};

// Calls a __stdcall function with `n` dword arguments and says how many bytes it left on the stack (0: it took its
// arguments off, as __stdcall does).
extern "C" int __cdecl call_stdcall(void* fn, int n, const uint32_t* args, uint32_t* eax);
asm(".text\n"
    ".globl _call_stdcall\n"
    "_call_stdcall:\n"
    "\tpushl %ebp\n"
    "\tmovl %esp, %ebp\n"
    "\tpushl %ebx\n"
    "\tpushl %esi\n"
    "\tpushl %edi\n"
    "\tmovl 12(%ebp), %ecx\n"
    "\tmovl 16(%ebp), %esi\n"
    "\tmovl %esp, %ebx\n"
    "1:\n"
    "\ttestl %ecx, %ecx\n"
    "\tjz 2f\n"
    "\tdecl %ecx\n"
    "\tpushl (%esi,%ecx,4)\n"
    "\tjmp 1b\n"
    "2:\n"
    "\tcall *8(%ebp)\n"
    "\tmovl 20(%ebp), %edx\n"
    "\tmovl %eax, (%edx)\n"
    "\tmovl %ebx, %eax\n"
    "\tsubl %esp, %eax\n"
    "\tmovl %ebx, %esp\n"
    "\tpopl %edi\n"
    "\tpopl %esi\n"
    "\tpopl %ebx\n"
    "\tpopl %ebp\n"
    "\tret\n");

std::string g_here;  // this program's folder, with its separator

bool logged(const char* part) {
  for (const auto& l : re5cc::g_log)
    if (l.find(part) != std::string::npos) return true;
  return false;
}
const char* last_log() { return re5cc::g_log.empty() ? "" : re5cc::g_log.back().c_str(); }

// A fresh scenario folder under tests/build/proxy/, with a trailing separator.
std::string folder(const char* name) {
  const std::string root = g_here + "proxy\\";
  CreateDirectoryA(root.c_str(), nullptr);
  const std::string d = root + name + "\\";
  CreateDirectoryA(d.c_str(), nullptr);
  for (const char* f : {"d3d9.dll", "d3d9_orig.dll", "wmvcore_orig.dll"}) DeleteFileA((d + f).c_str());
  return d;
}

bool put(const std::string& to, bool as_mod = false, bool without_sync_reader = false) {
  const std::string fake = g_here + "proxy_fake.dll";
  HANDLE f = CreateFileA(fake.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
  if (f == INVALID_HANDLE_VALUE) return false;
  std::vector<char> bytes(GetFileSize(f, nullptr));
  DWORD got = 0;
  ReadFile(f, bytes.data(), static_cast<DWORD>(bytes.size()), &got, nullptr);
  CloseHandle(f);
  if (got != bytes.size()) return false;
  if (without_sync_reader) {  // the export's name changed by one letter (still in order)
    const std::string from = "WMCreateSyncReader";
    for (size_t i = 0; i + from.size() <= bytes.size(); ++i)
      if (!std::memcmp(bytes.data() + i, from.data(), from.size())) bytes[i + from.size() - 1] = 'X';
  }
  if (as_mod) {  // after the image, where the loader never looks: what an earlier version holds
    static const char kName[] = "\0RE5CabbyCodes 1.0.2 loaded (d3d9.dll proxy)";
    bytes.insert(bytes.end(), kName, kName + sizeof(kName));
  }
  HANDLE o = CreateFileA(to.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
  if (o == INVALID_HANDLE_VALUE) return false;
  DWORD wrote = 0;
  WriteFile(o, bytes.data(), static_cast<DWORD>(bytes.size()), &wrote, nullptr);
  CloseHandle(o);
  return wrote == bytes.size();
}

std::string g_built;  // the DLL under test: build/wmvcore.dll, or the path given

void test_built_dll() {
  const std::string& path = g_built;
  check(GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES, "build/wmvcore.dll is there (run make first)");
  HMODULE m = LoadLibraryExA(path.c_str(), nullptr, DONT_RESOLVE_DLL_REFERENCES);
  check(m != nullptr, "build/wmvcore.dll maps (its DllMain not run)");
  if (!m) return;
  const auto base = reinterpret_cast<const uint8_t*>(m);
  const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(m);
  const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
  const auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
  const auto* exp = reinterpret_cast<const IMAGE_EXPORT_DIRECTORY*>(base + dir.VirtualAddress);
  const auto* names = reinterpret_cast<const DWORD*>(base + exp->AddressOfNames);
  check(dir.VirtualAddress && !_stricmp(reinterpret_cast<const char*>(base + exp->Name), "wmvcore.dll"),
        "it is the mod's file, its export table named wmvcore.dll (not Wine's own: WINEDLLOVERRIDES set?)");
  bool same = exp->NumberOfNames == std::size(kWindows);
  for (DWORD i = 0; same && i < exp->NumberOfNames; ++i) {
    bool known = false;
    for (const char* w : kWindows) known = known || !std::strcmp(w, reinterpret_cast<const char*>(base + names[i]));
    same = known;
  }
  check(same, "its exports are Windows' wmvcore.dll's 21, by name");
  check(!GetProcAddress(m, "Direct3DCreate9"), "no Direct3DCreate9 among them (the game gets the mod's by the hook)");
  // Each export: FF 25 <slot>, the slot table[index] of one table.
  uintptr_t table = 0;
  bool thunks = true;
  for (const Export& e : kExports) {
    const auto* code = reinterpret_cast<const uint8_t*>(GetProcAddress(m, e.name));
    if (!code || code[0] != 0xFF || code[1] != 0x25) {
      thunks = false;
      std::printf("      %s is not a jmp through a slot\n", e.name);
      continue;
    }
    uint32_t slot;
    std::memcpy(&slot, code + 2, 4);
    if (!table) table = slot - e.index * 4;
    if (slot != table + e.index * 4) {
      thunks = false;
      std::printf("      %s jumps through slot %d, not its own %d\n", e.name, static_cast<int>((slot - table) / 4),
                  e.index);
    }
  }
  check(thunks && table, "each export is a jmp through its own slot of one table, in proxy_exports.inc's order");
  check(re5cc::proxy::file_is_mod(path.c_str()), "file_is_mod: the build is the mod");
  FreeLibrary(m);
}

void test_forwarding() {
  using namespace re5cc;
  const std::string s1 = folder("orig");
  check(put(s1 + "wmvcore_orig.dll"), "another mod's wmvcore.dll put beside the mod as wmvcore_orig.dll");
  check(!proxy::file_is_mod((s1 + "wmvcore_orig.dll").c_str()), "file_is_mod: another mod's is not the mod");
  check(proxy::load_original(s1.c_str()), "load_original takes it");
  check(logged("forwarding wmvcore.dll to") && logged("orig\\wmvcore_orig.dll - another wmvcore.dll the player had, "
                                                     "renamed wmvcore_orig.dll (3 of 21 functions there; missing, "
                                                     "answering E_NOTIMPL: DllRegisterServer, WMCheckURLExtension"),
        "the log says where the calls go, and what that one lacks");
  HMODULE fake = GetModuleHandleA((s1 + "wmvcore_orig.dll").c_str());
  auto* seen = fake ? reinterpret_cast<volatile DWORD*>(GetProcAddress(fake, "g_seen")) : nullptr;
  check(seen != nullptr, "it is loaded, and kept");
  if (!seen) return;

  void* out = nullptr;
  uint32_t args[3] = {0x11111111u, 0x22u, static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&out))};
  uint32_t eax = 0;
  int left = call_stdcall(reinterpret_cast<void*>(&wmvcore_11), 3, args, &eax);
  check(eax == 0x00CAFE11 && left == 0, "WMCreateSyncReader (the game's): its answer back, the stack as it was");
  check(seen[0] == 0x11111111u && seen[1] == 0x22u && seen[2] == args[2] &&
            out == reinterpret_cast<void*>(0x5EAD),
        "... with the caller's three arguments, and what it writes back");

  int wrong = 0;
  uint32_t scratch = 0;  // where the fake's WMCreateSyncReader and WMIsContentProtected write
  const auto at = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&scratch));
  for (const Export& e : kExports) {
    uint32_t a[3] = {0, at, at};
    eax = 0xFFFFFFFFu;
    left = call_stdcall(kThunks[e.index], e.args / 4, a, &eax);
    const bool own = e.index == 9 || e.index == 11 || e.index == 19;  // the fake's three
    const uint32_t want = own ? 0x00CAFE00u + static_cast<uint32_t>(e.index / 10 * 16 + e.index % 10) : 0x80004001u;
    if (left != 0 || eax != want) {
      ++wrong;
      std::printf("      %s: answered %08X (wanted %08X), %d bytes left on the stack\n", e.name,
                  static_cast<unsigned>(eax), static_cast<unsigned>(want), left);
    }
  }
  check(!wrong, "every export through the thunks: the 3 it has answer as it does, the 18 it lacks E_NOTIMPL, "
                "each taking its own arguments off the stack");

  const std::string s2 = folder("orig_bad");
  check(put(s2 + "wmvcore_orig.dll", false, true), "one without WMCreateSyncReader as wmvcore_orig.dll");
  check(!proxy::load_original(s2.c_str()), "load_original refuses it");
  check(std::strstr(proxy::failure(), "has no WMCreateSyncReader, which the game needs") &&
            std::strstr(proxy::failure(), "delete wmvcore_orig.dll"),
        "... and the box says so, and what to do");

  const std::string s3 = folder("orig_mod");
  check(put(s3 + "wmvcore_orig.dll", true), "a copy of the mod as wmvcore_orig.dll");
  re5cc::g_log.clear();
  check(proxy::load_original(s3.c_str()), "load_original passes it over");
  char sys[MAX_PATH] = {};
  GetSystemDirectoryA(sys, MAX_PATH);
  const std::string sys_wmv = std::string(sys) + "\\wmvcore.dll";
  HMODULE system = GetModuleHandleA(sys_wmv.c_str());
  check(system && !GetModuleHandleA((s3 + "wmvcore_orig.dll").c_str()),
        "... for the system's wmvcore.dll (by its full path), the copy never loaded");
  check(system && g_proxy_orig[11] == reinterpret_cast<void*>(GetProcAddress(system, "WMCreateSyncReader")),
        "... the game's WMCreateSyncReader going to the system's");
  check(logged("(20 of 21 functions there; missing, answering E_NOTIMPL: WMCreateLicenseRevocationAgentPrivate)"),
        "... Wine's: 20 of the 21, the one it lacks named in the log");
  check(g_proxy_orig[7] == reinterpret_cast<void*>(&wmvcore_missing_7), "... and answered by the stub");
  char says[1024];
  check(proxy::check_folder(s3.c_str(), says, sizeof(says)) == proxy::Folder::notice &&
            std::strstr(says, "wmvcore_orig.dll in the game's folder is a copy of this mod") &&
            std::strstr(says, "Delete it."),
        "check_folder: a copy of the mod as wmvcore_orig.dll - the player told to delete it");
}

void test_d3d9() {
  using namespace re5cc;
  void* const resolved = reinterpret_cast<void*>(0x7986EA60);  // what Enigma gave the game in the first test

  const std::string d1 = folder("none");
  re5cc::g_log.clear();
  check(proxy::d3d9_create9(d1.c_str(), resolved) == resolved, "no d3d9.dll in the folder: the one Enigma resolved");
  check(std::strstr(last_log(), "- the one Enigma's loader resolved for the game"), "... said in the log");

  const std::string d2 = folder("other");
  check(put(d2 + "d3d9.dll"), "another mod's d3d9.dll (ReShade, say) in the folder");
  re5cc::g_log.clear();
  check(proxy::d3d9_create9(d2.c_str(), resolved) == resolved, "... only a file (not loaded): the one Enigma resolved");
  HMODULE other = LoadLibraryA((d2 + "d3d9.dll").c_str());
  check(other != nullptr, "... loaded, as the exe's import of d3d9.dll loads it");
  void* const mine = other ? reinterpret_cast<void*>(GetProcAddress(other, "Direct3DCreate9")) : nullptr;
  void* got = proxy::d3d9_create9(d2.c_str(), resolved);
  check(got && got == mine, "... loaded: its Direct3DCreate9, in front of the one Enigma resolved");
  auto* calls = other ? reinterpret_cast<volatile LONG*>(GetProcAddress(other, "g_d3d9_calls")) : nullptr;
  if (got && got == mine && calls) reinterpret_cast<void*(WINAPI*)(UINT)>(got)(32);
  check(calls && *calls == 1, "... and calling it reaches that mod");
  check(std::strstr(last_log(), "other\\d3d9.dll+0x") &&
            std::strstr(last_log(), "another mod's d3d9.dll in the game's folder, in front of the system's"),
        "... said in the log, by its file");
  check(!std::strstr(last_log(), "ReShade"),
        "... not named as ReShade (it has no ReShadeVersion export; test_boot's stand-in has, and is named)");

  const std::string d3 = folder("earlier");
  check(put(d3 + "d3d9.dll", true), "an earlier version of the mod as d3d9.dll");
  HMODULE earlier = LoadLibraryA((d3 + "d3d9.dll").c_str());
  check(earlier && earlier != other, "... loaded (a module of its own)");
  re5cc::g_log.clear();
  check(proxy::d3d9_create9(d3.c_str(), resolved) == resolved, "... never called on: the one Enigma resolved");
  check(logged("is an earlier version of the mod - passed over"), "... said in the log");
  char says[1024];
  check(proxy::check_folder(d3.c_str(), says, sizeof(says)) == proxy::Folder::earlier_version,
        "check_folder: an earlier version loaded as d3d9.dll - this one stands aside");
  check(std::strstr(says, "an earlier version of this mod is still in the game's folder, as d3d9.dll") &&
            std::strstr(says, "delete d3d9.dll") && std::strstr(says, "rename it back to d3d9.dll"),
        "... the box: delete d3d9.dll, and give a renamed d3d9_orig.dll its name back");

  const std::string d4 = folder("nothing_at_all");
  re5cc::g_log.clear();
  char sys[MAX_PATH] = {};
  GetSystemDirectoryA(sys, MAX_PATH);
  HMODULE system = LoadLibraryA((std::string(sys) + "\\d3d9.dll").c_str());
  void* sys_create = system ? reinterpret_cast<void*>(GetProcAddress(system, "Direct3DCreate9")) : nullptr;
  check(sys_create && proxy::d3d9_create9(d4.c_str(), nullptr) == sys_create,
        "none resolved (never so in the game): the system's d3d9.dll's");
  check(std::strstr(last_log(), "- the system's, loaded by the mod"), "... said in the log");
}

void test_folder() {
  using namespace re5cc;
  char says[1024];
  const std::string f1 = folder("empty");
  check(proxy::check_folder(f1.c_str(), says, sizeof(says)) == proxy::Folder::fine && !says[0],
        "check_folder: an empty folder - nothing said");

  const std::string f2 = folder("orig_left");
  put(f2 + "d3d9_orig.dll");
  check(proxy::check_folder(f2.c_str(), says, sizeof(says)) == proxy::Folder::notice &&
            std::strstr(says, "rename d3d9_orig.dll back to d3d9.dll") &&
            std::strstr(says, "The mod works as usual meanwhile."),
        "d3d9_orig.dll alone (an earlier version had ReShade renamed so): rename it back, the mod working");

  const std::string f3 = folder("orig_and_other");
  put(f3 + "d3d9_orig.dll");
  put(f3 + "d3d9.dll");
  check(proxy::check_folder(f3.c_str(), says, sizeof(says)) == proxy::Folder::fine,
        "d3d9_orig.dll beside another d3d9.dll (one mod chaining to another): left alone");

  const std::string f4 = folder("orig_is_mod");
  put(f4 + "d3d9_orig.dll", true);
  check(proxy::check_folder(f4.c_str(), says, sizeof(says)) == proxy::Folder::notice &&
            std::strstr(says, "d3d9_orig.dll in the game's folder is a copy of this mod") &&
            !std::strstr(says, "rename d3d9_orig.dll back"),
        "a copy of the mod as d3d9_orig.dll: delete it (never named back to d3d9.dll)");

  const std::string f5 = folder("earlier_not_loaded");
  put(f5 + "d3d9.dll", true);
  check(proxy::check_folder(f5.c_str(), says, sizeof(says)) == proxy::Folder::fine,
        "an earlier version that is only a file there (not loaded: Wine without an override) - nothing runs beside");
  check(!proxy::file_is_mod((f5 + "missing.dll").c_str()), "file_is_mod: no file is not the mod");
}

}  // namespace

int main(int argc, char** argv) {
  char me[MAX_PATH] = {};
  GetModuleFileNameA(nullptr, me, MAX_PATH);
  g_here = me;
  g_here.resize(g_here.find_last_of('\\') + 1);
  g_built = argc > 1 ? argv[1] : g_here + "..\\..\\build\\wmvcore.dll";

  test_built_dll();
  test_forwarding();
  test_d3d9();
  test_folder();
  std::printf("%s (%d failed)\n", g_fail ? "FAILED" : "all passed", g_fail);
  return g_fail ? 1 : 0;
}

#endif
