#ifndef INC_BMA400_H_
#define INC_BMA400_H_

#include "stm32f4xx_hal.h"
#include <stdint.h>

/* BMA400 register addresses */
#define BMA400_REG_CHIP_ID       0x00U
#define BMA400_REG_ACC_X_LSB     0x04U
#define BMA400_REG_ACC_CONFIG0   0x19U
#define BMA400_REG_ACC_CONFIG1   0x1AU

/* Expected chip ID */
#define BMA400_CHIP_ID           0x90U

/* Default configuration */
#define BMA400_RANGE_G           2U
#define BMA400_ODR_HZ            100U
#define BMA400_OSR               3U

#define BMA400_LSB_PER_G         1024.0f
#define BMA400_STANDARD_GRAVITY  9.80665f

#define BMA400_SPI_TIMEOUT       100U

/* Accelerometer output structure */
typedef struct
{
    int16_t x_raw;
    int16_t y_raw;
    int16_t z_raw;

    float x_g;
    float y_g;
    float z_g;

    float x_ms2;
    float y_ms2;
    float z_ms2;

} BMA400_AccelData_t;

/* Sensor structure */
typedef struct
{
    SPI_HandleTypeDef *hspi;

    GPIO_TypeDef *CS_Port;
    uint16_t CS_Pin;

    uint8_t chip_id;

} BMA400_t;

/* Driver functions */

HAL_StatusTypeDef BMA400_Init(BMA400_t *sensor,
                              SPI_HandleTypeDef *hspi,
                              GPIO_TypeDef *CS_Port,
                              uint16_t CS_Pin);

HAL_StatusTypeDef BMA400_ReadReg(BMA400_t *sensor,
                                 uint8_t reg,
                                 uint8_t *data);

HAL_StatusTypeDef BMA400_WriteReg(BMA400_t *sensor,
                                  uint8_t reg,
                                  uint8_t data);

HAL_StatusTypeDef BMA400_ReadAcceleration(BMA400_t *sensor,
                                          BMA400_AccelData_t *accel);

#endif /* INC_BMA400_H_ */
