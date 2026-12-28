// The record field walk: every pointer or address an NVN command record's payload holds (hle_nvn.c rec), named by its offset. The queue scheduler (nvn_queue.inc nq_flatten)
// walks each submitted record with it to snapshot the programs and textures the record names, which the replay reads after the game may have changed them; the unit test
// (dm/gfx/tests/t_capture.c) relocates synthetic records with it. Plain C: no GPU here. nxnative's frame capture to a file and its Metal replayer (DM_NVN_CAPTURE, the
// chunk file, the layout fingerprint) were built on the same walk and went with the Mac host; the file keeps its name.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include "nvn_obj.h"

// Object kinds the walk names (ops->obj's kind)
enum { CAP_K_TEX = 1, CAP_K_TEXIN, CAP_K_PROG, CAP_K_DPOOL, CAP_K_SYNC, CAP_K_SEG, CAP_K_POOL, CAP_K_N };   // CAP_K_TEXIN: a tex_t snapshot inside the record (hle_nvn.c tex_snap); index = byte offset from the payload

// addr: an address field; len is how many bytes the record uses there when known (0 = a buffer of unknown extent), writable: the replay writes there (events)
// obj: an object pointer of the given kind (CAP_K_*), payload / size: the record's payload, for snapshots inside it
typedef struct {
    int (*addr)(void *ctx, uint64_t *field, uint64_t len, int writable);
    int (*obj)(void *ctx, int kind, uint64_t *field, uint8_t *payload, uint32_t size);
} cap_ops;
// Walks one record (op, payload of size - 8 bytes); 0 = an op the walk does not know, or a record too short for its fields
int cap_rec_fields(uint32_t op, uint8_t *payload, uint32_t size, const cap_ops *ops, void *ctx);
// The pointers inside a tex_t snapshot: mem (an address) and pool (a pool object)
int cap_tex_fields(tex_t *t, const cap_ops *ops, void *ctx);

// Submission keeps guest buffer addresses intact (nq_snapshot_address is a no-op).
// Only combine records for which the snapshot walk has no object to retain, no
// scheduler action, and no further payload checks. All other ops, including
// count-checked vertex ranges and future record types, take the normal walk.
static inline int cap_queue_plain(op_hdr h) {
    if (h.size < 8 || (h.size & 7)) return 0;
    switch (h.op) {
        case OP_CLEAR_COLOR: case OP_CLEAR_DS: case OP_VIEWPORTS: case OP_SCISSOR:
        case OP_DEPTH_RANGE: case OP_BIND_STATE: case OP_BIND_VATTR: case OP_BIND_VSTREAM:
        case OP_BIND_TEX1: case OP_STENCIL: case OP_POLY_OFFSET: case OP_BARRIER:
        case OP_BLEND_COLOR: case OP_DEPTH_CLAMP: case OP_RAST_DISCARD: case OP_VP_SWIZZLE:
        case OP_PRIM_RESTART: case OP_ALPHA_REF: case OP_PUSH_CONST: case OP_DRAW_TEX:
        case OP_DRAW: case OP_DISPATCH:
            return 1;
        case OP_BIND_UBO_SMALL: case OP_BIND_VBUF1: case OP_UPDATE_UB:
            return h.size >= 24;
        case OP_BIND_UBO: case OP_BIND_SSBO: case OP_BIND_TEX: case OP_BIND_SAMP: case OP_BIND_IMG:
            return h.size >= 32;
        case OP_DRAW_IDX:
            return h.size >= 40;
        default:
            return 0;
    }
}

// Each command segment has an END or JUMP record. Stop before that header,
// calls, waits, signals and any record that needs individual validation.
// Bound lookahead so the source remains hot for the following copy.
static inline size_t cap_queue_run(const uint8_t *p, op_hdr h) {
    size_t bytes = 0;
    while (cap_queue_plain(h) && h.size <= 16384 - bytes) {
        bytes += h.size;
        if (bytes == 16384) break;
        memcpy(&h, p + bytes, sizeof h);
    }
    return bytes;
}
