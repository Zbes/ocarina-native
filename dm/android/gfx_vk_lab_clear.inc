// A list of complete clears can seed the same pass in one go. Look ahead
// only within a run of consecutive clears. A jump, nested list, conditional,
// draw, query or any other intervening command stops the run. The caller
// already checked the first clear, the scissor and the pass-wide exclusions.
static int lab_clear_group(lab_clear_tail *tail, unsigned first,
                           const p_clear_color *cc, const p_clear_ds *cd) {
    const uint8_t *p = tail->next;
    op_hdr h;
    memcpy(&h, p, sizeof h);
    if (h.op != OP_CLEAR_COLOR && h.op != OP_CLEAR_DS) return 0;
    ++g_lab_clear.candidates;
    VkClearValue values[9] = {0};
    unsigned mask = load_clear_mask(first);
    const unsigned first_slot = cc ? (unsigned)cc->index : P.key.ncolor;
    const unsigned index = load_clear_index(P.key.color, first_slot);
    if (cc) values[index].color = clear_value(P.key.color[first_slot], cc->rgba);
    else values[index].depthStencil = (VkClearDepthStencilValue){cd->depth, (uint32_t)cd->stencil};
    unsigned count = index + 1, consumed = 0, colors = 0;
    while (consumed < 8) {
        // Only accept simple single-layer, whole-image targets already
        // resolved by rp_prepare_. Mip views, aliases and scratch images
        // can still take the ordinary clear path.
        const vtex *v;
        unsigned slot, kind;
        VkClearValue value = {0};
        if (h.op == OP_CLEAR_COLOR && h.size == sizeof h + sizeof(p_clear_color)) {
            p_clear_color c;
            memcpy(&c, p + sizeof h, sizeof c);
            slot = (unsigned)c.index;
            kind = slot + 1;
            if (slot >= P.key.ncolor || slot >= (unsigned)R.rt.n || slot >= 8 ||
                !load_clear_can_add(mask, kind) || (c.mask & 15) != 15 ||
                !P.key.color[slot] || !R.rt.color[slot] || !(v = P.cv[slot]) ||
                P.clv[slot] || P.cly[slot] || P.key.color[slot] != v->fmt ||
                R.rt.color[slot]->serial != v->serial || P.dv == v) break;
            value.color = clear_value(P.key.color[slot], c.rgba);
        } else if (h.op == OP_CLEAR_DS && h.size == sizeof h + sizeof(p_clear_ds)) {
            p_clear_ds d;
            memcpy(&d, p + sizeof h, sizeof d);
            const unsigned sm = (unsigned)d.stencil_mask & 255;
            if ((sm && sm != 255) || !P.key.depth || !R.rt.depth || !(v = P.dv) ||
                P.dlv || P.dly || R.rt.depth->serial != v->serial) break;
            const VkImageAspectFlags a = (d.depth_mask ? VK_IMAGE_ASPECT_DEPTH_BIT : 0) |
                                         (sm ? VK_IMAGE_ASPECT_STENCIL_BIT : 0);
            kind = load_clear_ds_kind(a & v->aspect);
            if (!load_clear_can_add(mask, kind)) break;
            slot = P.key.ncolor;
            value.depthStencil = (VkClearDepthStencilValue){d.depth, (uint32_t)d.stencil};
        } else break;

        if (v->type != VK_IMAGE_TYPE_2D || v->layers != 1 || v->w != P.w || v->h != P.h ||
            v->samples != VK_SAMPLE_COUNT_1_BIT || v->taken) break;
        unsigned other = 0;
        for (; other < P.key.ncolor; ++other)
            if (other != slot && P.cv[other] && P.cv[other]->img == v->img) break;
        if (other != P.key.ncolor) break;
        unsigned idx = load_clear_index(P.key.color, slot);
        values[idx] = value;
        if (count <= idx) count = idx + 1;
        mask |= load_clear_mask(kind);
        if (slot && slot < P.key.ncolor) ++colors;
        ++consumed;
        p += h.size;
        memcpy(&h, p, sizeof h);
    }
    if (!consumed) return 0;
    VkRenderPass rp = rp_variant(&P.key, first, mask);
    if (!rp || !rp_start_with(rp, values, count)) {
        ++g_lab_clear.fallback;
        return 0;
    }
    // Only commit the cursor and bookkeeping once the complete pass begins.
    tail->next = p;
    tail->absorbed = consumed;
    g_clear_loads += 1 + consumed;
    g_clear_mrt += colors + (first_slot && first_slot < P.key.ncolor);
    if (mask & LC_DS_BITS) { ++g_clear_ds; P.dwrote = 1; }
    ++g_lab_clear.groups;
    g_lab_clear.folded += consumed;
    g_lab_clear.pixels += (uint64_t)consumed * P.w * P.h;
    return 1;
}
