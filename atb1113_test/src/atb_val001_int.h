#ifndef ATB_VAL001_INT_H
#define ATB_VAL001_INT_H
#include <stdbool.h>
struct atb_event;
bool atb_val001_int_event(const struct atb_event *event);
void atb_val001_int_run(void);
#endif
