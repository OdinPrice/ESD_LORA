#ifndef INC_TMP102_H_
#define INC_TMP102_H_

#include "stm32f4xx_hal.h"
#include <stdint.h>

/* Default TMP102 7-bit I2C address */
#define TMP102_I2C_ADDR_7BIT    0x48U

/* TMP102 register addresses */
#define TMP102_REG_TEMPERATURE  0x00U
#define TMP102_REG_CONFIGURATION 0x01U

/* I2C timeout */
#define TMP102_TIMEOUT          100U

typedef struct
{
    I2C_HandleTypeDef *hi2c;
    uint16_t address;
} TMP102_t;

/* Driver functions */
HAL_StatusTypeDef TMP102_Init(TMP102_t *sensor,
                              I2C_HandleTypeDef *hi2c,
                              uint8_t address_7bit);

HAL_StatusTypeDef TMP102_ReadRaw(TMP102_t *sensor,
                                 int16_t *raw_temperature);

HAL_StatusTypeDef TMP102_ReadTemperatureC(TMP102_t *sensor,
                                          float *temperature_c);

/* Optional I2C scanner */
uint8_t TMP102_ScanI2C(I2C_HandleTypeDef *hi2c,
                       uint8_t *found_addresses,
                       uint8_t max_devices);

#endif
