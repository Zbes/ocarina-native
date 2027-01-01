#include "../page_yield.h"
#include <assert.h>
#include <stdio.h>
int main(void) {
    page_yield cold={0}, useful={0}, waiting={0};
    for (unsigned i=0;i<32;++i) {
        assert(page_allow(&cold,0,12,0,0));
        assert(page_allow(&useful,i,12,i/4,0));
        assert(page_allow(&waiting,i,12,0,i/4));
    }
    assert(page_allow(&cold,11,12,0,0)); // full grace for a burst
    for (unsigned i=0;i<16;++i)
        assert(page_allow(&cold,12+i,12,i>=8,0)==((i&7)==7));
    assert(cold.skipped==14 && cold.reduced);
    assert(page_allow(&cold,30,12,2,0) && !cold.reduced);
    assert(page_allow(&useful,32,12,8,0) && !useful.reduced);
    assert(page_allow(&waiting,32,12,0,8) && !waiting.reduced);
    page_yield idle={0};
    unsigned issued=0;
    for (unsigned i=0;i<288;++i) issued+=page_allow(&idle,i,12,0,0);
    assert(issued==64 && idle.skipped==224);
    puts("PASS: speculative reads, grace, retry and recovery");
}
