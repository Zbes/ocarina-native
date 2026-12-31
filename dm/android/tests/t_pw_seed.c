#include "../pw_seed.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    pw_marker a = {.magic=0x32535750u, .host=42, .id=10, .abi=PW_SEED_ABI, .generation=5,
                   .vendor=0x5143, .device=830, .driver=77, .pool=33792, .count=2,
                   .uuid={1, 2, 3}, .settings=9, .sizes={1024, 2048}};
    pw_marker b = a;
    assert(pw_accept(&a,&b,1,1) == PW_SAME);
    b.host++;
    b.sizes[1]++;
    assert(pw_accept(&a,&b,1,1) == PW_COMPATIBLE);
    assert(pw_accept(&a,&b,1,0) == PW_REFRESH);
    assert(pw_accept(&a,&b,0,1) == PW_COLD);
#define CHECK(field, action) do { b=a; b.field++; assert(pw_accept(&a,&b,1,1)==action); } while (0)
    CHECK(magic,PW_COLD); CHECK(id,PW_COLD); CHECK(generation,PW_COLD);
    CHECK(abi,PW_REFRESH); CHECK(settings,PW_REFRESH); CHECK(pool,PW_REFRESH);
    CHECK(vendor,PW_COLD); CHECK(device,PW_COLD); CHECK(driver,PW_COLD);
    CHECK(uuid[15],PW_COLD); CHECK(count,PW_COLD);
#undef CHECK
    b=a; b.sizes[0]--;
    assert(pw_accept(&a,&b,1,1)==PW_COLD);
    b=a; b.sizes[1]=0;
    assert(pw_accept(&a,&b,1,1)==PW_COLD);
    assert(pw_fold(9, NULL)!=pw_fold(9,""));
    assert(pw_fold(9, "0")!=pw_fold(9,"1"));
    uint32_t data[10] = {32, 1, a.vendor, a.device};
    memcpy(data+4,a.uuid,16);
    assert(pw_driver_header(data,sizeof data,a.vendor,a.device,a.uuid));
    assert(!pw_driver_header(data,32,a.vendor,a.device,a.uuid));
    assert(!pw_driver_header(data,sizeof data,1,a.device,a.uuid));
    data[4]++;
    assert(!pw_driver_header(data,sizeof data,a.vendor,a.device,a.uuid));
    assert(pw_fast_hit(1,0,500000,1,0,0));
    assert(!pw_fast_hit(1,0,1000000,1,0,0));
    assert(!pw_fast_hit(1,1,500000,1,0,0));
    assert(!pw_fast_hit(0,0,500000,1,0,0));
    assert(!pw_fast_hit(1,0,500000,0,0,0));
    assert(!pw_fast_hit(1,0,500000,1,1,0));
    assert(!pw_fast_hit(1,0,500000,1,0,1));
    puts("PASS: compatible pipeline seeds, invalidation, driver headers and guarded fast hits");
    return 0;
}
