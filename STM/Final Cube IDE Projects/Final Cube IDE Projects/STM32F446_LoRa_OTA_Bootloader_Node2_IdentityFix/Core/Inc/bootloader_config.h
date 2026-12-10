
#ifndef BOOTLOADER_CONFIG_H
#define BOOTLOADER_CONFIG_H

#include <stdint.h>

/* Flash memory regions */
#define BOOTLOADER_FLASH_BASE    0x08000000UL
#define BOOTLOADER_FLASH_SIZE    0x00010000UL

#define METADATA_FLASH_BASE      0x08010000UL
#define METADATA_FLASH_SIZE      0x00010000UL

#define APP_FLASH_BASE           0x08020000UL
#define APP_FLASH_END            0x08080000UL
#define APP_MAX_SIZE             (APP_FLASH_END - APP_FLASH_BASE)

/* Flash sector numbers */
#define METADATA_FLASH_SECTOR    FLASH_SECTOR_4

#define APP_FIRST_FLASH_SECTOR   FLASH_SECTOR_5
#define APP_LAST_FLASH_SECTOR    FLASH_SECTOR_7

/* OTA image identity written into metadata after successful verification.
 * Set OTA_TARGET_NODE_ID to 1 for TMP102 or 2 for BMA400.
 */
#ifndef OTA_TARGET_NODE_ID
#define OTA_TARGET_NODE_ID          1U
#endif

#ifndef OTA_TARGET_FIRMWARE_VERSION
#define OTA_TARGET_FIRMWARE_VERSION 0x00010000UL
#endif

/* Application metadata identifiers */
#define APP_METADATA_MAGIC       0x41505031UL
#define APP_METADATA_VALID       0x56414C44UL

/* Application metadata structure */
typedef struct
{
    uint32_t magic;
    uint32_t image_size;
    uint32_t image_crc32;
    uint32_t firmware_version;
    uint32_t node_id;
    uint32_t valid_marker;

} app_metadata_t;

#endif
