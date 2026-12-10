
#include "bootloader_crc.h"

uint32_t Bootloader_CalculateCRC32(const uint8_t *data,
                                   uint32_t length)
{
    uint32_t crc = 0xFFFFFFFFU;

    if (data == 0)
    {
        return 0U;
    }

    for (uint32_t i = 0; i < length; i++)
    {
        crc ^= data[i];

        for (uint8_t bit = 0; bit < 8U; bit++)
        {
            if (crc & 1U)
            {
                crc = (crc >> 1U) ^ 0xEDB88320U;
            }
            else
            {
                crc >>= 1U;
            }
        }
    }

    return crc ^ 0xFFFFFFFFU;
}
