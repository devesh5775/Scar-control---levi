#include <atomic>
#include <thread>
#include <unistd.h>

#include <pl/Mod.hpp>
#include <pl/ModMenu.hpp>

namespace {

constexpr const char *kModule = "macro_test.module";
constexpr const char *kButton = "macro_test.lunge";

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

void runLunge(JavaVM *vm) {
  JNIEnv *env = nullptr;
  if (vm->AttachCurrentThread(&env, nullptr) == JNI_OK) {
    jclass cls = env->FindClass("android/app/Instrumentation");
    jobject inst = env->NewObject(cls, env->GetMethodID(cls, "<init>", "()V"));

    sendKey(env, inst, 9); // key 2
    usleep(40000);
    sendKey(env, inst, 39); // key K, bind Attack to it in Minecraft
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
