/*
 * Application tasks.
 *
 * Three of them, in the order data flows: capture reports which chunk finished,
 * dsp turns a chunk into snapshots, idle turns snapshots into frames. The
 * priorities follow the deadlines: capture must wake before the DMA wraps again,
 * dsp must finish before the next chunk arrives, and idle is whatever bandwidth
 * the link has left.
 */
#ifndef APP_TASKS_H
#define APP_TASKS_H

#include "FreeRTOS.h"
#include "cmsis_os2.h"

/* Create the primitives and the three threads. Called by main() after the
 * kernel is initialised and before it is started: everything a task needs must
 * exist before the first one runs. */
void app_boot(void);

/* The three entry points, as FreeRTOS wants them. Created by app_boot(). */
void task_capture(void *argument);
void task_dsp(void *argument);
void task_idle(void *argument);

/* Queue and semaphore the capture path waits on. Created by main() before the
 * scheduler starts; the tasks assume they exist. */
extern osSemaphoreId_t adcDataSemaphore;
extern osMessageQueueId_t adcQueue;

/* Sample rate measured by task_idle from the DMA wrap count, in Hz. Zero until
 * the first full measurement window has elapsed. */
extern volatile uint32_t measured_sample_rate;

#endif /* APP_TASKS_H */
