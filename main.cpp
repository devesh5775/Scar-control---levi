#include <atomic>
#include <thread>
#include <unistd.h>

#include <pl/Mod.hpp>
#include <pl/ModMenu.hpp>

namespace {

constexpr const char *kModule = "macro_test.module";
constexpr const char *kButton = "macro_test.lunge";

pl::log::Logger *logger = nullptr;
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

// Sends a mouse click straight into the game through the launcher's own
// input code, so no screen touch is involved
void sendMouse(JNIEnv *env, int button) {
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
  jstring name = env->NewStringUTF(
      "org.levimc.launcher.core.mods.inbuilt.nativemod.PojavControlsMod");
  auto cls = static_cast<jclass>(env->CallObjectMethod(loader, loadClass, name));
  if (env->ExceptionCheck() || !cls) {
    logger->error("MacroTest: input class not found");
    clearError(env);
    return;
  }
  jmethodID init = env->GetStaticMethodID(cls, "initialize", "()Z");
  if (!init || !env->CallStaticBooleanMethod(cls, init)) {
    logger->error("MacroTest: input init failed");
    clearError(env);
    return;
  }
  jmethodID send = env->GetStaticMethodID(cls, "nativeSendMouseButton", "(IZ)V");
  if (!send) {
    clearError(env);
    return;
  }
  // The launcher ignores this input until it is switched on
  jmethodID enable = env->GetStaticMethodID(cls, "setEnabled", "(Z)Z");
  if (!enable || !env->CallStaticBooleanMethod(cls, enable, JNI_TRUE)) {
    logger->error("MacroTest: could not enable input");
    clearError(env);
    return;
  }
  usleep(40000);
  env->CallStaticVoidMethod(cls, send, button, JNI_TRUE);
  usleep(60000);
  env->CallStaticVoidMethod(cls, send, button, JNI_FALSE);
  usleep(40000);
  env->CallStaticBooleanMethod(cls, enable, JNI_FALSE);
  clearError(env);
  logger->info("MacroTest: mouse click sent");
}

void runLunge(JavaVM *vm) {
  JNIEnv *env = nullptr;
  if (vm->AttachCurrentThread(&env, nullptr) == JNI_OK) {
    jclass cls = env->FindClass("android/app/Instrumentation");
    jobject inst = env->NewObject(cls, env->GetMethodID(cls, "<init>", "()V"));

    sendKey(env, inst, 9); // key 2
    usleep(40000);
    sendMouse(env, 1); // left click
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
    logger = &self->getLogger();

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
