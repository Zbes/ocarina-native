// Disposable x86_64 NativeActivity host. No game code, audio or user files.
#include <android/native_activity.h>
#include <stdint.h>
#include <unistd.h>
static void show(ANativeActivity *activity, ANativeWindow *window) {
    (void)activity;
    ANativeWindow_Buffer b;
    ANativeWindow_setBuffersGeometry(window, 0, 0, WINDOW_FORMAT_RGBA_8888);
    if (ANativeWindow_lock(window, &b, NULL)) return;
    if (b.format == WINDOW_FORMAT_RGBA_8888)
        for (int y = 0; y < b.height; ++y)
            for (int x = 0; x < b.width; ++x)
                ((uint32_t*)b.bits)[y*b.stride+x] = 0xff302119u;
    ANativeWindow_unlockAndPost(window);
}
// Exit only when Android destroys the NativeActivity, as the game host does.
static void destroyed(ANativeActivity *a) { (void)a; _exit(0); }
void ANativeActivity_onCreate(ANativeActivity *activity, void *state, size_t bytes) {
    (void)state; (void)bytes;
    activity->callbacks->onNativeWindowCreated = show;
    activity->callbacks->onDestroy = destroyed;
}
