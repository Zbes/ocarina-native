// StorageImageExtendedFormats guarantees the whole set of formats. A typed
// B10G11R11 store only needs this particular format's storage capability.
// Vulkan feature descriptions and the SPIR-V environment, table of capabilities.
#pragma once
enum sgsr_route {
    SGSR_STORE, SGSR_OFF, SGSR_POST, SGSR_SAFE, SGSR_ARRAY, SGSR_USAGE, SGSR_ALIAS,
    SGSR_FILTER, SGSR_FORMAT, SGSR_PIPE, SGSR_VIEW, SGSR_CMD, SGSR_BIND
};
static inline enum sgsr_route sgsr_route_check(int enabled, int post, int safe, int extended,
                                              unsigned layers, int storage_usage, int same,
                                              int filterable, int storage_format) {
    if (!enabled) return SGSR_OFF;
    if (post) return SGSR_POST;
    if (layers != 1) return SGSR_ARRAY;
    if (!storage_usage) return SGSR_USAGE;
    if (same) return SGSR_ALIAS;
    if (!filterable) return SGSR_FILTER;
    if (!storage_format) return SGSR_FORMAT;
    if (safe && !extended) return SGSR_SAFE;
    return SGSR_STORE;
}
static inline const char *sgsr_route_name(enum sgsr_route r) {
    static const char *const names[] = {"direct","disabled","aa_pass","safe","layers","image_usage",
        "alias","linear_filter","packed_format","pipeline","view","command","descriptor"};
    return (unsigned)r < sizeof names / sizeof names[0] ? names[r] : "unknown";
}
