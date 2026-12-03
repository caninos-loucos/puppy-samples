#ifndef ATB1113_CENTRAL_TEST_H
#define ATB1113_CENTRAL_TEST_H
#include <stdbool.h>
struct atb_event;
void atb_central_test_run(void);
bool atb_central_test_event(const struct atb_event *event);
#endif
