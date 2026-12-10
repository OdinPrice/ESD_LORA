#include "tmp102.h"

/*
 * Initialize TMP102 driver.
 *
 * address_7bit is the unshifted 7-bit I2C address,
 * normally 0x48 when ADD0 is connected to GND.
 */
HAL_StatusTypeDef TMP102_Init(TMP102_t *sensor,
                              I2C_HandleTypeDef *hi2c,
                              uint8_t address_7bit)
{
    if (sensor == NULL || hi2c == NULL)
        return HAL_ERROR;

    /* TMP102 supports addresses 0x48 to 0x4B */
    if (address_7bit < 0x48U || address_7bit > 0x4BU)
        return HAL_ERROR;

    sensor->hi2c = hi2c;

    /* STM32 HAL expects the 7-bit address shifted left by one */
    sensor->address = (uint16_t)(address_7bit << 1);

    /* Check whether the sensor responds */
    return HAL_I2C_IsDeviceReady(sensor->hi2c,
                                 sensor->address,
                                 3,
                                 TMP102_TIMEOUT);
}


/*
 * Read raw temperature data.
 *
 * Returns a signed 12-bit temperature value.
 * Each LSB represents 0.0625 degrees Celsius.
 */
HAL_StatusTypeDef TMP102_ReadRaw(TMP102_t *sensor,
                                 int16_t *raw_temperature)
{
    uint8_t data[2];
    uint16_t register_value;
    int16_t raw;

    if (sensor == NULL ||
        sensor->hi2c == NULL ||
        raw_temperature == NULL)
    {
        return HAL_ERROR;
    }

    /* Read the two-byte temperature register */
    HAL_StatusTypeDef status = HAL_I2C_Mem_Read(
        sensor->hi2c,
        sensor->address,
        TMP102_REG_TEMPERATURE,
        I2C_MEMADD_SIZE_8BIT,
        data,
        2,
        TMP102_TIMEOUT
    );

    if (status != HAL_OK)
        return status;

    /* Combine MSB and LSB */
    register_value = ((uint16_t)data[0] << 8) | data[1];

    /* Extract the 12-bit temperature value */
    raw = (int16_t)(register_value >> 4);

    /* Sign-extend the 12-bit two's-complement value */
    if (raw & 0x0800)
    {
        raw = (int16_t)(raw | 0xF000);
    }

    *raw_temperature = raw;

    return HAL_OK;
}


/*
 * Read temperature and convert it to degrees Celsius.
 */
HAL_StatusTypeDef TMP102_ReadTemperatureC(TMP102_t *sensor,
                                          float *temperature_c)
{
    int16_t raw_temperature;

    if (temperature_c == NULL)
        return HAL_ERROR;

    HAL_StatusTypeDef status =
        TMP102_ReadRaw(sensor, &raw_temperature);

    if (status != HAL_OK)
        return status;

    /* TMP102 resolution = 0.0625 degrees Celsius per LSB */
    *temperature_c = (float)raw_temperature * 0.0625f;

    return HAL_OK;
}


/*
 * I2C scanner retained from the previous driver.
 * Returns the number of devices stored in found_addresses.
 */
uint8_t TMP102_ScanI2C(I2C_HandleTypeDef *hi2c,
                       uint8_t *found_addresses,
                       uint8_t max_devices)
{
    uint8_t count = 0;

    if (hi2c == NULL ||
        found_addresses == NULL ||
        max_devices == 0)
    {
        return 0;
    }

    for (uint8_t address = 0x08; address <= 0x77; address++)
    {
        if (HAL_I2C_IsDeviceReady(
                hi2c,
                (uint16_t)(address << 1),
                2,
                10) == HAL_OK)
        {
            found_addresses[count++] = address;

            if (count >= max_devices)
                break;
        }
    }

    return count;
}
