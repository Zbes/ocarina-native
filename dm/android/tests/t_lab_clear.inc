// Feed the actual packet walker with two bound single-layer targets and
// a depth buffer. The lavapipe test covers the compatible pass itself.
typedef struct { const uint8_t *next; unsigned absorbed; } lab_clear_tail;
typedef struct { uint32_t op, size; } op_hdr;
enum { OP_END, OP_CLEAR_COLOR, OP_CLEAR_DS, OP_BARRIER };
typedef struct { int32_t index, mask; float rgba[4]; } p_clear_color;
typedef struct { float depth; int32_t depth_mask, stencil, stencil_mask; } p_clear_ds;
typedef struct {
    uint32_t type, layers, w, h, samples, taken, serial, aspect, img;
    VkFormat fmt;
} vtex;
typedef struct { VkFormat color[8], depth; unsigned ncolor; } rp_key;
static struct { rp_key key; unsigned w, h, dlv, dly, clv[8], cly[8], dwrote; vtex *cv[8], *dv; } P;
static struct { struct { int n; vtex *color[8], *depth; } rt; } R;
static struct { uint64_t candidates, groups, folded, pixels, fallback; } g_lab_clear;
static unsigned g_clear_loads, g_clear_mrt, g_clear_ds;
static unsigned test_mask, test_fallback, test_count;
static VkClearValue test_values[9];
static VkClearColorValue clear_value(VkFormat f, const float rgba[4]) {
    CHECK(f==VK_FORMAT_R8G8B8A8_UNORM);
    VkClearColorValue v;
    memcpy(v.float32,rgba,sizeof v.float32);
    return v;
}
static VkRenderPass rp_variant(const rp_key *key, unsigned first, unsigned mask) {
    CHECK(key==&P.key && (mask & load_clear_mask(first)));
    test_mask=mask;
    return test_fallback==1 ? VK_NULL_HANDLE : (VkRenderPass)(uintptr_t)1;
}
static int rp_start_with(VkRenderPass pass, const VkClearValue *values, uint32_t count) {
    CHECK(pass && count<=9);
    test_count=count;
    memcpy(test_values,values,count*sizeof *values);
    return test_fallback!=2;
}
#include "../gfx_vk_lab_clear.inc"

static void test_lab_clear_packets(void) {
    vtex a={.type=VK_IMAGE_TYPE_2D,.layers=1,.w=W,.h=H,.samples=1,.serial=1,.img=1,.fmt=VK_FORMAT_R8G8B8A8_UNORM};
    vtex b=a, z=a;
    b.serial=b.img=2;
    z.serial=z.img=3;
    z.fmt=VK_FORMAT_D32_SFLOAT_S8_UINT;
    z.aspect=VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
    P.key.ncolor=R.rt.n=3;
    P.w=W; P.h=H;
    P.cv[0]=R.rt.color[0]=&a; P.cv[2]=R.rt.color[2]=&b; P.dv=R.rt.depth=&z;
    P.key.color[0]=P.key.color[2]=a.fmt; P.key.depth=z.fmt;
    const p_clear_color first={.index=0,.mask=15,.rgba={1,0,0,1}};
    struct {
        op_hdr c; p_clear_color color;
        op_hdr d; p_clear_ds ds;
        op_hdr end;
    } list={
        {OP_CLEAR_COLOR,sizeof(op_hdr)+sizeof(p_clear_color)}, {2,15,{0,1,0,1}},
        {OP_CLEAR_DS,sizeof(op_hdr)+sizeof(p_clear_ds)}, {0.25f,1,23,255},
        {OP_END,sizeof(op_hdr)}
    };
    const uint8_t *start=(const uint8_t *)&list;
    lab_clear_tail tail={start,0};
    for (test_fallback=1; test_fallback<=2; ++test_fallback) {
        CHECK(!lab_clear_group(&tail,1,&first,NULL));
        CHECK(!tail.absorbed && tail.next==start && !P.dwrote);
    }
    test_fallback=0;
    CHECK(lab_clear_group(&tail,1,&first,NULL));
    CHECK(tail.absorbed==2 && tail.next==(const uint8_t *)&list.end && P.dwrote);
    CHECK(test_mask==(5u|LC_DS_BITS) && test_count==3);
    CHECK(test_values[0].color.float32[0]==1 && test_values[1].color.float32[1]==1);
    CHECK(test_values[2].depthStencil.depth==0.25f && test_values[2].depthStencil.stencil==23);
    CHECK(g_lab_clear.groups==1 && g_lab_clear.folded==2 && g_lab_clear.fallback==2);
    tail=(lab_clear_tail){start,0};
    list.c.op=OP_BARRIER;
    CHECK(!lab_clear_group(&tail,1,&first,NULL));
    list.c.op=OP_CLEAR_COLOR;
    list.color.mask=7;
    CHECK(!lab_clear_group(&tail,1,&first,NULL));
    list.color.mask=15;
    b.img=a.img;
    CHECK(!lab_clear_group(&tail,1,&first,NULL));
    b.img=2;
    b.layers=2;
    CHECK(!lab_clear_group(&tail,1,&first,NULL));
    b.layers=1;
    CHECK(!tail.absorbed && tail.next==start);
    list.ds.stencil_mask=3;
    P.dwrote=0;
    CHECK(lab_clear_group(&tail,1,&first,NULL));
    CHECK(tail.absorbed==1 && tail.next==(const uint8_t *)&list.d && !P.dwrote);
    CHECK(test_mask==5 && test_count==2);
}
