#define _POSIX_C_SOURCE 200809L
#include "../scene_lab.h"
#include <stdio.h>
#include <assert.h>

int main(int argc, char **argv) {
    assert(argc==2 && strlen(argv[1])==1);
    char m=argv[1][0];
    assert(lab_mode()==m);
    assert(lab_gpu_enabled()==(m=='C'||m=='E'));
    assert(lab_pool_enabled()==(m=='D'||m=='E'));
    assert(lab_direct(m,0)==(m=='B'||m=='E'));
    assert(lab_direct(m,1)==(m=='B'));
    assert(lab_parse(NULL)=='A' && lab_parse("")=='A' && lab_parse("E1")=='A');
    assert(lab_parse("F")=='A' && lab_parse("d")=='A');
    assert(lab_surface(4,1,8,32u<<20));
    assert(!lab_surface(4,2,8,32u<<20) && !lab_surface(4,1,7,32u<<20));
    assert(!lab_surface(1,1,8,32u<<20) && !lab_surface(4,1,8,123));
    assert(!setenv("DM_LAB_PROFILE","1234Ac79",1));
    assert(!strcmp(lab_profile(),"1234Ac79"));
    assert(!setenv("DM_LAB_PROFILE","1234=789",1));
    assert(!strcmp(lab_profile(),"0"));
    lab_totals a={0};
    for (int i=0;i<5;i++) assert(!lab_append(&a,0,1,1,1,1,1,1,1));
    assert(!lab_append(&a,1,5000000000ull,9,1,9,1,1,9));
    assert(lab_append(&a,1,5000000000ull,140,5,500,1,3,100));
    assert(!lab_append(&a,0,9,9,9,9,0,9,9));
    assert(!lab_append(&a,1,100,100,1,1,1,1,1));
    assert(lab_append(&a,1,5000000000ull,150,0,300,1,2,200));
    assert(a.windows==2 && a.valid && a.ns==10000000000ull && a.frames==290);
    assert(a.over50==5 && a.peak==500 && a.display_over50==5 && a.display_peak==200);
    assert(lab_append(&a,1,5000000000ull,146,3,30,0,1,1) && !a.valid);
    printf("PASS scene lab %c, eligibility, menu exclusion and measured intervals\n",m);
    return 0;
}
