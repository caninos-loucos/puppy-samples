#include "atb_b6_model.h"
#include <string.h>

static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1]<<8) | ((uint32_t)p[2]<<16) | ((uint32_t)p[3]<<24);
}
static void put32(uint8_t *p, uint32_t v) {
    p[0]=(uint8_t)v; p[1]=(uint8_t)(v>>8); p[2]=(uint8_t)(v>>16); p[3]=(uint8_t)(v>>24);
}
uint16_t b6_crc16(const uint8_t *data,size_t length) {
    uint16_t crc=0xffffu;
    for(size_t i=0;i<length;i++){
        crc^=data[i];
        for(unsigned bit=0;bit<8;bit++)crc=(uint16_t)((crc&1u)?((crc>>1)^0xa001u):(crc>>1));
    }
    return crc;
}
size_t b6_encode_fragment(uint8_t *out,size_t capacity,uint32_t run,
    uint32_t packet_sequence,uint8_t channel,uint32_t block_sequence,
    uint32_t first_slot,uint8_t fragment_index,uint8_t fragment_count,
    uint8_t sample_offset,uint8_t block_count,const struct b6_sample *samples,
    uint8_t sample_count) {
    size_t length=B6_HEADER_SIZE+B6_META_SIZE+(size_t)sample_count*B6_SAMPLE_SIZE+B6_CRC_SIZE;
    if(!out || !samples || !run || channel>5 || !fragment_count ||
       fragment_index>=fragment_count || !block_count || block_count>B6_MAX_BLOCK_SAMPLES ||
       !sample_count || sample_count>B6_MAX_SAMPLES_PER_PACKET ||
       sample_offset>=block_count || sample_count>block_count-sample_offset ||
       capacity<length || length>B6_MAX_PACKET_SIZE)return 0;
    memset(out,0,length);
    out[0]='P';out[1]='T';out[2]=1;out[3]=4;
    put32(out+4,run);put32(out+8,packet_sequence);
    out[12]=channel;out[13]=fragment_index;out[14]=fragment_count;
    out[15]=sample_offset;out[16]=block_count;out[17]=0;
    put32(out+18,block_sequence);put32(out+22,first_slot);
    size_t offset=B6_HEADER_SIZE+B6_META_SIZE;
    for(unsigned i=0;i<sample_count;i++){
        put32(out+offset,samples[i].slot);out[offset+4]=(uint8_t)samples[i].raw;
        out[offset+5]=(uint8_t)(samples[i].raw>>8);offset+=B6_SAMPLE_SIZE;
    }
    uint16_t crc=b6_crc16(out,length-B6_CRC_SIZE);
    out[length-2]=(uint8_t)crc;out[length-1]=(uint8_t)(crc>>8);
    return length;
}
bool b6_validate_fragment(const uint8_t *p,size_t length,uint32_t run,uint8_t channel,
    uint32_t *packet_sequence,uint32_t *block_sequence,uint32_t *first_slot,
    uint8_t *fragment_index,uint8_t *fragment_count,uint8_t *sample_offset,
    uint8_t *block_count,struct b6_sample *samples,uint8_t sample_capacity,
    uint8_t *sample_count) {
    if(!p || length<B6_MIN_PACKET_SIZE || length>B6_MAX_PACKET_SIZE ||
       (length-B6_HEADER_SIZE-B6_META_SIZE-B6_CRC_SIZE)%B6_SAMPLE_SIZE ||
       p[0]!='P' || p[1]!='T' || p[2]!=1 || p[3]!=4 || get32(p+4)!=run ||
       p[12]!=channel || p[17]!=0)return false;
    uint16_t expected=(uint16_t)p[length-2]|((uint16_t)p[length-1]<<8);
    if(b6_crc16(p,length-2)!=expected)return false;
    uint8_t count=(uint8_t)((length-B6_HEADER_SIZE-B6_META_SIZE-B6_CRC_SIZE)/B6_SAMPLE_SIZE);
    uint8_t fc=p[14],fi=p[13],off=p[15],total=p[16];
    if(!fc || fi>=fc || !total || total>B6_MAX_BLOCK_SAMPLES || !count ||
       count>B6_MAX_SAMPLES_PER_PACKET || off>=total || count>total-off ||
       sample_capacity<count || !samples)return false;
    if(packet_sequence)*packet_sequence=get32(p+8);
    if(block_sequence)*block_sequence=get32(p+18);
    if(first_slot)*first_slot=get32(p+22);
    if(fragment_index)*fragment_index=fi;
    if(fragment_count)*fragment_count=fc;
    if(sample_offset)*sample_offset=off;
    if(block_count)*block_count=total;
    if(sample_count)*sample_count=count;
    size_t pos=B6_HEADER_SIZE+B6_META_SIZE;
    for(unsigned i=0;i<count;i++){
        samples[i].slot=get32(p+pos);
        samples[i].raw=(uint16_t)p[pos+4]|((uint16_t)p[pos+5]<<8);
        if(i && samples[i].slot<=samples[i-1].slot)return false;
        pos+=B6_SAMPLE_SIZE;
    }
    if(off==0 && samples[0].slot!=get32(p+22))return false;
    return true;
}
