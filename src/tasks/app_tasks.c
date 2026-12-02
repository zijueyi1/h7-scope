/*
 * The three application tasks, and the two primitives they share.
 *
 * Data flows in one direction and each task has exactly one job:
 *
 *   DMA ISR -> semaphore -> task_capture -> queue -> task_dsp -> snapshots
 *                                                          |
 *                                              task_idle -> frame -> USB
 *
 * Priorities keep the pipeline from starving downstream stages. task_capture,
 * task_dsp, and task_idle all share osPriorityNormal so FreeRTOS time-slicing
 * lets DSP drain the queue even when DMA interrupts arrive rapidly, and
 * task_capture uses a bounded queue-put timeout so backpressure yields CPU
 * straight to task_dsp instead of busy-looping at a higher priority and
 * freezing wave_snapshot / mag_snapshot.
 */

#include "app_tasks.h"

#include "main.h"
#include "acq_dma.h"
#include "dsp_fft.h"
#include "frame.h"
#include "usb_tx.h"
#include "usb_device.h"
#include "scope_config.h"

/* Bounded wait when the DSP queue is full: yields CPU immediately to task_dsp
 * under backpressure while still preventing a permanent stall if DSP wedges. */
#define kCapturePutTimeoutTicks 10U

/* Defined by the generated main.c: the BSP console handle. */
extern COM_InitTypeDef BspCOMInit;

osSemaphoreId_t adcDataSemaphore;
osMessageQueueId_t adcQueue;

volatile uint32_t measured_sample_rate = 0;

void task_capture(void *argument)
{
    chunk_id_t next_half = kChunkA;

    for (;;) {
        /* Sleeps until a DMA callback releases the semaphore. */
        if (osSemaphoreAcquire(adcDataSemaphore, osWaitForever) != osOK) {
            continue;
        }

        /* Publish which chunk just completed, blocking briefly if the DSP queue
         * is full so task_dsp can run, then flip parity for the next wrap. */
        (void)osMessageQueuePut(adcQueue, &next_half, 0U, kCapturePutTimeoutTicks);

        next_half = (next_half == kChunkA) ? kChunkB : kChunkA;
    }
}

void task_dsp(void *argument)
{
    chunk_id_t half;

    for (;;) {
        /* Sleeps until the capture task names a completed chunk. */
        if (osMessageQueueGet(adcQueue, &half, NULL, osWaitForever) != osOK) {
            continue;
        }
        dsp_process(acq_chunk(half));
    }
}

void task_idle(void *argument)
{
    /* The USB device is initialised here rather than in main() because the stack
     * needs the scheduler running before enumeration can be serviced. */
    MX_USB_DEVICE_Init();

    static uint32_t last_wraps = 0;
    static uint32_t last_tick = 0;

    /* Two seconds of settling: the ADC DMA has to be streaming before the wrap
     * count means anything, otherwise the first sample-rate estimate divides a
     * partial second by a full one. */
    osDelay(2000);

    for (;;) {
        uint32_t now = osKernelGetTickCount();
        if (now - last_tick >= 1000) {
            uint32_t wraps = acq_wrap_count();
            /* Deriving the rate from the wrap count rather than from a timer is
             * deliberate: it reports what the DMA actually delivered, including
             * overruns, instead of what the clock was configured to deliver. */
            measured_sample_rate = (wraps - last_wraps) * kAdcBufferSize;
            last_wraps = wraps;
            last_tick = now;
        }

        /* Frame rate is set by the delay, not by the link: if the link is slower
         * the frames are dropped and counted rather than queued. */
        usb_tx_frame(frame_build());

        HAL_GPIO_TogglePin(LED1_GPIO_PORT, LED1_PIN);

        osDelay(33);
    }
}

void app_boot(void)
{
    /* Depth 4 on the semaphore, not 1: a DMA callback can fire again before the
     * capture task has drained the previous release, and a counting semaphore
     * absorbs that burst instead of losing the second event. */
    adcDataSemaphore = osSemaphoreNew(4, 0, NULL);
    if (adcDataSemaphore == NULL) {
        Error_Handler();
    }

    /* Depth 8 covers several chunks in flight so brief DSP jitter is absorbed
     * before task_capture hits bounded backpressure on osMessageQueuePut(). */
    adcQueue = osMessageQueueNew(8, sizeof(chunk_id_t), NULL);
    if (adcQueue == NULL) {
        Error_Handler();
    }

    static const osThreadAttr_t idle_attr = {
        .name       = "scope_idle",
        .stack_size = 256 * 4,
        .priority   = (osPriority_t)osPriorityNormal,
    };
    if (osThreadNew(task_idle, NULL, &idle_attr) == NULL) {
        Error_Handler();
    }

    /* Same priority as task_dsp so rapid DMA wakeups cannot preemptively starve
     * FFT processing and freeze the published snapshots. */
    static const osThreadAttr_t capture_attr = {
        .name       = "scope_capture",
        .stack_size = 1024,
        .priority   = (osPriority_t)osPriorityNormal,
    };
    if (osThreadNew(task_capture, NULL, &capture_attr) == NULL) {
        Error_Handler();
    }

    /* 4 KB because the RFFT working set and its call chain live on this stack;
     * this is the one stack size that will overflow if it is guessed low. */
    static const osThreadAttr_t dsp_attr = {
        .name       = "scope_dsp",
        .stack_size = 4096,
        .priority   = (osPriority_t)osPriorityNormal,
    };
    if (osThreadNew(task_dsp, NULL, &dsp_attr) == NULL) {
        Error_Handler();
    }

    /* Board bring-up that is not a peripheral this project uses: LEDs and the
     * user button come from the Nucleo BSP, and COM1 stays configured because a
     * debug console is the only way to see anything before USB enumerates. */
    BSP_LED_Init(LED_GREEN);
    BSP_LED_Init(LED_YELLOW);
    BSP_LED_Init(LED_RED);
    BSP_PB_Init(BUTTON_USER, BUTTON_MODE_EXTI);

    BspCOMInit.BaudRate   = 115200;
    BspCOMInit.WordLength = COM_WORDLENGTH_8B;
    BspCOMInit.StopBits   = COM_STOPBITS_1;
    BspCOMInit.Parity     = COM_PARITY_NONE;
    BspCOMInit.HwFlowCtl  = COM_HWCONTROL_NONE;
    if (BSP_COM_Init(COM1, &BspCOMInit) != BSP_ERROR_NONE) {
        Error_Handler();
    }
}
