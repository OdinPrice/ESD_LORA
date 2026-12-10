#include "bma400.h"

/*
 * Read a single register.
 *
 * BMA400 SPI read:
 * 1. Set bit 7 of register address.
 * 2. Transmit register address.
 * 3. Receive two bytes.
 * 4. Discard first byte (dummy byte).
 * 5. Second byte is register data.
 */

HAL_StatusTypeDef BMA400_ReadReg(BMA400_t *sensor,
                                 uint8_t reg,
                                 uint8_t *data)
{
    uint8_t address;
    uint8_t rxData[2];

    HAL_StatusTypeDef status;

    if (sensor == NULL || sensor->hspi == NULL ||
        sensor->CS_Port == NULL || data == NULL)
    {
        return HAL_ERROR;
    }

    address = reg | 0x80U;

    HAL_GPIO_WritePin(sensor->CS_Port,
                      sensor->CS_Pin,
                      GPIO_PIN_RESET);

    status = HAL_SPI_Transmit(sensor->hspi,
                              &address,
                              1,
                              BMA400_SPI_TIMEOUT);

    if (status == HAL_OK)
    {
        status = HAL_SPI_Receive(sensor->hspi,
                                 rxData,
                                 2,
                                 BMA400_SPI_TIMEOUT);
    }

    HAL_GPIO_WritePin(sensor->CS_Port,
                      sensor->CS_Pin,
                      GPIO_PIN_SET);

    if (status == HAL_OK)
    {
        *data = rxData[1];
    }

    return status;
}


/*
 * Write a single register.
 *
 * Bit 7 = 0 indicates a write operation.
 */

HAL_StatusTypeDef BMA400_WriteReg(BMA400_t *sensor,
                                  uint8_t reg,
                                  uint8_t data)
{
    uint8_t txData[2];

    HAL_StatusTypeDef status;

    if (sensor == NULL || sensor->hspi == NULL ||
        sensor->CS_Port == NULL)
    {
        return HAL_ERROR;
    }

    txData[0] = reg & 0x7FU;
    txData[1] = data;

    HAL_GPIO_WritePin(sensor->CS_Port,
                      sensor->CS_Pin,
                      GPIO_PIN_RESET);

    status = HAL_SPI_Transmit(sensor->hspi,
                              txData,
                              2,
                              BMA400_SPI_TIMEOUT);

    HAL_GPIO_WritePin(sensor->CS_Port,
                      sensor->CS_Pin,
                      GPIO_PIN_SET);

    return status;
}


/*
 * Convert a 12-bit two's-complement value to signed int16.
 */

static int16_t BMA400_ConvertRaw(uint8_t lsb, uint8_t msb)
{
    uint16_t value;

    value = ((uint16_t)(msb & 0x0FU) << 8) | lsb;

    if (value & 0x0800U)
    {
        value |= 0xF000U;
    }

    return (int16_t)value;
}


/*
 * Initialize BMA400.
 *
 * Default configuration:
 * - Normal mode
 * - +/- 2g range
 * - 100 Hz output data rate
 * - OSR = 3
 */

HAL_StatusTypeDef BMA400_Init(BMA400_t *sensor,
                              SPI_HandleTypeDef *hspi,
                              GPIO_TypeDef *CS_Port,
                              uint16_t CS_Pin)
{
    HAL_StatusTypeDef status;

    uint8_t dummy_id;
    uint8_t config0;
    uint8_t config1;

    if (sensor == NULL || hspi == NULL || CS_Port == NULL)
    {
        return HAL_ERROR;
    }

    sensor->hspi = hspi;
    sensor->CS_Port = CS_Port;
    sensor->CS_Pin = CS_Pin;
    sensor->chip_id = 0;

    /* Deselect sensor */
    HAL_GPIO_WritePin(CS_Port, CS_Pin, GPIO_PIN_SET);

    HAL_Delay(5);

    /*
     * First SPI read is intentionally discarded.
     * This causes the BMA400 to switch from I2C
     * interface mode to SPI interface mode.
     */
    status = BMA400_ReadReg(sensor,
                            BMA400_REG_CHIP_ID,
                            &dummy_id);

    if (status != HAL_OK)
        return status;

    /* Read actual chip ID */
    status = BMA400_ReadReg(sensor,
                            BMA400_REG_CHIP_ID,
                            &sensor->chip_id);

    if (status != HAL_OK)
        return status;

    if (sensor->chip_id != BMA400_CHIP_ID)
        return HAL_ERROR;

    /*
     * ACC_CONFIG1 = 0x38
     *
     * Bits 7:6 = 00 -> +/- 2g
     * Bits 5:4 = 11 -> OSR 3
     * Bits 3:0 = 08 -> 100 Hz
     */

    status = BMA400_WriteReg(sensor,
                             BMA400_REG_ACC_CONFIG1,
                             0x38U);

    if (status != HAL_OK)
        return status;

    /*
     * ACC_CONFIG0 = 0x02
     *
     * Bits 1:0 = 10 -> Normal mode
     */

    status = BMA400_WriteReg(sensor,
                             BMA400_REG_ACC_CONFIG0,
                             0x02U);

    if (status != HAL_OK)
        return status;

    /* Allow sensor to enter normal mode and produce data */
    HAL_Delay(30);

    /* Verify configuration registers */
    status = BMA400_ReadReg(sensor,
                            BMA400_REG_ACC_CONFIG0,
                            &config0);

    if (status != HAL_OK)
        return status;

    status = BMA400_ReadReg(sensor,
                            BMA400_REG_ACC_CONFIG1,
                            &config1);

    if (status != HAL_OK)
        return status;

    if ((config0 & 0x03U) != 0x02U ||
        config1 != 0x38U)
    {
        return HAL_ERROR;
    }

    return HAL_OK;
}


/*
 * Read X, Y and Z acceleration.
 *
 * All six acceleration registers are read in one burst
 * transaction to ensure a consistent measurement.
 *
 * SPI transaction:
 * 1 byte register address
 * 1 dummy byte
 * 6 acceleration data bytes
 */

HAL_StatusTypeDef BMA400_ReadAcceleration(BMA400_t *sensor,
                                          BMA400_AccelData_t *accel)
{
    uint8_t address;
    uint8_t rxData[7];

    HAL_StatusTypeDef status;

    if (sensor == NULL || sensor->hspi == NULL ||
        sensor->CS_Port == NULL || accel == NULL)
    {
        return HAL_ERROR;
    }

    /* Read command for register 0x04 */
    address = BMA400_REG_ACC_X_LSB | 0x80U;

    HAL_GPIO_WritePin(sensor->CS_Port,
                      sensor->CS_Pin,
                      GPIO_PIN_RESET);

    /* Send register address */
    status = HAL_SPI_Transmit(sensor->hspi,
                              &address,
                              1,
                              BMA400_SPI_TIMEOUT);

    if (status == HAL_OK)
    {
        /*
         * Receive 7 bytes:
         * rxData[0] = dummy
         * rxData[1] = X LSB
         * rxData[2] = X MSB
         * rxData[3] = Y LSB
         * rxData[4] = Y MSB
         * rxData[5] = Z LSB
         * rxData[6] = Z MSB
         */
        status = HAL_SPI_Receive(sensor->hspi,
                                 rxData,
                                 7,
                                 BMA400_SPI_TIMEOUT);
    }

    HAL_GPIO_WritePin(sensor->CS_Port,
                      sensor->CS_Pin,
                      GPIO_PIN_SET);

    if (status != HAL_OK)
        return status;

    /* Convert 12-bit raw acceleration values */
    accel->x_raw = BMA400_ConvertRaw(rxData[1], rxData[2]);
    accel->y_raw = BMA400_ConvertRaw(rxData[3], rxData[4]);
    accel->z_raw = BMA400_ConvertRaw(rxData[5], rxData[6]);

    /* Convert raw values into g */
    accel->x_g = (float)accel->x_raw / BMA400_LSB_PER_G;
    accel->y_g = (float)accel->y_raw / BMA400_LSB_PER_G;
    accel->z_g = (float)accel->z_raw / BMA400_LSB_PER_G;

    /* Convert g into m/s^2 */
    accel->x_ms2 = accel->x_g * BMA400_STANDARD_GRAVITY;
    accel->y_ms2 = accel->y_g * BMA400_STANDARD_GRAVITY;
    accel->z_ms2 = accel->z_g * BMA400_STANDARD_GRAVITY;

    return HAL_OK;
}
