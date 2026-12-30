// Under nq_mu only. The common case is one CPU client waiting for one
// specific logical receipt. Never dereference these tokens. A second
// waiter or an unbound sync disables filtering until a new sole wait.
#pragma once
#include <stdint.h>
typedef struct { uintptr_t receipt, sync; } nq_filter;
static inline nq_filter nq_filter_begin(unsigned clients, uintptr_t receipt, uintptr_t sync) {
    return clients ? (nq_filter){0} : (nq_filter){receipt,sync};
}
static inline void nq_filter_rebind(nq_filter *f, uintptr_t sync, uintptr_t receipt) {
    if (sync && f->sync == sync) f->receipt=receipt;
}
static inline int nq_filter_skip(nq_filter f, unsigned clients, uintptr_t published) {
    return clients==1 && f.receipt && published && published!=f.receipt;
}
