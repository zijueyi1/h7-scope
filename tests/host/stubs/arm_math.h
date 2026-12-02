/* Minimal CMSIS-DSP stub header for host-side DSP unit tests. */
#ifndef HOST_STUB_ARM_MATH_H
#define HOST_STUB_ARM_MATH_H

#include <stdint.h>

typedef float float32_t;

typedef enum {
    ARM_MATH_SUCCESS        =  0,
    ARM_MATH_ARGUMENT_ERROR = -1
} arm_status;

typedef struct {
    uint16_t fftLenRFFT;
} arm_rfft_fast_instance_f32;

arm_status arm_rfft_fast_init_f32(arm_rfft_fast_instance_f32 *S, uint16_t fftLen);
void arm_rfft_fast_f32(arm_rfft_fast_instance_f32 *S, float32_t *p, float32_t *pOut, uint8_t ifftFlag);
void arm_cmplx_mag_f32(const float32_t *pSrc, float32_t *pDst, uint32_t numSamples);

#endif /* HOST_STUB_ARM_MATH_H */
