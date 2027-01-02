package org.nxnative.android;

import static org.nxnative.android.UiLang.t;

// Presentation only. Keep profile values, saved choices and compact button text intact.
final class OptionHints {
    static String[] labels(String key, String[] values, String[] plain) {
        if (plain == null || values == null) return plain;
        String[] options = plain.clone();
        for (int i = 0; i < options.length; i++) {
            String hint = hint(key, values[i]);
            if (hint != null) options[i] += " · " + hint;
        }
        return options;
    }

    // These menus have an always-visible recommendation in the launcher. Keep the
    // numbers and refresh-rate arrows uncluttered, including with large text.
    static String[] picker(String key, String[] values, String[] plain) {
        if ("DM_RENDER_ROWS".equals(key) || "DM_FPS_CAP".equals(key) || "DM_ANTIALIAS".equals(key)
                || "DM_SHADOW_TIER".equals(key) || "DM_VK_DRIVER".equals(key)) return plain;
        if (UpscaleChoice.UP.equals(key)) return upscalers(values, plain, LauncherNpu.device());
        return labels(key, values, plain);
    }

    static String[] upscalers(String[] values, String[] plain, boolean supportsNpu) {
        String[] result = labels(UpscaleChoice.UP, values, plain);
        if (!supportsNpu) result[0] = plain[0] + t(" · Neural", " · 내장 신경망");
        return result;
    }

    static String hint(String key, String v) {
        String rec = t("Recommended", "권장");
        switch (key) {
            case UpscaleChoice.UP:
                switch (v) {
                    case "game": return t("Recommended · NPU on", "권장 · NPU 켜기");
                    case "bicubic": return t("Soft", "부드럽게");
                    case "sgsr": return t("For FG 60", "FG 60용");
                    case "fsr": return t("Sharp", "선명하게");
                }
                return null;
            case "DM_RENDER_ROWS":
                if ("630".equals(v)) return "FG 60";
                if ("720".equals(v)) return rec;
                if ("810".equals(v)) return t("Quality", "화질");
                return null;
            case "DM_FPS_CAP": return "40".equals(v) ? rec : null;
            case "DM_VK_UPSCALER_SGSR_SHARP": return "2.0".equals(v) ? rec : null;
            case "DM_ANTIALIAS":
                if ("game".equals(v)) return t("Fast", "성능 우선");
                return "fxaa_light".equals(v) ? t("Balanced pick", "균형 권장") : null;
            case "DM_VK_RAM_SAVER": return "auto".equals(v) ? rec : null;
            case TextureCache.KEY: return TextureCache.DEFAULT_GB.equals(v) ? t("Default", "기본") : null;
            default: return null;
        }
    }

    static String summary(String key) {
        switch (key) {
            case "DM_RENDER_ROWS": return t("720p recommended · 810p for quality", "720p 권장 · 화질은 810p");
            case "DM_FPS_CAP": return t("Recommended limit · 40 FPS", "40 FPS 제한 권장");
            case "DM_ANTIALIAS": return t("Original for speed · Light FXAA for smoother edges", "성능 우선이면 기본, 계단 현상 완화엔 약한 FXAA 권장");
            case "DM_SHADOW_TIER": return t("Low for performance", "성능 우선이면 낮음 권장");
            case "DM_VK_DRIVER": return t("Try the system driver first", "기기 기본 드라이버 권장");
            case "DM_VK_SGSR_DIRECT": return t("Recommended with GSR", "GSR 사용 시 켜기 권장");
            case "DM_VK_FG": return t("On with a 30 FPS cap at 120 Hz", "30 FPS 제한·120Hz에서 켜기 권장");
            case "DM_VK_FG_ADAPTIVE": return t("On with 2×", "프레임 생성 2배와 함께 켜기 권장");
            case "DM_VK_GPU_FLOOR": return t("Off for lower heat", "발열을 줄이려면 끄기 권장");
            case "DM_FAST_CORES": return t("On for performance", "성능 우선이면 켜기 권장");
            case UpscaleChoice.NPU: return t("Recommended on with Game’s own", "게임 기본과 함께 켜기 권장");
            default: return null;
        }
    }
}
