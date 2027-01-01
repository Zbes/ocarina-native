#include "../pool_budget.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    const size_t m = 1u << 20, chunk = 2*m;
    assert(pool_lab_limit(2303, 0, 1, 256*m, 0, 0)==0);
    assert(pool_lab_limit(2304, 0, 1, 256*m, 0, 0)==256*m);
    assert(pool_lab_limit(2304, 1, 1, 256*m, 0, 0)==0);
    assert(pool_lab_limit(4096, 0, 0, 256*m, 0, 0)==0);
    assert(pool_lab_limit(4096, 0, 1, 512*m, 0, 0)==256*m);
    assert(pool_lab_limit(4096, 0, 1, 128*m, 0, 0)==128*m);
    assert(pool_lab_limit(4096, 0, 1, 256*m, 32*m, 32*m)==0);
    assert(pool_lab_limit(4096, 0, 1, 256*m, 32*m, 31*m)==0);
    assert(pool_lab_limit(4096, 0, 1, 256*m, 32*m, 95*m)==0);
    assert(pool_lab_limit(4096, 0, 1, 256*m, 32*m, 96*m)==32*m);
    assert(pool_lab_limit(4096, 0, 1, 256*m, 32*m, 480*m)==224*m);

    // Pointer and following chunk are compulsory. Another prior binding
    // and a refused chunk are never joined into the speculative range.
    uint8_t state[128]={0};
    state[2]=state[3]=1;
    state[6]=2;
    state[123]=3;
    pool_lab_run r=pool_lab_largest(state,128,sizeof state*chunk,chunk,256*m);
    assert(r.begin==7 && r.end==123 && r.bytes==232*m);
    assert(!pool_lab_largest(state,128,sizeof state*chunk,chunk,r.bytes-1).bytes);
    state[100]=1;
    r=pool_lab_largest(state,128,sizeof state*chunk,chunk,256*m);
    assert(r.begin==7 && r.end==100 && r.bytes==93*chunk);

    // Exact byte length of an odd final piece, never rounded up.
    memset(state,0,sizeof state);
    state[0]=1;
    r=pool_lab_largest(state,128,255*m,chunk,256*m);
    assert(r.begin==1 && r.end==128 && r.bytes==253*m);
    assert(!pool_lab_largest(state,128,254*m,chunk,256*m).bytes);
    assert(!pool_lab_largest(state,128,256*m+1,chunk,256*m).bytes);
    assert(!pool_lab_largest(state,16,32*m,chunk,256*m).bytes);
    assert(!pool_lab_largest(NULL,128,256*m,chunk,256*m).bytes);
    assert(!pool_lab_largest(state,128,256*m,0,256*m).bytes);
    assert(!pool_lab_largest(state,513,513*chunk,chunk,256*m).bytes);
    memset(state,2,sizeof state);
    assert(!pool_lab_largest(state,128,256*m,chunk,256*m).bytes);
    puts("PASS: proactive pool range, exact final bytes, pressure and live allocation headroom");
    return 0;
}
