
#include "bootloader_jump.h"
#include "bootloader_validate.h"
#include "bootloader_config.h"
#include "stm32f4xx_hal.h"

/*
 * This function performs the final stack-pointer update
 * and branch to the application's reset handler.
 *
 * Naked attribute prevents the compiler from generating
 * normal function prologue/epilogue code.
 */
__attribute__((naked, noreturn))
static void Bootloader_ExecuteApplication(uint32_t app_msp,
                                          uint32_t app_reset_handler)
{
    __asm volatile
    (
        "msr msp, r0    \n"
        "movs r2, #0    \n"
        "msr control, r2\n"
        "isb            \n"
        "cpsie i        \n"
        "bx r1          \n"
    );
}

bool Bootloader_JumpToApplication(void)
{
    /* Step 1: Validate the application before jumping */
    if (!Bootloader_ValidateApplication())
    {
        return false;
    }

    /* Step 2: Read application vector table */
    uint32_t app_msp =
        *(volatile uint32_t *)APP_FLASH_BASE;

    uint32_t app_reset_handler =
        *(volatile uint32_t *)(APP_FLASH_BASE + 4U);

    /* Step 3: Disable interrupts */
    __disable_irq();

    /* Step 4: Stop SysTick */
    SysTick->CTRL = 0U;
    SysTick->LOAD = 0U;
    SysTick->VAL  = 0U;

    /* Step 5: Deinitialize HAL and peripherals */
    HAL_DeInit();

    /* Step 6: Disable and clear pending NVIC interrupts */
    for (uint32_t i = 0U; i < 8U; i++)
    {
        NVIC->ICER[i] = 0xFFFFFFFFU;
        NVIC->ICPR[i] = 0xFFFFFFFFU;
    }

    /* Step 7: Relocate vector table to application */
    SCB->VTOR = APP_FLASH_BASE;

    __DSB();
    __ISB();

    /* Step 8: Transfer execution to application */
    Bootloader_ExecuteApplication(app_msp, app_reset_handler);

    return false;
}
