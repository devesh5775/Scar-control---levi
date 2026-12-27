#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <thread>
#include <unistd.h>

#include <pl/Mod.hpp>
#include <pl/ModMenu.hpp>

namespace {

constexpr const char *kMain = "scar.main";
constexpr const char *kDrawer = "scar.drawer"; // holds the popup Mace button
constexpr int kCount = 6;
constexpr int kDrawerButton = 2;
constexpr int kMace = 3;

struct Button {
  const char *id;
  const char *name;
  std::array<const char *, 3> keys;
};

constexpr Button kButtons[kCount] = {
    {"scar.lunge", "Lunge", {"2", "L", "1"}},
    {"scar.elytra", "Elytra", {"6", "R", ""}},
    {"scar.open", "Drawer", {"", "", ""}},
    {"scar.mace", "Mace", {"3", "L", ""}},
    {"scar.c1", "Custom 1", {"", "", ""}},
    {"scar.c2", "Custom 2", {"", "", ""}},
};

std::map<std::string, std::string> gSettings;
std::filesystem::path gFile;
JavaVM *gVm = nullptr;
std::atomic<bool> gBusy{false};
bool gOpen = false;

std::string key(int i, const char *field) {
  return "b" + std::to_string(i) + "_" + field;
}

std::string get(int i, const char *field) { return gSettings[key(i, field)]; }

void setDefaults() {
  for (int i = 0; i < kCount; ++i) {
    gSettings[key(i, "name")] = kButtons[i].name;
    gSettings[key(i, "k1")] = kButtons[i].keys[0];
    gSettings[key(i, "k2")] = kButtons[i].keys[1];
    gSettings[key(i, "k3")] = kButtons[i].keys[2];
    gSettings[key(i, "w")] = "2.0";
    gSettings[key(i, "h")] = "1.0";
    gSettings[key(i, "o")] = "80";
    gSettings[key(i, "on")] = "true";
    gSettings[key(i, "d")] = "40";
  }
}

void loadSettings() {
  std::ifstream in(gFile);
  std::string line;
  while (std::getline(in, line)) {
    auto eq = line.find('=');
    if (eq != std::string::npos)
      gSettings[line.substr(0, eq)] = line.substr(eq + 1);
  }
}

void saveSettings() {
  std::error_code ec;
  std::filesystem::create_directories(gFile.parent_path(), ec);
  std::ofstream out(gFile);
  for (auto &[k, v] : gSettings) out << k << '=' << v << '\n';
}

void clearError(JNIEnv *env) {
  if (env->ExceptionCheck()) {
    env->ExceptionDescribe();
    env->ExceptionClear();
  }
}

// 1-9 = hotbar, L = left click (key K), R = right click (key L)
int keyCode(const std::string &s) {
  if (s.size() != 1) return 0;
  if (s[0] >= '1' && s[0] <= '9') return 8 + (s[0] - '1');
  if (std::toupper(s[0]) == 'L') return 39;
  if (std::toupper(s[0]) == 'R') return 40;
  return 0;
}

// Keys are sent one after another from a single thread, so they can never
// arrive out of order. gapMs is counted from the start of the previous press
void runKeys(std::array<int, 3> codes, int gapMs) {
  JNIEnv *env = nullptr;
  if (gVm->AttachCurrentThread(&env, nullptr) == JNI_OK) {
    jclass cls = env->FindClass("android/app/Instrumentation");
    jobject inst = env->NewObject(cls, env->GetMethodID(cls, "<init>", "()V"));
    jmethodID send = env->GetMethodID(cls, "sendKeyDownUpSync", "(I)V");
    auto next = std::chrono::steady_clock::now();
    for (int code : codes) {
      if (!code) continue;
      std::this_thread::sleep_until(next);
      next = std::chrono::steady_clock::now() + std::chrono::milliseconds(gapMs);
      if (code == 39 || code == 40) { // left and right click: hold briefly
        jclass keyClass = env->FindClass("android/view/KeyEvent");
        jmethodID make = env->GetMethodID(keyClass, "<init>", "(II)V");
        jmethodID sync = env->GetMethodID(cls, "sendKeySync",
                                          "(Landroid/view/KeyEvent;)V");
        jobject down = env->NewObject(keyClass, make, 0, code);
        env->CallVoidMethod(inst, sync, down);
        clearError(env);
        usleep(50000);
        jobject up = env->NewObject(keyClass, make, 1, code);
        env->CallVoidMethod(inst, sync, up);
      } else {
        env->CallVoidMethod(inst, send, code);
      }
      clearError(env);
    }
    gVm->DetachCurrentThread();
  }
  gBusy = false;
}

// Tells the launcher to draw or remove a module's buttons right away
void showButtons(const char *module, bool show) {
  JNIEnv *env = nullptr;
  if (gVm->GetEnv(reinterpret_cast<void **>(&env), JNI_VERSION_1_6) != JNI_OK)
    return;
  jclass thread = env->FindClass("android/app/ActivityThread");
  jobject app = env->CallStaticObjectMethod(
      thread, env->GetStaticMethodID(thread, "currentApplication",
                                     "()Landroid/app/Application;"));
  jobject loader = env->CallObjectMethod(
      app, env->GetMethodID(env->GetObjectClass(app), "getClassLoader",
                            "()Ljava/lang/ClassLoader;"));
  jmethodID loadClass = env->GetMethodID(
      env->FindClass("java/lang/ClassLoader"), "loadClass",
      "(Ljava/lang/String;)Ljava/lang/Class;");
  auto cls = static_cast<jclass>(env->CallObjectMethod(
      loader, loadClass,
      env->NewStringUTF("org.levimc.launcher.core.mods.inbuilt.overlay."
                        "InbuiltOverlayManager")));
  if (env->ExceptionCheck() || !cls) return clearError(env);
  jmethodID instance = env->GetStaticMethodID(
      cls, "getInstance",
      "()Lorg/levimc/launcher/core/mods/inbuilt/overlay/InbuiltOverlayManager;");
  if (!instance) return clearError(env);
  jobject manager = env->CallStaticObjectMethod(cls, instance);
  jmethodID toggle = env->GetMethodID(cls, "handleExternalModuleToggle",
                                      "(Ljava/lang/String;Z)V");
  if (manager && toggle)
    env->CallVoidMethod(manager, toggle, env->NewStringUTF(module),
                        show ? JNI_TRUE : JNI_FALSE);
  clearError(env);
}

void press(int i) {
  if (i == kDrawerButton) {
    gOpen = !gOpen;
    pl::modmenu::setModuleEnabled(kDrawer, gOpen);
    showButtons(kDrawer, gOpen);
    return;
  }
  std::array<int, 3> codes{keyCode(get(i, "k1")), keyCode(get(i, "k2")),
                           keyCode(get(i, "k3"))};
  if (gBusy.exchange(true)) return;
  int gap = std::clamp(std::atoi(get(i, "d").c_str()), 0, 200);
  std::thread(runKeys, codes, gap).detach();
}

void addButton(int i) {
  if (get(i, "on") == "false" || get(i, "on") == "0") return;
  int percent = std::clamp(std::atoi(get(i, "o").c_str()), 0, 100);
  // Alpha 0 would mean "use the default colour", so the minimum is 1
  uint32_t a = static_cast<uint32_t>(std::max(1, percent * 255 / 100)) << 24;
  pl::modmenu::ButtonBuilder(kButtons[i].id, get(i, "name"))
      .moduleId(i == kMace ? kDrawer : kMain)
      // The launcher only reports the finger touching down for Hold buttons
      .behavior(i == kDrawerButton ? pl::modmenu::ButtonBehavior::Click
                                   : pl::modmenu::ButtonBehavior::Hold)
      .label(get(i, "name"))
      .sizeScale(std::atof(get(i, "w").c_str()), std::atof(get(i, "h").c_str()))
      .styleColors(a | 0x24282C, a | 0x4AE0A0, a | 0xFFFFFF)
      .textColor(a | 0xFFFFFF)
      .activeTextColor(a | 0x000000)
      .onEvent([i](std::string_view, pl::modmenu::ButtonEvent event, float) {
        // Actions fire the moment the finger touches; the drawer waits for a tap
        auto wanted = i == kDrawerButton ? pl::modmenu::ButtonEvent::Click
                                         : pl::modmenu::ButtonEvent::Down;
        if (event == wanted) press(i);
      })
      .registerButton();
}

void changed(std::string_view, std::string_view k, std::string_view v) {
  std::string name(k), value(v);
  if (!gSettings.count(name) || gSettings[name] == value) return;
  gSettings[name] = value;
  saveSettings();
  if (name.find("_k") != std::string::npos || name.find("_d") != std::string::npos)
    return; // keys and delay need no redraw
  int i = name[1] - '0';
  const char *module = i == kMace ? kDrawer : kMain;
  bool visible = i != kMace || gOpen;
  showButtons(module, false);
  pl::modmenu::unregisterButton(kButtons[i].id);
  addButton(i);
  if (visible) showButtons(module, true);
}

class ScarControls {
public:
  static ScarControls &instance() {
    static ScarControls mod;
    return mod;
  }

  bool load() { return true; }

  bool enable() {
    auto *self = pl::mod::NativeMod::current();
    gVm = self->getJavaVM();
    gFile = self->getConfigDir() / "settings.txt";
    setDefaults();
    loadSettings();

    using Type = pl::modmenu::ConfigType;
    pl::modmenu::ModuleBuilder menu(kMain, "Scar Controls");
    menu.modId(self->getId()).defaultEnabled(true).onConfigChanged(changed);
    for (int i = 0; i < kCount; ++i) {
      std::string t = std::string(kButtons[i].name) + ": ";
      menu.config(key(i, "on"), t + "ENABLED", Type::Toggle, get(i, "on"));
      menu.config(key(i, "name"), t + "name", Type::Text, get(i, "name"));
      if (i != kDrawerButton) {
        menu.config(key(i, "k1"), t + "key 1", Type::Text, get(i, "k1"));
        menu.config(key(i, "k2"), t + "key 2", Type::Text, get(i, "k2"));
        menu.config(key(i, "k3"), t + "key 3", Type::Text, get(i, "k3"));
        menu.config(key(i, "d"), t + "delay ms", Type::SliderInt, get(i, "d"),
                    "0", "200");
      }
      menu.config(key(i, "w"), t + "width", Type::SliderFloat, get(i, "w"),
                  "0.5", "4.0");
      menu.config(key(i, "h"), t + "height", Type::SliderFloat, get(i, "h"),
                  "0.5", "3.0");
      menu.config(key(i, "o"), t + "opacity", Type::SliderInt, get(i, "o"), "0",
                  "100");
    }
    bool ok = menu.registerModule() &&
              pl::modmenu::ModuleBuilder(kDrawer, "Scar Drawer (leave off)")
                  .modId(self->getId())
                  .defaultEnabled(false)
                  .registerModule();
    for (int i = 0; ok && i < kCount; ++i) addButton(i);
    return ok;
  }

  bool disable() {
    for (auto &b : kButtons) pl::modmenu::unregisterButton(b.id);
    pl::modmenu::unregisterModule(kMain);
    pl::modmenu::unregisterModule(kDrawer);
    gOpen = false;
    return true;
  }
};

} // namespace

PL_REGISTER_MOD(ScarControls, ScarControls::instance())
