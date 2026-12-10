#include "bootloader_validate.h"
#include "bootloader_metadata.h"
#include "bootloader_app.h"
#include "bootloader_crc.h"
#include "bootloader_config.h"

bool Bootloader_ValidateApplication(void)
{
    app_metadata_t metadata;

    /* Step 1: Validate application metadata */
    if (!Bootloader_ReadMetadata(&metadata))
    {
        return false;
    }

    /* Step 2: Ensure image contains at least the vector table */
    if (metadata.image_size < 8U)
    {
        return false;
    }

    /* Step 3: Validate application vector table */
    if (!Bootloader_ValidateApplicationVectorTable())
    {
        return false;
    }

    /* Step 4: Calculate CRC32 of application stored in Flash */
    const uint8_t *app_image =
        (const uint8_t *)APP_FLASH_BASE;

    uint32_t calculated_crc =
        Bootloader_CalculateCRC32(app_image, metadata.image_size);

    /* Step 5: Compare calculated CRC with stored CRC */
    if (calculated_crc != metadata.image_crc32)
    {
        return false;
    }

    return true;
}
