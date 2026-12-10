#include <stddef.h>
#include "bootloader_metadata.h"

bool Bootloader_ReadMetadata(app_metadata_t *metadata)
{
    /* Check for a valid destination pointer */
    if (metadata == NULL)
    {
        return false;
    }

    /* Metadata is stored at the beginning of Flash Sector 4 */
    const app_metadata_t *flash_metadata =
        (const app_metadata_t *)METADATA_FLASH_BASE;

    /* Copy metadata from Flash into RAM */
    *metadata = *flash_metadata;

    /* Check metadata identifier */
    if (metadata->magic != APP_METADATA_MAGIC)
    {
        return false;
    }

    /* Check firmware validity marker */
    if (metadata->valid_marker != APP_METADATA_VALID)
    {
        return false;
    }

    /* Check firmware image size */
    if ((metadata->image_size == 0U) ||
        (metadata->image_size > APP_MAX_SIZE))
    {
        return false;
    }

    /* Check whether the node ID is recognized */
    if ((metadata->node_id != 1U) &&
        (metadata->node_id != 2U))
    {
        return false;
    }

    return true;
}
