package org.nxnative.android;

import java.util.Map;

// NPU replaces part of the game's network. The other upscalers bypass that network.
final class UpscaleChoice {
    static final String UP = "DM_VK_UPSCALER", NPU = "DM_VK_NPU";
    static final String GAME = "game", ON = "npu", OFF = "0";
    enum Action { KEEP, USE_GAME, DISABLE_NPU, LOCKED }

    static boolean otherFixed(Map<String, String> env) {
        return env.containsKey(UP) && !GAME.equals(env.get(UP));
    }

    static boolean panelOverride(String key, Map<String, String> env) {
        if (UP.equals(key)) return env.containsKey(UP) || ON.equals(env.get(NPU));
        return NPU.equals(key) && (env.containsKey(NPU) || otherFixed(env));
    }

    static Action action(String key, String value, Map<String, String> chosen, Map<String, String> env) {
        if (NPU.equals(key) && ON.equals(value))
            return otherFixed(env) ? Action.LOCKED : Action.USE_GAME;
        if (UP.equals(key) && !GAME.equals(value)) {
            if (ON.equals(env.get(NPU))) return Action.LOCKED;
            if (!env.containsKey(NPU) && ON.equals(chosen.get(NPU))) return Action.DISABLE_NPU;
        }
        return Action.KEEP;
    }

    static String note() {
        return UiLang.t("Turning this on selects Game’s own. Choosing another upscaler turns NPU off.",
            "NPU를 켜면 업스케일러가 ‘게임 기본’으로 바뀝니다. 다른 업스케일러를 선택하면 NPU가 꺼집니다.");
    }
    static String enabled() {
        return UiLang.t("NPU requested. Upscaler set to Game’s own.", "NPU 사용을 요청하고 업스케일러를 ‘게임 기본’으로 설정했어요.");
    }
    static String disabled() {
        return UiLang.t("This upscaler uses the GPU. NPU turned off.", "선택한 업스케일러는 GPU를 사용해 NPU를 껐어요.");
    }
    static String locked() {
        return UiLang.t("This combination is locked by env.txt.", "env.txt에서 지정한 설정 때문에 함께 바꿀 수 없습니다.");
    }
}
