#!/usr/bin/env bash
# Linux host with Vulkan headers. Set CHECK_ARM64=1 for an extra QEMU run.
set -euo pipefail
cd "$(dirname "$0")/../../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
if [[ ${CHECK_ARM64:-0} == 1 ]]; then
    mkdir "$tmp/include"
    ln -s /usr/include/vulkan "$tmp/include/vulkan"
    ln -s /usr/include/vk_video "$tmp/include/vk_video"
fi
flags=(-pthread -std=c11 -O2 -Wall -Wextra -Werror)
cc "${flags[@]}" -DOCN_ANDROID_SIGNALS_TEST dm/android/tests/t_nvn_replay.c -lm -o "$tmp/android_signals"
"$tmp/android_signals"
cc "${flags[@]}" dm/android/tests/t_scene_lab.c -o "$tmp/scene_lab"
env -u DM_SCENE_LAB "$tmp/scene_lab" E
DM_SCENE_LAB=invalid "$tmp/scene_lab" A
if [[ ${CHECK_ARM64:-0} == 1 ]]; then
    aarch64-linux-gnu-gcc "${flags[@]}" -static dm/android/tests/t_scene_lab.c -o "$tmp/scene_lab_arm"
fi
for mode in A B C D E; do
    DM_SCENE_LAB="$mode" "$tmp/scene_lab" "$mode"
    if [[ ${CHECK_ARM64:-0} == 1 ]]; then
        DM_SCENE_LAB="$mode" qemu-aarch64 "$tmp/scene_lab_arm" "$mode"
    fi
done
for t in page_yield texture_disk window_extent mip_stream npu_rows npu_pipeline pool_budget lab_gpu ram_saver image_large texture_scene gc_fit texture_history game_clock display_pace ul_recover merge_prep worker_policy worker_watch address_pick source_wait texture_lookup set_repeat set_runs draw_plan draw_batch pipe_priority fence_notify cmd_cache texture_lead replay_ops img_reuse staging_fit rt_early hitch_burst front_hitch c2_rows render_budget rec_group rec_feed rec_pack fg_retry stage_window submit_stats nvn_caller nvn_replay fg_present fg_fence_wait draw_dynamic pc_journal pw_recent pw_seed pw_load draw_layout temporal_probe; do
    src="dm/android/tests/t_$t.c"
    cc "${flags[@]}" -fsanitize=address,undefined -fno-sanitize-recover=all -no-pie "$src" -lm -o "$tmp/$t"
    timeout 40 "$tmp/$t"
    if [[ $t == set_repeat ]]; then
        DM_VK_SET_REPEAT=0 timeout 40 "$tmp/$t" off
        DM_VK_SET_HISTORY=0 timeout 40 "$tmp/$t"
        timeout 40 "$tmp/$t" safe
    fi
    if [[ ${CHECK_ARM64:-0} == 1 ]]; then
        aarch64-linux-gnu-gcc "${flags[@]}" -I"$tmp/include" -static "$src" -lm -o "$tmp/arm-$t"
        timeout 60 qemu-aarch64 "$tmp/arm-$t"
    fi
done

# Synthetic commands only. Verify that the queue coalesces plain records
# without skipping object snapshots or crossing synchronization boundaries.
capture=(-std=gnu11 -O2 -Idm/gfx/nvn/include dm/gfx/tests/t_capture.c dm/gfx/nvn/nvn_capture.c)
cc "${capture[@]}" -o "$tmp/capture"
"$tmp/capture"
if [[ ${CHECK_ARM64:-0} == 1 ]]; then
    aarch64-linux-gnu-gcc -static "${capture[@]}" -o "$tmp/arm-capture"
    qemu-aarch64 "$tmp/arm-capture"
fi

# Block replay on a synthetic command. Independent submits must stay ordered,
# keep their snapshots and pins, and never signal the blocked fence early.
overlap=(-std=gnu11 -O2 -pthread -Idm/gfx/nvn/include dm/android/tests/t_nvn_overlap.c dm/gfx/nvn/nvn_capture.c)
cc "${overlap[@]}" -o "$tmp/overlap"
timeout 30 "$tmp/overlap"
DM_NVN_CAPTURE_FAST=0 DM_NVN_EVENT_HANDOFF=0 timeout 30 "$tmp/overlap"
DM_NVN_EVENT_HANDOFF=0 timeout 30 "$tmp/overlap"
DM_NVN_EVENT_RETIRE=0 timeout 30 "$tmp/overlap"
DM_NVN_MULTI_WAIT=0 timeout 30 "$tmp/overlap"
DM_NVN_INLINE_COMMANDS=0 timeout 30 "$tmp/overlap"
DM_NVN_CMD_CACHE=0 timeout 30 "$tmp/overlap"
DM_NVN_PRODUCER=0 timeout 30 "$tmp/overlap"
DM_NVN_CAPTURE_FAST=0 timeout 30 "$tmp/overlap"
DM_NVN_SNAPSHOT_PAGES=0 timeout 30 "$tmp/overlap"
DM_NVN_EVENT_WAKE=0 timeout 30 "$tmp/overlap"
DM_NVN_LATCH_SPEC=3 timeout 30 "$tmp/overlap"
if [[ ${CHECK_ARM64:-0} == 1 ]]; then
    aarch64-linux-gnu-gcc -static "${overlap[@]}" -o "$tmp/arm-overlap"
    timeout 60 qemu-aarch64 "$tmp/arm-overlap"
    DM_NVN_CAPTURE_FAST=0 DM_NVN_EVENT_HANDOFF=0 timeout 60 qemu-aarch64 "$tmp/arm-overlap"
    DM_NVN_EVENT_HANDOFF=0 timeout 60 qemu-aarch64 "$tmp/arm-overlap"
    DM_NVN_EVENT_RETIRE=0 timeout 60 qemu-aarch64 "$tmp/arm-overlap"
    DM_NVN_MULTI_WAIT=0 timeout 60 qemu-aarch64 "$tmp/arm-overlap"
    DM_NVN_INLINE_COMMANDS=0 timeout 60 qemu-aarch64 "$tmp/arm-overlap"
    DM_NVN_CMD_CACHE=0 timeout 60 qemu-aarch64 "$tmp/arm-overlap"
    DM_NVN_PRODUCER=0 timeout 60 qemu-aarch64 "$tmp/arm-overlap"
    DM_NVN_CAPTURE_FAST=0 timeout 60 qemu-aarch64 "$tmp/arm-overlap"
    DM_NVN_SNAPSHOT_PAGES=0 timeout 60 qemu-aarch64 "$tmp/arm-overlap"
    DM_NVN_EVENT_WAKE=0 timeout 60 qemu-aarch64 "$tmp/arm-overlap"
fi

cc "${flags[@]}" -fsanitize=address,undefined -fno-sanitize-recover=all -no-pie \
    dm/android/tests/t_image_ahead.c -o "$tmp/image-ahead"
timeout 30 "$tmp/image-ahead"
if [[ ${CHECK_ARM64:-0} == 1 ]]; then
    aarch64-linux-gnu-gcc "${flags[@]}" -static -I"$tmp/include" dm/android/tests/t_image_ahead.c -o "$tmp/arm-image-ahead"
    timeout 60 qemu-aarch64 "$tmp/arm-image-ahead"
fi
if [[ ${CHECK_VULKAN:-0} == 1 ]]; then
    cc -std=gnu11 -O2 -pthread -fsigned-char dm/android/tests/t_scene_upload.c dm/gfx/nvn/nvn_tex.c \
        dm/gfx/tex/nvn_deswizzle.c -lm -lvulkan -o "$tmp/transition-bench"
    timeout 90 "$tmp/transition-bench"
    VK_ICD_FILENAMES="$tmp/no-such-driver.json" VK_DRIVER_FILES="$tmp/no-such-driver.json" \
        timeout 10 "$tmp/transition-bench" --no-icd
    cc "${flags[@]}" dm/android/tests/t_vk_layer_groups.c -lvulkan -o "$tmp/vk-layer-groups"
    timeout 30 "$tmp/vk-layer-groups"
    cc "${flags[@]}" dm/android/tests/t_vk_load_clear.c -lvulkan -o "$tmp/vk-load-clear"
    timeout 30 "$tmp/vk-load-clear"
    glslc --target-env=vulkan1.0 dm/android/tests/t_vk_set_runs.comp -o "$tmp/set-runs.spv"
    spirv-val --target-env vulkan1.0 "$tmp/set-runs.spv"
    cc "${flags[@]}" dm/android/tests/t_vk_set_runs.c -lvulkan -o "$tmp/vk-set-runs"
    timeout 30 "$tmp/vk-set-runs" "$tmp/set-runs.spv"
fi
