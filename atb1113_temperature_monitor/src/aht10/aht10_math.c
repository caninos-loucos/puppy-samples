#include "aht10.h"
#include <errno.h>
int aht10_decode(const uint8_t data[6], struct aht10_reading *out)
{
 if(!data||!out)return -EINVAL;
 if(data[0]&0x80)return -EBUSY;
 if(!(data[0]&0x08))return -EIO;
 uint32_t h=((uint32_t)data[1]<<12)|((uint32_t)data[2]<<4)|(data[3]>>4);
 uint32_t t=((uint32_t)(data[3]&15)<<16)|((uint32_t)data[4]<<8)|data[5];
 out->humidity_centi=(uint16_t)(((uint64_t)h*10000u+524288u)/1048576u);
 out->temperature_centi=(int16_t)(((int64_t)t*20000+524288)/1048576-5000);
 if(out->humidity_centi>10000u)return -ERANGE;
 return 0;
}
