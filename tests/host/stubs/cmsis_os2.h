/* Minimal CMSIS-RTOS2 stub header for host-side unit tests. */
#ifndef HOST_STUB_CMSIS_OS2_H
#define HOST_STUB_CMSIS_OS2_H

#include <stdint.h>

typedef void *osSemaphoreId_t;
typedef void *osMessageQueueId_t;

uint32_t osKernelGetTickCount(void);

#endif /* HOST_STUB_CMSIS_OS2_H */
