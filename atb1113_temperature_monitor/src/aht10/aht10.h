#ifndef APP_AHT10_H
#define APP_AHT10_H
#include <stdint.h>
struct device;
struct aht10_reading { int16_t temperature_centi; uint16_t humidity_centi; };
int aht10_init(const struct device *bus);
int aht10_read(const struct device *bus, struct aht10_reading *out);
int aht10_decode(const uint8_t data[6], struct aht10_reading *out);
#endif
