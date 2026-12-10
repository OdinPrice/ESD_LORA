
#ifndef BOOTLOADER_CRC_H
#define BOOTLOADER_CRC_H

#include <stdint.h>

uint32_t Bootloader_CalculateCRC32(const uint8_t *data,
                                   uint32_t length);

#endif
