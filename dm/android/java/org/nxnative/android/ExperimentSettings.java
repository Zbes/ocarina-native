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
// Rows that cannot do anything here are not offered, as elsewhere on the screen: the render floor
// and dynamic shadow are handheld-only (docked mode has its own levels and shadow tier, and its
// profile is never written), the GPU clock rows need KGSL, and the NPU output copy needs a phone
// and game the NPU section serves. A saved choice for a row not offered stays in the preferences
// and comes back with the row; it is simply not written while the row is away, as with the shadow
// tier in docked mode before this section.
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

    // dock: docked mode; levels: the variable resolution's levels (null docked, Launcher.renderLevels);
    // gameFloor: DM_RENDER_GAME_FLOOR; shadowTier: the build takes DM_SHADOW_TIER; kgsl: the GPU clock
    // can be held up (Launcher.kgsl); gpuFloorDefault: the profile's DM_VK_GPU_FLOOR, or null;
    // npu: the NPU section serves this phone and game (LauncherNpu.forGame)
    static List<Launcher.Setting> define(boolean dock, int[] levels, String gameFloor,
                                         boolean shadowTier, boolean kgsl,
                                         String gpuFloorDefault, boolean npu) {
        List<Launcher.Setting> out = new ArrayList<>();
        Launcher.Setting s;

        s = new Launcher.Setting(MAPPED_LATCH, "toggle", SECTION,
            t("Overlap the mapped latch (speculative encoding)", "mapped latch 겹치기 (투기 인코딩)"),
            t("While the replay parks on a mapped latch (5-12 ms of a heavy frame in the logs), a "
                + "bounded slice of the work behind it is encoded speculatively and held unsubmitted "
                + "until the latch releases, so the GPU stops waiting for that encoding. On is a 4 ms "
                + "slice (env.txt DM_NVN_LATCH_SPEC=1..8 names another budget). Only a park that holds "
                + "with no new runnable work queued is tried, every waiting head is judged and the "
                + "largest continuation that is not tiny is taken, up to a signal/update/copy it must "
                + "not encode early. Risk: encoding "
                + "reads guest memory the producer may still write before signalling, so the picture can "
                + "be wrong; other work going first only pauses it for a cooldown and it retries, but a "
                + "commit or external read over the held work turns it off for the session, and CPU and "
                + "power use can rise. Not yet measured in a heavy scene. Off by default. Restart to apply.",
              "리플레이가 mapped latch에서 멈춰 있는 동안(무거운 프레임 로그에서 5-12ms), 그 뒤 작업의 "
                + "일부를 투기적으로 인코딩해 latch가 풀릴 때까지 제출하지 않고 들고 있어, GPU가 그 인코딩을 "
                + "기다리지 않게 합니다. 켜기는 4ms 슬라이스입니다(env.txt DM_NVN_LATCH_SPEC=1..8로 다른 예산 "
                + "지정 가능). 새 runnable 작업 없이 대기가 이어질 때만 시도하고, 기다리는 모든 head를 "
                + "평가해 너무 작지 않은 가장 큰 구간을 고르며, 미리 인코딩하면 안 되는 signal/update/copy "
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

        if (npu) {
            s = new Launcher.Setting("DM_VK_NPU_OUT_DL", "toggle", SECTION,
                t("NPU output device-local copy", "NPU 출력 device-local 복사"),
                t("Copies the NPU's result to a device-local buffer for the upscaler's out-part, instead "
                    + "of the out-part reading the mapped buffer the NPU wrote. Measured slower on the "
                    + "Y700 (2027-01-02): the out-part went from 1207 to 1382 us, about 14% worse, so "
                    + "leave it off unless retesting on another device. Needs the game's own upscaler on "
                    + "the NPU. Risk: the copy itself costs GPU time and memory; a failed allocation "
                    + "falls back to the mapped path for the session. Off by default. Restart to apply.",
                  "NPU 결과를 device-local 버퍼로 복사해 업스케일러 out-part가 그 복사본을 읽게 합니다. "
                    + "기존에는 NPU가 쓴 mapped 버퍼를 직접 읽었습니다. Y700에서 측정하니 오히려 느려졌습니다"
                    + "(2027-01-02, out-part 1207→1382µs, 약 14% 악화). 다른 기기에서 다시 측정할 때가 아니면 "
                    + "끄는 편이 좋습니다. 게임 기본 업스케일러에 NPU를 켠 상태에서만 동작합니다. 리스크: 복사 "
                    + "자체가 GPU 시간과 메모리를 쓰고, 할당에 실패하면 그 세션은 mapped 경로로 돌아갑니다. "
                    + "기본 꺼짐. 재시작하면 적용됩니다."));
            s.def = "0"; out.add(s);
        }

        Launcher.Setting floor = renderFloor(levels, gameFloor);
        if (floor != null) out.add(floor);

        if (!dock && shadowTier) {
            s = new Launcher.Setting("DM_SHADOW_DYNAMIC", "toggle", SECTION,
                t("Dynamic shadow quality", "동적 그림자 품질"),
                t("Makes the chosen shadow quality a ceiling: while variable resolution is below its "
                    + "ceiling under load, the lowest shadow tier is asked for, and the chosen tier "
                    + "again at the ceiling. Only does anything above Low with variable resolution on. "
                    + "Risk: the game reads the tier in its graphics setup, so the live effect is "
                    + "unproven, and shadows can pop when the tier changes; Low and Medium measured "
                    + "the same GPU time, so there may be no gain. Off by default. Restart to apply.",
                  "고른 그림자 품질을 상한으로 삼아, 가변 해상도가 부하로 상한 아래에 있는 동안 가장 낮은 "
                    + "그림자 단계를 요청하고 상한으로 돌아오면 고른 단계를 다시 요청합니다. 낮음보다 높은 단계와 "
                    + "가변 해상도를 함께 켠 경우에만 동작합니다. 리스크: 게임이 그래픽 설정 시점에 단계를 읽어 "
                    + "실시간 효과는 아직 확인되지 않았고, 단계가 바뀔 때 그림자가 튈 수 있으며, 낮음과 보통의 "
                    + "GPU 시간이 같게 측정돼 이득이 없을 수 있습니다. 기본 꺼짐. 재시작하면 적용됩니다."));
            s.def = "0"; out.add(s);
        }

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

            s = new Launcher.Setting("DM_VK_GPU_TURBO", "toggle", SECTION,
                t("GPU power control off (turbo)", "GPU 전력 제어 끄기 (터보)"),
                t("Turns KGSL's power control off for the whole device while the game submits, as some "
                    + "emulators' force-maximum-clocks does. No gain measured on the Odin 3 Portal (the "
                    + "thermal level still caps the clock); one Y700 session suggested a small gain, "
                    + "heat and power unmeasured. Risk: it is a device setting, not this "
                    + "process's, so heat and battery use can rise for the whole phone until the game "
                    + "pauses; a session killed by force can leave it until the next start clears it. "
                    + "Off by default. Restart to apply.",
                  "게임이 제출하는 동안 기기 전체의 KGSL 전력 제어를 끕니다. 일부 에뮬레이터의 최대 클럭 강제가 "
                    + "하는 방식입니다. Odin 3 Portal에서는 이득이 측정되지 않았고(발열 단계가 여전히 클럭을 "
                    + "제한합니다), Y700 한 세션에서는 소폭 개선이 보였으나 발열·전력은 측정되지 않았습니다. "
                    + "리스크: 이 프로세스가 아닌 기기 설정이라 게임이 멈출 때까지 기기 전체의 발열과 "
                    + "배터리 소모가 늘 수 있고, 강제 종료된 세션이 남긴 상태는 다음 시작 때 정리됩니다. "
                    + "기본 꺼짐. 재시작하면 적용됩니다."));
            s.def = "0"; out.add(s);

            s = new Launcher.Setting("DM_VK_GPU_CLOCK_DYN", "toggle", SECTION,
                t("Dynamic GPU clock (only under load)", "동적 GPU 클럭 (부하일 때만)"),
                t("A gate on the two rows above, not a clock setting of its own: with Keep the GPU "
                    + "clock up or GPU power control off already on, they apply only while the frame "
                    + "is GPU-bound (sustained load over a 30-frame window, or variable resolution "
                    + "below its ceiling) and clear when it eases, instead of for the whole session. "
                    + "With both rows off it does nothing, and AutoTDP ignores it. Risk: while the "
                    + "gate is open the heat and battery risks of those rows apply in full, and the "
                    + "clock moving can make frame times less even; at serious thermal state it is "
                    + "forced off. Not measured on a device yet. Off by default. Restart to apply.",
                  "위 두 항목에 거는 게이트로, 자체 클럭 설정은 아닙니다. GPU 클럭 유지나 GPU 전력 제어 "
                    + "끄기를 이미 켜 둔 경우, 세션 내내가 아니라 프레임이 GPU에 묶여 있을 때만(30프레임 "
                    + "윈도우의 지속 부하, 또는 가변 해상도가 상한 아래일 때) 적용하고 부하가 풀리면 "
                    + "해제합니다. 두 항목이 모두 꺼져 있으면 아무 일도 하지 않고, AutoTDP와 함께 쓰면 "
                    + "무시됩니다. 리스크: 게이트가 열려 있는 동안 위 항목들의 발열·배터리 리스크가 그대로 "
                    + "적용되고, 클럭이 오르내려 프레임 간격이 덜 균일해질 수 있으며, 발열 단계가 serious "
                    + "이상이면 강제 해제됩니다. 아직 실기 측정이 없습니다. 기본 꺼짐. 재시작하면 적용됩니다."));
            s.def = "0"; out.add(s);
        }

        s = new Launcher.Setting("DM_VK_FG_ODD_GRID", "toggle", SECTION,
            t("Frame generation: odd-hold grid snap", "프레임 생성: 홀수 홀드 그리드 스냅"),
            t("With 2x frame generation at an odd hold (40 fps at 120 Hz), snaps the generated "
                + "midpoint onto the display grid and puts its original after it. Expected gain: a more "
                + "even shown cadence where the midpoint otherwise lands between refreshes. Risk: the "
                + "original moves later, so judder or latency can get worse; not measured on a device "
                + "yet. Off by default. Restart to apply.",
              "홀수 홀드(120Hz에서 40 FPS)에서 프레임 생성 2배를 켠 경우, 생성한 중간 프레임을 표시 그리드에 "
                + "맞추고 원본을 그 뒤에 둡니다. 기대효과: 중간 프레임이 주사율 사이에 떨어지는 구간에서 표시 "
                + "간격이 더 균일해집니다. 리스크: 원본이 뒤로 밀려 끊김이나 지연이 심해질 수 있고, 아직 실기 "
                + "측정이 없습니다. 기본 꺼짐. 재시작하면 적용됩니다."));
        s.def = "0"; out.add(s);

        s = new Launcher.Setting("DM_VK_FG_REBASE", "toggle", SECTION,
            t("Frame generation: rebase late pairs", "프레임 생성: 늦은 쌍 재배치"),
            t("Only with the odd-hold grid snap above: a pair that is already late is rebased forward "
                + "to the next grid phase instead of crowding the following original. Expected gain: "
                + "fewer crowded gaps after a slip. Risk: rebasing adds latency to that pair and can "
                + "make the cadence less even; not measured on a device yet. Off by default. "
                + "Restart to apply.",
              "위 홀수 홀드 그리드 스냅과 함께 켠 경우에만 동작합니다. 이미 늦은 쌍을 다음 그리드 위상으로 "
                + "옮겨 뒤 원본에 몰리지 않게 합니다. 기대효과: 밀린 뒤 간격이 몰리는 현상이 줄어듭니다. "
                + "리스크: 그 쌍의 지연이 늘고 간격이 덜 균일해질 수 있으며, 아직 실기 측정이 없습니다. "
                + "기본 꺼짐. 재시작하면 적용됩니다."));
        s.def = "0"; out.add(s);

        s = new Launcher.Setting("DM_VK_FG_QUALITY", "toggle", SECTION,
            t("Frame generation: pause when uneven", "프레임 생성: 불균일하면 중단"),
            t("Pauses 2x frame generation while the shown gaps stay uneven, and resumes when they "
                + "even out. Expected gain: no generated frames where they only add judder. Risk: "
                + "generation turning on and off can itself be visible, and the pause can trigger in "
                + "scenes where generation was helping; not measured on a device yet. Off by default. "
                + "Restart to apply.",
              "표시 간격이 계속 불균일하면 프레임 생성 2배를 잠시 멈추고, 균일해지면 다시 시작합니다. "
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

    // The variable resolution's floor (DM_RENDER_FLOOR, loader.c): the game's own floor by default
    // (480p here), with the host's levels under it (420p, 360p) as the opt-in choices. Null where
    // there are no levels (docked mode) or none under the game's floor: no row to offer. Writing
    // the default floor explicitly is what the host already does without it, so an untouched row
    // changes nothing; the row is handheld-only, so docked mode never sees the key from here.
    static Launcher.Setting renderFloor(int[] levels, String gameFloor) {
        if (levels == null) return null;
        int floor = Launcher.variableFloor(levels, gameFloor);
        List<String> values = new ArrayList<>(), labels = new ArrayList<>();
        values.add(Integer.toString(floor));
        labels.add(floor + "p " + t("(default)", "(기본)"));
        for (int level : levels) if (level < floor) {
            values.add(Integer.toString(level));
            labels.add(level + "p");
        }
        if (values.size() < 2) return null;
        Launcher.Setting s = new Launcher.Setting("DM_RENDER_FLOOR", "choice", SECTION,
            t("Variable-resolution floor", "가변 해상도 하한"),
            t("How far variable resolution may step below the game's own " + floor + "p floor under "
                + "sustained load (420p after three over windows at the floor, 360p only while severe; "
                + "it climbs back when the frame fits). Expected gain: holding the frame rate in the "
                + "heaviest scenes. Risk: a much softer picture, on the Y700 with no measured frame "
                + "gain, and time spent at the low sizes. The default stops at " + floor + "p. "
                + "Handheld only. Restart to apply.",
              "부하가 계속 높을 때 가변 해상도가 게임 자체 하한인 " + floor + "p 아래로 어디까지 내려갈지 "
                + "정합니다(하한에서 목표를 넘는 판정이 세 번 이어지면 420p, 심각하게 밀릴 때만 360p, 여유가 "
                + "생기면 다시 올라옵니다). 기대효과: 가장 무거운 장면에서 프레임 유지. 리스크: 화면이 훨씬 "
                + "흐려지고, Y700에서는 프레임 이득이 측정되지 않았으며, 낮은 해상도에 머무는 시간이 생깁니다. "
                + "기본값은 " + floor + "p에서 멈춥니다. 휴대 모드 전용. 재시작하면 적용됩니다."));
        s.values = values.toArray(new String[0]);
        s.labels = labels.toArray(new String[0]);
        s.def = Integer.toString(floor);
        return s;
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
            case "DM_VK_NPU_OUT_DL":
            case "DM_SHADOW_DYNAMIC":
            case "DM_VK_GPU_TURBO":
            case "DM_VK_GPU_CLOCK_DYN":
            case "DM_VK_FG_ODD_GRID":
            case "DM_VK_FG_REBASE":
            case "DM_VK_FG_QUALITY":
            case "DM_VK_MIP_STREAM":
                return "1".equals(v) ? "1" : "0";
            case "DM_VK_PACE_BORROW":
                return "0".equals(v) ? "0" : "1";
            case "DM_VK_SET_REUSE":
            case "DM_RENDER_FLOOR":
                return v != null && Launcher.indexOf(s.values, v) >= 0 ? v : s.def;
            default:
                return null;
        }
    }
}
