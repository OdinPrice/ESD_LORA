#include "bootloader_metadata_write.h"
#include "bootloader_crc.h"
#include "bootloader_app.h"
#include "stm32f4xx_hal.h"

bool Bootloader_WriteMetadata(const app_metadata_t *metadata)
{
    if (metadata == NULL)
    {
        return false;
    }

    /* Check metadata fields */
    if ((metadata->magic != APP_METADATA_MAGIC) ||
        (metadata->valid_marker != APP_METADATA_VALID) ||
        (metadata->image_size < 8U) ||
        (metadata->image_size > APP_MAX_SIZE) ||
        ((metadata->node_id != 1U) &&
         (metadata->node_id != 2U)))
    {
        return false;
    }

    /* Verify application vector table */
    if (!Bootloader_ValidateApplicationVectorTable())
    {
        return false;
    }

    /* Verify application CRC */
    const uint8_t *app_image =
        (const uint8_t *)APP_FLASH_BASE;

    uint32_t calculated_crc =
        Bootloader_CalculateCRC32(app_image, metadata->image_size);

    if (calculated_crc != metadata->image_crc32)
    {
        return false;
    }

    /* Unlock Flash */
    if (HAL_FLASH_Unlock() != HAL_OK)
    {
        return false;
    }

    /* Erase metadata sector only */
    FLASH_EraseInitTypeDef erase_config = {0};
    uint32_t sector_error = 0xFFFFFFFFU;

    erase_config.TypeErase = FLASH_TYPEERASE_SECTORS;
    erase_config.Sector = METADATA_FLASH_SECTOR;
    erase_config.NbSectors = 1U;
    erase_config.VoltageRange = FLASH_VOLTAGE_RANGE_3;

    if (HAL_FLASHEx_Erase(&erase_config, &sector_error) != HAL_OK)
    {
        HAL_FLASH_Lock();
        return false;
    }

    /* Write metadata fields except valid_marker */
    const uint32_t *metadata_words =
        (const uint32_t *)metadata;

    for (uint32_t i = 0U; i < 5U; i++)
    {
        if (HAL_FLASH_Program(
                FLASH_TYPEPROGRAM_WORD,
                METADATA_FLASH_BASE + (i * 4U),
                metadata_words[i]) != HAL_OK)
        {
            HAL_FLASH_Lock();
            return false;
        }
    }

    /* Write valid_marker LAST */
    if (HAL_FLASH_Program(
            FLASH_TYPEPROGRAM_WORD,
            METADATA_FLASH_BASE + 20U,
            metadata->valid_marker) != HAL_OK)
    {
        HAL_FLASH_Lock();
        return false;
    }

    HAL_FLASH_Lock();

    /* Verify metadata readback */
    const app_metadata_t *stored_metadata =
        (const app_metadata_t *)METADATA_FLASH_BASE;

    if ((stored_metadata->magic != metadata->magic) ||
        (stored_metadata->image_size != metadata->image_size) ||
        (stored_metadata->image_crc32 != metadata->image_crc32) ||
        (stored_metadata->firmware_version != metadata->firmware_version) ||
        (stored_metadata->node_id != metadata->node_id) ||
        (stored_metadata->valid_marker != metadata->valid_marker))
    {
        return false;
    }

    return true;
}
