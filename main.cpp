#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <string>
#include <thread>
#include <unistd.h>

#include <pl/Mod.hpp>
#include <pl/ModMenu.hpp>

namespace {

constexpr const char *kModule = "macro_test.module";
constexpr const char *kButton = "macro_test.lunge";

// Attack button position, in percent of the screen
std::atomic<int> gX{85}, gY{60};
std::atomic<bool> gBusy{false};

void clearError(JNIEnv *env) {
  if (env->ExceptionCheck()) {
    env->ExceptionDescribe();
    env->ExceptionClear();
  }
}

void sendKey(JNIEnv *env, jobject inst, int code) {
  jclass cls = env->GetObjectClass(inst);
  jmethodID send = env->GetMethodID(cls, "sendKeyDownUpSync", "(I)V");
  env->CallVoidMethod(inst, send, code);
  clearError(env);
}

void sendTouch(JNIEnv *env, jobject inst, float x, float y) {
  jclass clock = env->FindClass("android/os/SystemClock");
  jmethodID now = env->GetStaticMethodID(clock, "uptimeMillis", "()J");
  jclass motion = env->FindClass("android/view/MotionEvent");
  jmethodID obtain = env->GetStaticMethodID(
      motion, "obtain", "(JJIFFI)Landroid/view/MotionEvent;");
  jmethodID setSource = env->GetMethodID(motion, "setSource", "(I)V");
  jmethodID send = env->GetMethodID(env->GetObjectClass(inst), "sendPointerSync",
                                    "(Landroid/view/MotionEvent;)V");
  jlong start = env->CallStaticLongMethod(clock, now);
  for (int action = 0; action <= 1; ++action) { // 0 = down, 1 = up
    jlong time = env->CallStaticLongMethod(clock, now);
    jobject event = env->CallStaticObjectMethod(motion, obtain, start, time,
                                                action, x, y, 0);
    env->CallVoidMethod(event, setSource, 0x1002); // touchscreen
    env->CallVoidMethod(inst, send, event);
    clearError(env);
    env->DeleteLocalRef(event);
    if (action == 0) usleep(30000);
  }
}

void runLunge(JavaVM *vm) {
  JNIEnv *env = nullptr;
  if (vm->AttachCurrentThread(&env, nullptr) == JNI_OK) {
    jclass cls = env->FindClass("android/app/Instrumentation");
    jobject inst = env->NewObject(cls, env->GetMethodID(cls, "<init>", "()V"));
    auto screen = pl::modmenu::getHudSurfaceSize();

    sendKey(env, inst, 9); // key 2
    usleep(40000);
    sendTouch(env, inst, screen.width * gX / 100.0f,
              screen.height * gY / 100.0f);
    usleep(40000);
    sendKey(env, inst, 8); // key 1

    vm->DetachCurrentThread();
  }
  gBusy = false;
}

class MacroTest {
public:
  static MacroTest &instance() {
    static MacroTest mod;
    return mod;
  }

  bool load() { return true; }

  bool enable() {
    auto *self = pl::mod::NativeMod::current();
    mVm = self->getJavaVM();

    bool ok =
        pl::modmenu::ModuleBuilder(kModule, "Macro Test")
            .modId(self->getId())
            .defaultEnabled(true)
            .config("x", "Attack X %", pl::modmenu::ConfigType::SliderInt, "85",
                    "0", "100")
            .config("y", "Attack Y %", pl::modmenu::ConfigType::SliderInt, "60",
                    "0", "100")
            .onConfigChanged([](std::string_view, std::string_view key,
                                std::string_view value) {
              int n = std::clamp(std::atoi(std::string(value).c_str()), 0, 100);
              if (key == "x") gX = n;
              if (key == "y") gY = n;
            })
            .registerModule();

    return ok && pl::modmenu::ButtonBuilder(kButton, "Lunge")
                     .moduleId(kModule)
                     .label("Lunge")
                     .sizeScale(2.0f, 1.0f)
                     .onEvent([this](std::string_view,
                                     pl::modmenu::ButtonEvent event, float) {
                       if (event != pl::modmenu::ButtonEvent::Click) return;
                       if (gBusy.exchange(true)) return;
                       // Instrumentation must not run on the UI thread
                       std::thread(runLunge, mVm).detach();
                     })
                     .registerButton();
  }

  bool disable() {
    pl::modmenu::unregisterButton(kButton);
    pl::modmenu::unregisterModule(kModule);
    return true;
  }

private:
  JavaVM *mVm = nullptr;
};

} // namespace

PL_REGISTER_MOD(MacroTest, MacroTest::instance())
