#ifndef ATB_THROUGHPUT_H
#define ATB_THROUGHPUT_H
#include "atb1113.h"
bool atb_throughput_event(const struct atb_event *event);
void atb_throughput_run(bool transmit, bool b3_config);
#endif
