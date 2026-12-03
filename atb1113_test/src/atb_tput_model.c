#include "atb_tput_model.h"
#include <string.h>
uint32_t tp_u32(const uint8_t *p)
{
    return p[0] | ((uint32_t)p[1]<<8) | ((uint32_t)p[2]<<16) | ((uint32_t)p[3]<<24);
}
void tp_put32(uint8_t *p, uint32_t v)
{
    for (unsigned i=0; i<4; ++i) { p[i]=(uint8_t)(v>>(8*i)); }
}
uint32_t tp_b4_start_meta(uint16_t size,uint16_t pace_interval_ms)
{
    return (uint32_t)size|((uint32_t)pace_interval_ms<<16);
}
uint16_t tp_b4_start_size(uint32_t packed) { return (uint16_t)packed; }
uint16_t tp_b4_start_pace(uint32_t packed) { return (uint16_t)(packed>>16); }
void tp_packet(uint8_t *p, size_t n, uint8_t kind, uint32_t run, uint32_t seq)
{
    if (n < TP_HEADER) { return; }
    p[0]='P'; p[1]='T'; p[2]=1; p[3]=kind;
    tp_put32(p+4,run); tp_put32(p+8,seq);
    for (size_t i=TP_HEADER; i<n; ++i) { p[i]=(uint8_t)(seq+i); }
}
bool tp_matches(const uint8_t *p, size_t n, uint32_t run)
{
    return n>=TP_HEADER && p[0]=='P' && p[1]=='T' && p[2]==1 && tp_u32(p+4)==run;
}
void tp_rx_init(struct tp_rx *s, uint32_t run, uint16_t size)
{
    memset(s,0,sizeof(*s)); s->run=run; s->size=size;
}
void tp_rx_data(struct tp_rx *s, const uint8_t *p, size_t n)
{
    if (!tp_matches(p,n,s->run) || p[3]!=TP_DATA || n!=s->size) { ++s->invalid; return; }
    uint32_t seq=tp_u32(p+8);
    if (seq>=TP_LIMIT) { ++s->invalid; return; }
    for (size_t i=TP_HEADER; i<n; ++i) {
        if (p[i]!=(uint8_t)(seq+i)) { ++s->invalid; return; }
    }
    uint8_t mask=(uint8_t)(1u<<(seq%8));
    if (s->seen[seq/8]&mask) { ++s->duplicates; return; }
    s->seen[seq/8]|=mask;
    if (s->unique && seq<s->highest) { ++s->reordered; }
    if (!s->unique || seq>s->highest) { s->highest=seq; }
    ++s->unique;
}
uint32_t tp_missing(const struct tp_rx *s, uint32_t expected)
{
    uint32_t present=0;
    if (expected>TP_LIMIT) { return UINT32_MAX; }
    for (uint32_t i=0; i<expected; ++i) { present+=(s->seen[i/8]>>(i%8))&1u; }
    return expected-present;
}
uint64_t tp_rate(uint64_t bytes, uint32_t ms)
{
    return ms ? bytes*1000/ms : 0;
}
