#include "aht10.h"
#include <errno.h>
#include <zephyr/device.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/kernel.h>
#define AHT10_ADDR 0x38
int aht10_init(const struct device *bus)
{
 if(!bus || !device_is_ready(bus))return -ENODEV;
 k_msleep(40);
 uint8_t status=0;int rc=i2c_read(bus,&status,1,AHT10_ADDR);
 if(rc)return rc;
 if(!(status&0x08)){
  const uint8_t init[]={0xe1,0x08,0x00};
  rc=i2c_write(bus,init,sizeof(init),AHT10_ADDR);if(rc)return rc;
  k_msleep(10);rc=i2c_read(bus,&status,1,AHT10_ADDR);
  if(rc)return rc;
  if(!(status&0x08))return -EIO;
 }
 return 0;
}
int aht10_read(const struct device *bus, struct aht10_reading *out)
{
 if(!bus || !out)return -EINVAL;
 const uint8_t trigger[]={0xac,0x33,0x00};
 int rc=i2c_write(bus,trigger,sizeof(trigger),AHT10_ADDR);if(rc)return rc;
 k_msleep(80);
 uint8_t data[6];
 for(unsigned attempt=0;attempt<5;attempt++){
  rc=i2c_read(bus,data,sizeof(data),AHT10_ADDR);if(rc)return rc;
  rc=aht10_decode(data,out);
  if(rc!=-EBUSY)return rc;
  k_msleep(10);
 }
 return -ETIMEDOUT;
}
