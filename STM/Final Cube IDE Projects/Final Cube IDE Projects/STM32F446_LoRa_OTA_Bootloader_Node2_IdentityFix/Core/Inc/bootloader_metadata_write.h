#ifndef BOOTLOADER_METADATA_WRITE_H
#define BOOTLOADER_METADATA_WRITE_H

#include <stdbool.h>
#include "bootloader_config.h"

bool Bootloader_WriteMetadata(const app_metadata_t *metadata);

#endif
