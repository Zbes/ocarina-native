// The launcher's Experiments section: the risky attempts, gathered out of the Game section and env.txt
// so a player can try one without editing a file, and turn it back off the same way. Every row is a
// plain Setting (Launcher.java): the choice is kept in the game's preferences under the host's own
// variable and written to launcher.txt at Play, env.txt still wins and greys the row out, and a row
// the host reads only at its start asks for a restart through Launcher.resumeOrRestart (none of these
// is in LiveSettings.LIVE except the GPU clock floor, which the in-game menu also has).
//
// Defaults keep the game as it ran before this section existed. The opt-in attempts default off.
// The two that already default on keep doing so, and say so in their notes: pace borrowing
// (DM_VK_PACE_BORROW, on since 1.9.9 unless env.txt says 0) and descriptor-set reuse
// (DM_VK_SET_REUSE, on only on the Adreno 830 under Qualcomm's driver since 1.9.15). Set reuse is
// therefore a choice whose default, "auto", Play leaves out of launcher.txt altogether (Setting.omit):
// writing 1 would force the path on every GPU, writing 0 would kill the one device it defaults on,
// and the launcher cannot see the Vulkan vendor, device and driver the host's rule reads
// (set_reuse_rule.h). "On" and "Off" write the host's force and kill switch.
//
// Rows that cannot do anything here are not offered, as elsewhere on the screen: the GPU clock
// rows need KGSL. A saved choice for a row not offered stays in the preferences and comes back
// with the row; it is simply not written while the row is away, as with the shadow tier in
// docked mode before this section.
//
// 1.9.19 cleanup: four rows were removed after a full review, keeping only rows with a measured
// gain, a default already on, or a test still pending. Removed: the NPU output device-local copy
// (measured slower on the Y700, out-part 1207 to 1382 us), dynamic shadow quality (the game reads
// the tier in its graphics setup so the live effect is unproven, Low and Medium measured the same
// GPU time, and the presets already run Low), GPU power control off/turbo (a second clock-hold
// beside the floor, device-wide, no gain measured on the Odin 3 Portal and only a within-variance
// suggestion on the Y700), and the variable-resolution floor under the game's own (no measured
// frame gain on the Y700 for a much softer picture). The host paths stay, so env.txt can still set
// DM_VK_NPU_OUT_DL, DM_SHADOW_DYNAMIC, DM_VK_GPU_TURBO or DM_RENDER_FLOOR for a retest; a saved
// choice for a removed row stays in the preferences but Play no longer writes it, so the host
// default (off, the game's floor) applies and nothing breaks.
package org.nxnative.android;

import java.util.ArrayList;
import java.util.List;

import static org.nxnative.android.UiLang.t;

final class ExperimentSettings {
    static final String SECTION = "Experiments";

    // The mapped-latch speculative encoding's variable (nvn_latch_spec.h): a slice budget in
    // milliseconds, 1 to 8, 0 or unset off, DM_VK_SAFE vetoing. The toggle writes 4 ms; env.txt
    // can still name any budget, and the row then shows it greyed out as on.
    static final String MAPPED_LATCH = "DM_NVN_LATCH_SPEC";

    private ExperimentSettings() {}

    // kgsl: the GPU clock can be held up (Launcher.kgsl); gpuFloorDefault: the profile's
    // DM_VK_GPU_FLOOR, or null. No row here is mode-specific any more (1.9.19 cleanup below), so
    // docked mode sees the same rows and its profile is never written by this section.
    static List<Launcher.Setting> define(boolean kgsl, String gpuFloorDefault) {
        List<Launcher.Setting> out = new ArrayList<>();
        Launcher.Setting s;

        s = new Launcher.Setting(MAPPED_LATCH, "toggle", SECTION,
            t("Overlap the mapped latch (speculative encoding)", "mapped latch 겹치기 (투기 인코딩)"),
            t("While the replay parks on a mapped latch (5-12 ms of a heavy frame in the logs), a "
                + "bounded slice of the work behind it is encoded speculatively and held unsubmitted "
                + "until the latch releases, so the GPU stops waiting for that encoding. On is a 4 ms "
                + "slice (env.txt DM_NVN_LATCH_SPEC=1..8 names another budget). Only a park that holds "
                + "with no new runnable work queued is tried, every waiting head is judged and the "
                + "largest chain that is not tiny is taken (the job's consecutive segments across event "
                + "waits, since the segment right behind a latch is tiny on its own), up to a "
                + "signal/update/copy it must "
                + "not encode early. Risk: encoding "
                + "reads guest memory the producer may still write before signalling, so the picture can "
                + "be wrong; other work going first only pauses it for a cooldown and it retries, but a "
                + "commit or external read over the held work turns it off for the session, and CPU and "
                + "power use can rise. Not yet measured in a heavy scene. Off by default. Restart to apply.",
              "리플레이가 mapped latch에서 멈춰 있는 동안(무거운 프레임 로그에서 5-12ms), 그 뒤 작업의 "
                + "일부를 투기적으로 인코딩해 latch가 풀릴 때까지 제출하지 않고 들고 있어, GPU가 그 인코딩을 "
                + "기다리지 않게 합니다. 켜기는 4ms 슬라이스입니다(env.txt DM_NVN_LATCH_SPEC=1..8로 다른 예산 "
                + "지정 가능). 새 runnable 작업 없이 대기가 이어질 때만 시도하고, 기다리는 모든 head를 "
                + "평가해 너무 작지 않은 가장 큰 체인(latch 바로 뒤 구간은 그 자체로 작아, 이벤트 대기를 "
              + "건너 같은 job의 연속 구간을 이은 것)을 고르며, 미리 인코딩하면 안 되는 signal/update/copy "
                + "직전에서 멈춥니다. "
                + "리스크: 신호를 보내기 전에 생산자가 아직 쓸 수 있는 게스트 메모리를 인코딩이 읽어 화면이 "
                + "틀어질 수 있습니다. 다른 작업이 먼저 가야 하면 잠시 쉬었다가 다시 시도하지만, 들고 있는 "
                + "작업을 제출하거나 외부에서 읽으면 그 세션 동안 꺼지며, CPU·전력 소모가 늘 수 있습니다. "
                + "무거운 장면에서는 아직 측정되지 않았습니다. 기본 꺼짐. 재시작하면 적용됩니다."));
        s.on = "4"; s.def = "0"; out.add(s);

        s = new Launcher.Setting("DM_VK_SET_REUSE", "choice", SECTION,
            t("Descriptor-set reuse", "descriptor 세트 재사용"),
            t("Binds a descriptor set already written in this chunk again instead of writing it again "
                + "(stage_set measured 2-5 ms a frame on the Y700). Auto is the current default: on only "
                + "on the Adreno 830 with Qualcomm's driver, off elsewhere, and nothing is written for "
                + "Auto. On forces it on any GPU and Off is the kill switch. Risk: it changes every "
                + "shader's set layout, so the pipeline cache rebuilds once, and on an untested GPU or "
                + "driver it can corrupt the picture or crash. Restart to apply.",
              "이번 청크에서 이미 쓴 descriptor 세트를 다시 쓰지 않고 그대로 다시 바인딩합니다"
                + "(Y700에서 stage_set이 프레임당 2-5ms). 자동이 현재 기본값으로, Adreno 830+퀄컴 드라이버에서만 "
                + "켜지고 그 외에는 꺼지며, 자동일 때는 아무 값도 기록하지 않습니다. 켜기는 모든 GPU에서 강제하고 "
                + "끄기는 킬 스위치입니다. 리스크: 모든 셰이더의 세트 레이아웃이 바뀌어 파이프라인 캐시가 한 번 "
                + "다시 만들어지고, 검증되지 않은 GPU·드라이버에서는 화면이 깨지거나 종료될 수 있습니다. "
                + "재시작하면 적용됩니다."));
        s.values = new String[] {"auto", "1", "0"};
        s.labels = new String[] {t("Auto (default)", "자동 (기본)"), t("On", "켜기"), t("Off", "끄기")};
        s.def = "auto"; s.omit = "auto"; out.add(s);

        s = new Launcher.Setting("DM_VK_PACE_BORROW", "toggle", SECTION,
            t("Pace-slack borrowing", "페이스 슬랙 차용"),
            t("On by default, as before this section: when originals keep landing a refresh late, the "
                + "next frame's work starts up to 3 ms earlier inside the existing pacing sleep. The "
                + "display grid and input latency do not move, and a trial whose gaps crowd their "
                + "predecessors backs off. Risk: on some scenes the earlier start can make shown gaps "
                + "less even or use more power; turn it off to compare. Restart to apply.",
              "이 섹션이 생기기 전과 같이 기본 켜짐입니다. 원본 프레임이 계속 한 주사율 늦게 표시되면 기존 "
                + "페이싱 수면 안에서 다음 프레임 작업을 최대 3ms 일찍 시작합니다. 표시 그리드와 입력 지연은 "
                + "변하지 않고, 간격이 앞 프레임에 몰리는 시험은 중단됩니다. 리스크: 장면에 따라 표시 간격이 "
                + "덜 균일해지거나 전력을 더 쓸 수 있으니, 끄고 비교해 보세요. 재시작하면 적용됩니다."));
        s.def = "1"; out.add(s);

        if (kgsl) {
            // Moved from the Game section with its key, values and default rule unchanged, so a saved
            // choice and the in-game menu's switch keep meaning the same thing (LiveSettings).
            s = new Launcher.Setting("DM_VK_GPU_FLOOR", "toggle", SECTION,
                t("Keep the GPU clock up", "GPU 클럭 최대로 유지"),
                UiLang.ko() ? "GPU 클럭을 최대로 유지합니다. Y700 한 세션에서는 소폭 개선이 보였지만 세션 간 편차 안쪽이고 발열·전력은 측정되지 않았습니다. 발열과 전력 소모가 늘며, 기기가 뜨거워지면 오히려 성능이 떨어질 수 있습니다."
                    + ("0".equals(gpuFloorDefault) ? " 이 게임의 기본값은 꺼짐입니다." : " 기본값은 켜짐입니다.") + " 게임 중에도 바꿀 수 있습니다." :
                "Holds the GPU at its highest clock: one Y700 session suggested a small gain, inside "
                    + "the session-to-session variance, with heat and power unmeasured; no faster on "
                    + "some phones, and slower on a warm phone, which then limits its GPU harder. The "
                    + "phone runs warmer and uses more battery. "
                    + ("0".equals(gpuFloorDefault) ? "Off by default for this game. " : "On by default. ")
                    + "Also in the in-game menu.");
            s.on = "100"; s.def = gpuFloorDefault != null ? gpuFloorDefault : "100"; out.add(s);

            s = new Launcher.Setting("DM_VK_GPU_CLOCK_DYN", "toggle", SECTION,
                t("Dynamic GPU clock (only under load)", "동적 GPU 클럭 (부하일 때만)"),
                t("Turn on Keep the GPU clock up as well: this row "
                    + "alone does nothing. It is a gate on that row, not a clock setting of its "
                    + "own: with it on, the floor applies only while the frame "
                    + "is GPU-bound (sustained load over a 30-frame window, or variable resolution "
                    + "below its ceiling) and clear when it eases, instead of for the whole session. "
                    + "With the floor off it does nothing, and AutoTDP ignores it. Risk: while the "
                    + "gate is open the heat and battery risks of the floor apply in full, and the "
                    + "clock moving can make frame times less even; at serious thermal state it is "
                    + "forced off. Not measured on a device yet. Off by default. Restart to apply.",
                  "GPU 클럭 유지도 함께 켜야 합니다. 이 항목만으로는 아무것도 "
                    + "하지 않습니다. 위 항목에 거는 게이트로 자체 클럭 설정은 아니며, 클럭 유지를 켜 둔 "
                    + "경우 세션 내내가 아니라 프레임이 GPU에 묶여 있을 때만(30프레임 "
                    + "윈도우의 지속 부하, 또는 가변 해상도가 상한 아래일 때) 적용하고 부하가 풀리면 "
                    + "해제합니다. 클럭 유지가 꺼져 있으면 아무 일도 하지 않고, AutoTDP와 함께 쓰면 "
                    + "무시됩니다. 리스크: 게이트가 열려 있는 동안 클럭 유지의 발열·배터리 리스크가 그대로 "
                    + "적용되고, 클럭이 오르내려 프레임 간격이 덜 균일해질 수 있으며, 발열 단계가 serious "
                    + "이상이면 강제 해제됩니다. 아직 실기 측정이 없습니다. 기본 꺼짐. 재시작하면 적용됩니다."));
            s.def = "0"; out.add(s);
        }

        s = new Launcher.Setting("DM_VK_UCLAMP_MIN", "toggle", SECTION,
            t("CPU clock floor for replay (uclamp)", "리플레이 CPU 클럭 하한 (uclamp)"),
            t("Asks the scheduler to keep the replay, completion and recorder threads at a high "
                + "CPU clock (util clamp minimum 1024; env.txt DM_VK_UCLAMP_MIN=0..1024 names a "
                + "lower one). In the 1.9.19 logs the replay's command encoding was the largest "
                + "single CPU stretch (14.5-15.1 ms), so a faster CPU clock could help there, but "
                + "the GPU already averaged about the whole 25 ms cap-40 budget, so the gain may "
                + "be eaten by the GPU ceiling. Risk: heat and battery use rise, and a hot phone "
                + "then limits everything harder; at serious thermal state the clamp is cleared "
                + "until the phone has cooled. Not measured on a device yet. Off by default. "
                + "Restart to apply.",
              "리플레이·completion·recorder 스레드의 CPU 클럭을 높게 유지하도록 스케줄러에 요청합니다"
                + "(util clamp 하한 1024, env.txt DM_VK_UCLAMP_MIN=0..1024로 더 낮게 지정 가능). "
                + "1.9.19 로그에서 리플레이의 명령 인코딩이 가장 큰 단일 CPU 구간(14.5-15.1ms)이라 "
                + "CPU 클럭이 오르면 도움이 될 수 있지만, GPU가 이미 cap40 예산 25ms를 거의 다 쓰고 "
                + "있어 이득이 GPU 천장에 먹힐 수 있습니다. 리스크: 발열·배터리 소모가 늘고, 뜨거워진 "
                + "기기는 전체를 더 세게 제한합니다. 발열 단계가 serious 이상이면 식을 때까지 하한을 "
                + "해제합니다. 아직 실기 측정이 없습니다. 기본 꺼짐. 재시작하면 적용됩니다."));
        s.on = "1024"; s.def = "0"; out.add(s);

        s = new Launcher.Setting("DM_VK_FG_ODD_GRID", "toggle", SECTION,
            t("Frame generation: odd-hold grid snap", "프레임 생성: 홀수 홀드 그리드 스냅"),
            t("With 2x frame generation at an odd hold (40 fps at 120 Hz), snaps the generated "
                + "midpoint onto the display grid and puts its original after it. Expected gain: a more "
                + "even shown cadence where the midpoint otherwise lands between refreshes. Test it "
                + "with frame generation on at a 40 fps cap on a 120 Hz screen; at a 30 fps cap (an "
                + "even hold) it never fires. For the most even generation, a 30 fps cap with "
                + "generation on (the FG 60 preset) splits each source evenly at 120 Hz; at a "
                + "40 fps cap generation alternates 1- and 2-refresh gaps by construction and "
                + "can feel little smoother than 40. Risk: the "
                + "original moves later, so judder or latency can get worse; not measured on a device "
                + "yet. Off by default. Restart to apply.",
              "홀수 홀드(120Hz에서 40 FPS)에서 프레임 생성 2배를 켠 경우, 생성한 중간 프레임을 표시 그리드에 "
                + "맞추고 원본을 그 뒤에 둡니다. 기대효과: 중간 프레임이 주사율 사이에 떨어지는 구간에서 표시 "
                + "간격이 더 균일해집니다. 120Hz에서 40 FPS 제한+프레임 생성 켜기로 테스트하세요. 30 FPS "
              + "제한(짝수 홀드)에서는 발동하지 않습니다. 가장 균일한 프레임 생성은 30 FPS 제한+프레임 "
                + "생성 켜기(FG 60 프리셋)로, 120Hz에서 원본 하나가 정확히 둘로 나뉩니다. 40 FPS 제한에서는 "
                + "생성 간격이 구조적으로 1·2 리프레시를 오가 40 FPS와 체감 차이가 작을 수 있습니다. "
                + "리스크: 원본이 뒤로 밀려 끊김이나 지연이 심해질 수 있고, 아직 실기 "
                + "측정이 없습니다. 기본 꺼짐. 재시작하면 적용됩니다."));
        s.def = "0"; out.add(s);

        s = new Launcher.Setting("DM_VK_FG_REBASE", "toggle", SECTION,
            t("Frame generation: rebase late pairs", "프레임 생성: 늦은 쌍 재배치"),
            t("Only with the odd-hold grid snap above: a pair that is already late is rebased forward "
                + "to the next grid phase instead of crowding the following original. Expected gain: "
                + "fewer crowded gaps after a slip. Test it with the grid snap at a 40 fps cap with "
                + "frame generation on a 120 Hz screen; at a 30 fps cap it never fires. Risk: "
                + "rebasing adds latency to that pair and can "
                + "make the cadence less even; not measured on a device yet. Off by default. "
                + "Restart to apply.",
              "위 홀수 홀드 그리드 스냅과 함께 켠 경우에만 동작합니다. 이미 늦은 쌍을 다음 그리드 위상으로 "
                + "옮겨 뒤 원본에 몰리지 않게 합니다. 기대효과: 밀린 뒤 간격이 몰리는 현상이 줄어듭니다. "
                + "그리드 스냅과 함께 120Hz에서 40 FPS 제한+프레임 생성 켜기로 테스트하세요. 30 FPS "
                + "제한에서는 발동하지 않습니다. "
                + "리스크: 그 쌍의 지연이 늘고 간격이 덜 균일해질 수 있으며, 아직 실기 측정이 없습니다. "
                + "기본 꺼짐. 재시작하면 적용됩니다."));
        s.def = "0"; out.add(s);

        s = new Launcher.Setting("DM_VK_FG_QUALITY", "toggle", SECTION,
            t("Frame generation: pause when uneven", "프레임 생성: 불균일하면 중단"),
            t("Pauses 2x frame generation while the shown gaps stay uneven, and resumes when they "
                + "even out. Test it with frame generation on at a 30 fps cap on a 120 Hz screen; at "
                + "an odd hold (40 fps at 120 Hz) the gaps are uneven by construction, so it does "
                + "not judge them there. Expected gain: no generated frames where they only add "
                + "judder. Risk: "
                + "generation turning on and off can itself be visible, and the pause can trigger in "
                + "scenes where generation was helping; not measured on a device yet. Off by default. "
                + "Restart to apply.",
              "표시 간격이 계속 불균일하면 프레임 생성 2배를 잠시 멈추고, 균일해지면 다시 시작합니다. "
                + "120Hz에서 30 FPS 제한+프레임 생성 켜기로 테스트하세요. 홀수 홀드(120Hz에서 40 FPS)에서는 "
                + "간격이 구조적으로 불균일해 판단하지 않습니다. "
                + "기대효과: 끊김만 더하는 구간에서는 생성 프레임을 만들지 않습니다. 리스크: 프레임 생성이 "
                + "켜졌다 꺼지는 것 자체가 눈에 띌 수 있고, 도움이 되던 장면에서도 중단될 수 있으며, 아직 실기 "
                + "측정이 없습니다. 기본 꺼짐. 재시작하면 적용됩니다."));
        s.def = "0"; out.add(s);

        // Moved from the Game section with its key and default unchanged.
        s = new Launcher.Setting("DM_VK_MIP_STREAM", "toggle", SECTION,
            t("Progressive textures (test)", "점진적 텍스처 로딩 (실험)"),
            t("Draw eligible textures at lower detail first, then restore detail over subsequent "
                + "frames. Expected gain: shorter stalls when a scene's textures first appear. Risk: "
                + "some surfaces may briefly look soft, and the restore work can add its own pauses. "
                + "Off by default. Restart to apply.",
              "지원하는 텍스처를 먼저 낮은 해상도로 표시하고 이후 프레임에서 선명하게 복원합니다. 기대효과: "
                + "장면 텍스처가 처음 나타날 때의 멈춤이 짧아집니다. 리스크: 잠시 흐리게 보일 수 있고, 복원 "
                + "작업 자체가 끊김을 만들 수 있습니다. 기본 꺼짐. 재시작하면 적용됩니다."));
        s.def = "0"; out.add(s);

        return out;
    }

    // A saved choice for an experiment row, as the value the row can show and Play can write; null
    // for a key that is not an experiment (Launcher.nearest then does its usual work). The host's
    // own reading decides each one: the opt-ins are on only for the exact "1", pace borrowing is
    // on for anything but "0", the mapped latch keeps its 1-8 ms budget (nvn_latch_spec.h clamps
    // above 8, anything unparseable is off), and a choice outside its values falls back to its
    // default rather than being written through. The GPU clock floor is left alone: a percentage
    // from env.txt or the in-game menu (DM_VK_GPU_FLOOR=50) is a real choice the toggle shows as on.
    static String normalize(Launcher.Setting s, String v) {
        switch (s.key) {
            case MAPPED_LATCH: {
                int ms;
                try { ms = Integer.parseInt(v.trim()); } catch (RuntimeException e) { return "0"; }
                return ms < 1 ? "0" : Integer.toString(Math.min(ms, 8));
            }
            case "DM_VK_GPU_CLOCK_DYN":
            case "DM_VK_FG_ODD_GRID":
            case "DM_VK_FG_REBASE":
            case "DM_VK_FG_QUALITY":
            case "DM_VK_MIP_STREAM":
                return "1".equals(v) ? "1" : "0";
            case "DM_VK_UCLAMP_MIN": {
                int u;
                try { u = Integer.parseInt(v.trim()); } catch (RuntimeException e) { return "0"; }
                return Integer.toString(Math.max(0, Math.min(u, 1024)));
            }
            case "DM_VK_PACE_BORROW":
                return "0".equals(v) ? "0" : "1";
            case "DM_VK_SET_REUSE":
                return v != null && Launcher.indexOf(s.values, v) >= 0 ? v : s.def;
            default:
                return null;
        }
    }
}
