
#include "bootloader_app.h"
#include "bootloader_config.h"

#define SRAM_START_ADDRESS    0x20000000UL
#define SRAM_END_ADDRESS      0x20020000UL

bool Bootloader_ValidateApplicationVectorTable(void)
{
    /* Read the first two words of the application vector table */
    volatile const uint32_t *app_vector_table =
        (volatile const uint32_t *)APP_FLASH_BASE;

    uint32_t initial_msp = app_vector_table[0];
    uint32_t reset_handler = app_vector_table[1];

    /* Check that the initial stack pointer is inside SRAM */
    if ((initial_msp <= SRAM_START_ADDRESS) ||
        (initial_msp > SRAM_END_ADDRESS))
    {
        return false;
    }

    /* Stack pointer must be 8-byte aligned */
    if ((initial_msp & 0x7U) != 0U)
    {
        return false;
    }

    /* Reset handler must have the Thumb bit set */
    if ((reset_handler & 0x1U) == 0U)
    {
        return false;
    }

    /* Remove Thumb bit to check the actual address */
    uint32_t reset_address = reset_handler & ~0x1U;

    /* Reset handler must point inside application Flash */
    if ((reset_address < APP_FLASH_BASE) ||
        (reset_address >= APP_FLASH_END))
    {
        return false;
    }

    return true;
}
