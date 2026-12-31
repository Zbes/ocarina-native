// npu_rt.c: an upscaler network's matrix work on the NPU through ONNX Runtime's QNN execution provider (gfx_vk_npu.inc drives it)
#pragma once
#include <stddef.h>
#include <stdint.h>

typedef struct npu_sess npu_sess;
// Workgroup rows, never pixels. With NPU explicitly enabled, reserve a quarter
// of the independent rows for GPU overlap. Zero selects the whole NPU graph.
static inline uint32_t npu_parallel_rows(uint32_t total, long request) {
    if (request < 0) return total - total / 4;
    return request > 0 && (unsigned long)request < total ? (uint32_t)request : total;
}
// The runtime the player downloaded (the launcher's NPU section) in dir, loaded once: 1 when ONNX Runtime and QNN's libraries are loaded. npu_rt_make checks HTP;
// 0 with why filled. ext: a folder whose copies of the files (checked against their pinned SHA-256) are taken into dir first (a tester's adb push), or NULL
// Fixed, export-safe status for the renderer. Never includes file paths.
const char *npu_rt_load_status(void);
int npu_rt_load(const char *dir, const char *ext, char *why, size_t nwhy);
// The network's shape (its <key>.npu.json, spv_npu_split.py): stages (3 or 6) of two-branch 16x16 matrix products, the patches' stride in pixels, each patch's output
// block (block x block), and whether the block holds the last stage's result transposed (output row = its column: the 3-stage network's)
typedef struct { int stages, stride, block, transposed; } npu_shape;
// A session for one network: its graph built from the weights w (the network's storage buffer, nw words) for a luma frame of ih rows of iw halves and a result frame of
// oh x ow, or the compiled form kept from an earlier start (dir/ctx_<key>_<iw>x<ih>_<hash>.onnx). Slow (0.1-1 s): a worker thread's. NULL with why filled
npu_sess *npu_rt_make(const char *dir, const char *key, const uint32_t *w, size_t nw, const npu_shape *sh, uint32_t ih, uint32_t iw, uint32_t oh, uint32_t ow, char *why, size_t nwhy);
// One run: in, the in-part's luma frame (fp16, ih x iw), into out (the result frame, oh x ow). 1 when it ran
int npu_rt_run(npu_sess *s, const void *in, void *out, char *why, size_t nwhy);
void npu_rt_free(npu_sess *s);
