#ifndef ATB_TEST_TESTS_H
#define ATB_TEST_TESTS_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
struct atb_event;
void atb_events_pump(void);
int atb_console_line(char *text, size_t capacity);
uint32_t atb_prompt_number(const char *prompt, uint32_t fallback, uint32_t maximum);
void atb_test_run(unsigned int choice);
bool atb_test_service(uint32_t ms);
unsigned int atb_test_pending_jobs(void);
uint32_t atb_test_ble_init_event_count(void);
uint32_t atb_test_last_ble_init_generation(void);
void atb_val002_run(void);
void atb_val001_int_run(void);
bool atb_val001_int_event(const struct atb_event *event);
#endif
