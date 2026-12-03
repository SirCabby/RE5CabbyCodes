// Offline test of src/adopt.cpp (built in), the Windows path's private vtables:
// - How the mod knows the game's window: only a device made for the game's own window is adopted (given vtables of
//   its own, the path the Steam overlay needs), so the window check decides whether the panel draws on Windows at
//   all. Until 2026-11-05 it looked for RE4OG's class name, "RE4HDWnd", and matched no window of re5dx9.exe's, whose
//   class is "MTFramework" (every log's "overlay ready" line).
// - An adopted object put back on the vtable it came with while a hook calls on (AsGiven, 2026-12-03), for another
//   tool's hook that finds its original by the object's vtable - ReShade's CreateDevice does, and from the mod's copy
//   it found none and called address 0 (RE6CabbyCodes' players' crash at the game's start, in this same code).
//   tests/test_boot.cpp runs that call through the real DLL; this one the rest of AsGiven's ways.
// Build:
//
//   i686-w64-mingw32-g++ -std=c++20 -O2 -DWIN32_LEAN_AND_MEAN -DNOMINMAX -Isrc -static tests/test_adopt.cpp
//       -luser32 -o tests/build/test_adopt.exe
//   wine tests/build/test_adopt.exe
//
// - a window of the game's class ("MTFramework") is the game's;
// - a window of RE4's class, of a tool's class and none at all are not;
// - with RE5CC_ADOPT set (the Windows path under Wine) adoption is on;
// - an adopted object in an AsGiven is on the vtable it came with, and on its copy after;
// - one not adopted, or moved off its copy by another tool before: left as it is;
// - one another tool moves in the call: left on that tool's vtable after it (logged), and adopted afresh by the next
//   take;
// - AsGivens nested: the inner leaves it, the outer puts the copy back;
// - take() in an AsGiven: the object is the mod's already - no second copy;
// - the table full (64 objects): the entry of an object lent for a call is not handed to another, which takes a
//   freed one - the lent object keeps its copy and its entry.
#include "../src/adopt.cpp"

#include <cstdarg>
#include <cstdio>
#include <string>

namespace re5cc {
std::string g_log;
void logf(const char* fmt, ...) {
  char line[512];
  va_list ap;
  va_start(ap, fmt);
  std::vsnprintf(line, sizeof(line), fmt, ap);
  va_end(ap);
  g_log += line;
  g_log += '\n';
}
}  // namespace re5cc

namespace {
namespace adopt = re5cc::adopt;

int g_fail = 0;
void check(bool ok, const char* what) {
  std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
  if (!ok) ++g_fail;
}

// A message-only window of a class of this name (no display needed).
HWND window_of(const char* cls) {
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = DefWindowProcW;
  wc.hInstance = GetModuleHandleW(nullptr);
  wchar_t name[64] = {};
  MultiByteToWideChar(CP_ACP, 0, cls, -1, name, 64);
  wc.lpszClassName = name;
  RegisterClassExW(&wc);
  return CreateWindowExW(0, name, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, wc.hInstance, nullptr);
}

void __stdcall method() {}  // never called: the vtables' entries
void __stdcall hook() {}

// A class's vtable (a made-up interface of 4 slots) and another tool's.
void* g_class_vt[4];
void* g_tool_vt[4];

struct Object {
  void** vt;
};

void test_window() {
  const HWND game = window_of("MTFramework"), re4 = window_of("RE4HDWnd"), tool = window_of("ReShadeWindow");
  check(game && re4 && tool, "three windows made (message-only)");
  check(adopt::game_window(game), "a window of the game's class, MTFramework, is the game's");
  check(!adopt::game_window(re4), "a window of RE4's class is not");
  check(!adopt::game_window(tool), "a window of a tool's class is not");
  check(!adopt::game_window(nullptr), "no window is not");
}

void test_as_given() {
  for (int i = 0; i < 4; ++i) g_class_vt[i] = g_tool_vt[i] = reinterpret_cast<void*>(&method);
  const adopt::Hook hooks[] = {{3, reinterpret_cast<void*>(&hook)}};

  Object a{g_class_vt};
  check(adopt::take(&a, 4, 4, hooks, 1) == 4 && a.vt != g_class_vt && a.vt[3] == reinterpret_cast<void*>(&hook),
        "an object adopted: on a copy of its vtable with the hook in it");
  void** const copy = a.vt;
  {
    adopt::AsGiven given(&a);
    check(given.back() && a.vt == g_class_vt && given.orig == g_class_vt && given.copy == copy,
          "in an AsGiven: back on the vtable it came with (a hook there may read it)");
  }
  check(a.vt == copy, "after it: on its copy again");

  Object b{g_class_vt};
  {
    adopt::AsGiven given(&b);
    check(!given.back() && b.vt == g_class_vt, "an object not adopted: left as it is");
  }
  check(b.vt == g_class_vt, "... and after");

  a.vt = g_tool_vt;  // another tool has given it a vtable of its own since
  {
    adopt::AsGiven given(&a);
    check(!given.back() && a.vt == g_tool_vt, "an adopted object another tool has moved since: left on that tool's vtable");
  }
  check(a.vt == g_tool_vt, "... and after");
  a.vt = copy;

  {
    adopt::AsGiven given(&a);
    a.vt = g_tool_vt;  // another tool moves it in the call
  }
  check(a.vt == g_tool_vt, "one another tool moves in the call: left on that tool's vtable after it");
  check(re5cc::g_log.find("was given another vtable") != std::string::npos, "... and that said in the log");
  check(adopt::take(&a, 4, 4, hooks, 1) == 4 && a.vt != g_tool_vt && a.vt != copy && a.vt[3] == reinterpret_cast<void*>(&hook),
        "... and adopted afresh by the next take (a copy of the tool's vtable)");
  void** const second = a.vt;

  {
    adopt::AsGiven outer(&a);
    {
      adopt::AsGiven inner(&a);
      check(outer.back() && !inner.back() && a.vt == g_tool_vt, "AsGivens nested: the outer puts it back, the inner leaves it");
    }
    check(a.vt == g_tool_vt, "the inner's end leaves it on the vtable it came with");
  }
  check(a.vt == second, "the outer's end puts the copy back");

  {
    adopt::AsGiven given(&a);
    check(adopt::take(&a, 4, 4, hooks, 1) == 4 && a.vt == g_tool_vt, "take() in an AsGiven: the mod's already, no second copy");
  }
  check(a.vt == second, "... its copy back after");

  // The table (64 entries; `a` has one): 63 more fill it.
  static Object many[64];
  int adopted = 0;
  for (Object& o : many) {
    o.vt = g_class_vt;
    if (adopt::take(&o, 4, 4, hooks, 1)) ++adopted;
  }
  check(adopted == 63, "the table full: 63 more adopted, the 64th not (no entry free)");
  void** const first = many[0].vt;
  {
    adopt::AsGiven lent(&many[0]);
    for (int i = 1; i < 63; ++i) many[i].vt = g_class_vt;  // gone from their copies: their entries free
    check(lent.back() && adopt::take(&many[63], 4, 4, hooks, 1) == 4, "the table full: a new object takes a freed entry");
  }
  check(many[0].vt == first && adopt::take(&many[0], 4, 4, hooks, 1) == 4 && many[0].vt == first,
        "an entry lent for a call on is not handed to another: the object keeps its copy and its entry");
}
}  // namespace

int main() {
  SetEnvironmentVariableA("RE5CC_ADOPT", "1");
  adopt::init();
  check(adopt::enabled(), "RE5CC_ADOPT set: the Windows path (adoption) is on");
  test_window();
  test_as_given();
  std::printf("%s (%d failed)\n", g_fail ? "FAILED" : "all passed", g_fail);
  return g_fail ? 1 : 0;
}
