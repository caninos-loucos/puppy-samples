#include "atb_tput_model.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static struct tp_rx rx;
int main(void)
{
    uint8_t p[62];
    uint32_t b4meta=tp_b4_start_meta(62,60000);
    assert(tp_b4_start_size(b4meta)==62 && tp_b4_start_pace(b4meta)==60000);
    assert(tp_b4_start_meta(13,0)==13);
    tp_rx_init(&rx,0x12345678,20);
    tp_packet(p,20,TP_DATA,rx.run,0);
    const uint8_t expected[]={80,84,1,4,0x78,0x56,0x34,0x12,0,0,0,0,12,13,14,15,16,17,18,19};
    assert(!memcmp(p,expected,20));
    tp_rx_data(&rx,p,20); tp_rx_data(&rx,p,20);
    assert(rx.unique==1 && rx.duplicates==1);
    tp_packet(p,20,TP_DATA,rx.run,2); tp_rx_data(&rx,p,20);
    tp_packet(p,20,TP_DATA,rx.run,1); tp_rx_data(&rx,p,20);
    assert(rx.unique==3 && rx.reordered==1 && tp_missing(&rx,4)==1);
    p[19]^=1; tp_rx_data(&rx,p,20); assert(rx.invalid==1);
    tp_packet(p,20,TP_DATA,rx.run+1,4); tp_rx_data(&rx,p,20); assert(rx.invalid==2);
    tp_packet(p,20,TP_DATA,rx.run,65535); tp_rx_data(&rx,p,20); assert(rx.invalid==3);
    tp_rx_data(&rx,p,11); assert(rx.invalid==4);
    assert(tp_missing(&rx,65536)==UINT32_MAX);
    assert(tp_rate(60000,30000)==2000 && tp_rate(60000,0)==0);
    assert(tp_rate(4000000000ULL,1000)==4000000000ULL);
    for (unsigned size=13;size<=62;++size) {
        tp_rx_init(&rx,7,size);
        for (unsigned seq=0;seq<65535;++seq) {
            tp_packet(p,size,TP_DATA,7,seq); tp_rx_data(&rx,p,size);
        }
        assert(rx.unique==65535 && !rx.invalid && !rx.duplicates && !tp_missing(&rx,65535));
    }
    puts("PASS: throughput codec, numbered payloads, sizes 13..62, all 65535 sequences, duplicate/loss/order/corruption/run validation and rate arithmetic");
}
