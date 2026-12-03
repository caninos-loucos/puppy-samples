#ifndef PUPPY_COMMAND_DISPATCHER_H
#define PUPPY_COMMAND_DISPATCHER_H
#include "puppy_protocol.h"
#define PUPPY_CAP_PING (1u << 0)
#define PUPPY_CAP_INFO (1u << 1)
#define PUPPY_CAP_CAPS (1u << 2)
#define PUPPY_CAP_UART_IRQ (1u << 3)
#define PUPPY_CAP_CRC16 (1u << 4)
/* Advertise protocol support, not runtime readiness; query BLE_GET_STATE. */
#define PUPPY_CAP_BLE_PERIPHERAL (1u << 8)
#define PUPPY_CAP_BLE_DYNAMIC_NAME (1u << 21)
#define PUPPY_CAP_ASYNC_EVENTS (1u << 9)
#define PUPPY_CAP_DIAG (1u << 10)
#define PUPPY_CAP_ADC (1u << 12)
#define PUPPY_CAPABILITIES (0x00000f1fu | PUPPY_CAP_ADC | (1u<<13) | (1u<<14) | \
    (1u<<15) | (1u<<16) | (1u<<17) | (1u<<18) | (1u<<19) | (1u<<20) | PUPPY_CAP_BLE_DYNAMIC_NAME)
#endif
