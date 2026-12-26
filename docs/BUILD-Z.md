# Building Ocarina Android

The Android package name is `dev.ocarinanative.zbes`. It keeps saves separate from the upstream app. Set `NXNATIVE_ANDROID_PACKAGE=dev.ocarinanative.zbes` when invoking the existing APK builder for this fork.

The [0.4 build workflow](https://github.com/Zbes/ocarina-native/blob/ci-0.4/.github/workflows/port.yml) and the signed install checks are kept on the release CI branch. See its history for the unsigned build step. Version 0.4 uses versionCode 4. The APK file naming convention preserves update compatibility with 0.2 and 0.3. For future in-app updates, increment the manifest code and name, publish a numeric stable tag such as 0.5 and attach exactly `ocarina-native-z-0.5.apk` with the same package and signing certificate. The launcher reads the GitHub release asset digest and size. It does not send game files or local logs.

The [0.1 build workflow](https://github.com/Zbes/ocarina-native/blob/9aebe7961ced07ca1936f5a23f4b2bfffb32c1a0/.github/workflows/port.yml) pins the NDK, CMake and Android SDK, checks both compute passes on software Vulkan, and builds the Android launcher, game host, loader and driver integration from source. It uses the self-test and on-device preparation tools from [upstream 0.1.1](https://github.com/steinpdh/ocarina-native/releases/tag/v0.1.1), including their notices. SHA-256 for that APK is `f9a341f003a3b4fbf27f43eb01658fc80b8d134bcb87f81d8c58ac9f108e25c6`. The profile, tools and host correspond to the same upstream base.

For your build, supply your own PNG, JPEG or WebP to `--icon` or omit the option to use the default project icon. The release artwork is not part of the source license. Build with `--unsigned` to get a zipaligned APK and use Android SDK apksigner with your own key. Do not use the test keystore in a published build. Your signature cannot update an app signed by a different signer.

## Rendering references

- [nxnative startup lists](https://github.com/seedds/nxnative/blob/main/docs/settings.md#startup-shader-limit) prioritize local observations. The Android implementation uses a ticket permutation during background preparation. This keeps existing cache keys and the number of jobs intact.
- [BananaNative pipeline preparation](https://git.eden-emu.dev/Wick3dPhant0m/BananaNative/pulls/1201) discusses prioritizing observed stalls. This build does not upload or import any user's pipeline list.
- [BananaNative SGSR](https://github.com/drunkitguy/BananaNative/blob/af1ed5967cfdca16b6908bb738503c6d8b0d101f/dm/gfx/vk_android/sgsr/ndsr_sgsr.comp#L43-L48) and [Asterwake's image stores](https://github.com/Link-248/asterwake/blob/d9d6cf756fc3d62716ab88863042a1b804214421/dm/gfx/vk_android/vka_draw.c#L3899-L3954) show several output formats. This fork uses its existing SGSR shader with a typed B10G11R11 store where supported and the previous intermediate when needed.

## Validation

Run `bash dm/android/tests/run_fg.sh` on Linux with glslc, SPIRV-Tools, libvulkan-dev, Mesa Vulkan and the Vulkan validation layers. It exercises interpolation and original-frame preservation with synthetic input and two colour formats. The host JVM tests cover controller HUD measurements, log filtering, app language and quick launch. The emulator test uses an empty marker to show settings without any game data.

Additional Linux tests from the repo root

```sh
bash dm/android/tests/run_sgsr.sh
for test in pw_order format_cache; do
  cc -std=c11 -O2 -pthread -Wall -Wextra -Werror dm/android/tests/t_$test.c -o /tmp/t_$test && /tmp/t_$test
done
```

The SGSR test reads both the RGBA16F intermediate and direct R11G11B10 result, allowing one packed step per channel. It does not assume a packed blit is supported. The format cache is valid for one physical device and resets before driver fallback starts rendering. The [menu fixture](https://github.com/Zbes/ocarina-native/tree/ci-menu-vc4/ci) substitutes a test host without any game files. The signed upgrade check uses the published 0.3 APK.

Real game tests on the Y700 Gen 4 are still pending. Record the graphics driver, refresh rate, scene, render resolution, thermal conditions, source FPS, presentation rate and battery power for both runs. Compare with interpolation off and on without changing another setting. Verify output cadence by capturing a trace. The presentation counter alone cannot prove physical display timing.
