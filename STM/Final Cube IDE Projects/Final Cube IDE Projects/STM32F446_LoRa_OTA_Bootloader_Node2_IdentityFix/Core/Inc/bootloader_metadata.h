
#ifndef BOOTLOADER_METADATA_H
#define BOOTLOADER_METADATA_H

#include <stdbool.h>
#include "bootloader_config.h"

bool Bootloader_ReadMetadata(app_metadata_t *metadata);

#endif
