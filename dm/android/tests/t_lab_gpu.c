// No Vulkan or game assets needed. Check that copies form a partition
// of the complete array and that no prefix can be adopted.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../lab_gpu.h"

static void exercise(unsigned w, unsigned h, unsigned layers, unsigned texel, unsigned pad) {
    size_t pitch=(size_t)w*texel, stride=pitch*h;
    size_t total=stride*layers, span=(stride+pad)*layers;
    assert(lab_gpu_layout(w,h,layers,texel,stride,total,span,span));
    assert(!lab_gpu_layout(w,h,layers,texel,stride,total,span,span+1));
    assert(!lab_gpu_layout(w,h,layers,texel,stride+1,total,span,span));
    assert(!lab_gpu_layout(w,h,layers,texel,stride,total-1,span,span));
    assert(!lab_gpu_layout(w,h,layers,texel,stride,total,total-1,total-1));
    size_t offset=0;
    unsigned seen[8]={0};
    lab_gpu_rows r;
    uint8_t *src=malloc(total), *dst=calloc(total,1);
    assert(src && dst);
    for (size_t j=0;j<total;j++) src[j]=(uint8_t)(j^(j>>16));
    while (lab_gpu_next(offset,total,stride,pitch,&r)) {
        assert(!lab_gpu_complete(offset,total,span,span,0,0));
        assert(r.layer<layers && r.y==seen[r.layer]);
        assert(r.rows && r.y+r.rows<=h);
        assert(r.offset==offset && r.bytes==r.rows*pitch && r.bytes<=LAB_GPU_SLICE);
        memcpy(dst+r.layer*stride+r.y*pitch,src+r.offset,r.bytes);
        offset+=r.bytes;
        seen[r.layer]+=r.rows;
    }
    for (unsigned i=0;i<layers;i++) assert(seen[i]==h);
    assert(offset==total && !memcmp(src,dst,total));
    assert(lab_gpu_complete(offset,total,span,span,0,0));
    assert(!lab_gpu_complete(offset,total,span,span,1,0));
    assert(!lab_gpu_complete(offset,total,span,span,0,1));
    assert(!lab_gpu_complete(offset,total,span,span-1,0,0));
    free(src);
    free(dst);
}
int main(void) {
    exercise(1775,1175,8,2,43534);
    exercise(1800,1380,8,2,8112);
    exercise(1025,267,4,4,0);
    exercise(107,23,2,1,123);
    lab_gpu_rows r;
    assert(!lab_gpu_next(1,32,16,4,&r));
    assert(!lab_gpu_next(0,32,16,0,&r));
    assert(!lab_gpu_next(0,32,0,4,&r));
    assert(!lab_gpu_next(0,32,16,3,&r));
    assert(!lab_gpu_next(0,31,16,4,&r));
    assert(!lab_gpu_next(0,LAB_GPU_MAX+16,16,4,&r));
    assert(!lab_gpu_layout(UINT32_MAX,UINT32_MAX,8,4,1,8,8,8));
    assert(!lab_gpu_layout(4,4,1,4,64,64,64,64));
    assert(!lab_gpu_layout(4,4,9,4,64,576,576,576));
    assert(!lab_gpu_layout(4,4,8,3,48,384,384,384));
    puts("PASS: private GPU array rows, alignment, completion and fallback");
    return 0;
}
