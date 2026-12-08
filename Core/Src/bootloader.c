
#include "bootloader.h"

/* --------------------------------------------------------------------------
 * Private definitions
 * -------------------------------------------------------------------------- */

#define SRAM_START_ADDRESS           0x20000000UL
#define SRAM_END_ADDRESS             0x20005000UL

#define APPLICATION_VECTOR_SIZE      8UL
#define NVIC_REGISTER_BANK_COUNT     2U

/* --------------------------------------------------------------------------
 * Private function prototypes
 * -------------------------------------------------------------------------- */

static bool Bootloader_ValidateSlot(
    uint32_t slot_base,
    uint32_t expected_slot_id
);

static uint32_t Bootloader_GetApplicationAddress(uint32_t slot_base);

static const ApplicationHeader_t *Bootloader_GetHeader(uint32_t slot_base);

static bool Bootloader_IsValidStackPointer(uint32_t stack_pointer);

static bool Bootloader_IsValidResetHandler(
    uint32_t reset_handler,
    uint32_t application_address,
    uint32_t image_size
);

static bool Bootloader_IsValidImageRange(
    uint32_t address,
    uint32_t length
);

/*
 * This function performs the final application handover.
 *
 * It must remain a naked function because the MSP is changed inside it.
 * No normal C code should execute after changing the MSP.
 */
__attribute__((naked, noreturn))
static void Bootloader_ExecuteApplication(
    uint32_t stack_pointer,
    uint32_t reset_handler
);

/* --------------------------------------------------------------------------
 * Bootloader initialization
 * -------------------------------------------------------------------------- */

void Bootloader_Init(void)
{
    /*
     * No additional peripheral initialization is currently required.
     *
     * SWD programming is handled externally by the Python application
     * through the ST-LINK interface.
     */
}

/* --------------------------------------------------------------------------
 * Get application header
 * -------------------------------------------------------------------------- */

static const ApplicationHeader_t *Bootloader_GetHeader(uint32_t slot_base)
{
    return (const ApplicationHeader_t *)slot_base;
}

/* --------------------------------------------------------------------------
 * Get application code address
 * -------------------------------------------------------------------------- */

static uint32_t Bootloader_GetApplicationAddress(uint32_t slot_base)
{
    return slot_base + APP_HEADER_SIZE;
}

/* --------------------------------------------------------------------------
 * Validate image memory range
 * -------------------------------------------------------------------------- */

static bool Bootloader_IsValidImageRange(
    uint32_t address,
    uint32_t length
)
{
    uint32_t slot_a_end = APP_SLOT_A_BASE + APP_SLOT_SIZE;
    uint32_t slot_b_end = APP_SLOT_B_BASE + APP_SLOT_SIZE;

    /*
     * Reject empty images.
     */

    if (length == 0U)
    {
        return false;
    }

    /*
     * Check Application A code region.
     */

    if ((address >= APP_SLOT_A_CODE_ADDRESS) &&
        (address < slot_a_end))
    {
        if (length > (slot_a_end - address))
        {
            return false;
        }

        return true;
    }

    /*
     * Check Application B code region.
     */

    if ((address >= APP_SLOT_B_CODE_ADDRESS) &&
        (address < slot_b_end))
    {
        if (length > (slot_b_end - address))
        {
            return false;
        }

        return true;
    }

    return false;
}

/* --------------------------------------------------------------------------
 * Validate stack pointer
 * -------------------------------------------------------------------------- */

static bool Bootloader_IsValidStackPointer(uint32_t stack_pointer)
{
    /*
     * STM32F103RB SRAM:
     * 0x20000000 - 0x20004FFF
     *
     * The initial stack pointer may equal 0x20005000 because the stack
     * grows downwards from the top of SRAM.
     */

    if ((stack_pointer < SRAM_START_ADDRESS) ||
        (stack_pointer > SRAM_END_ADDRESS))
    {
        return false;
    }

    /*
     * The initial stack pointer must be 8-byte aligned according to
     * the ARM procedure call standard.
     */

    if ((stack_pointer & 0x07UL) != 0U)
    {
        return false;
    }

    return true;
}

/* --------------------------------------------------------------------------
 * Validate reset handler
 * -------------------------------------------------------------------------- */

static bool Bootloader_IsValidResetHandler(
    uint32_t reset_handler,
    uint32_t application_address,
    uint32_t image_size
)
{
    uint32_t reset_address = reset_handler & ~1UL;

    /*
     * Cortex-M3 applications must use Thumb instructions.
     */

    if ((reset_handler & 1UL) == 0U)
    {
        return false;
    }

    /*
     * Reset Handler must be inside the application image.
     */

    if (reset_address < application_address)
    {
        return false;
    }

    if (reset_address >= (application_address + image_size))
    {
        return false;
    }

    return true;
}

/* --------------------------------------------------------------------------
 * CRC32 calculation
 *
 * Polynomial: 0xEDB88320
 * Initial value: 0xFFFFFFFF
 * Final XOR: 0xFFFFFFFF
 *
 * Compatible with standard reflected CRC32 implementations such as
 * Python's zlib.crc32().
 * -------------------------------------------------------------------------- */

uint32_t Bootloader_CalculateCRC32(uint32_t address, uint32_t length)
{
    const uint8_t *data;

    uint32_t crc = 0xFFFFFFFFUL;

    /*
     * Reject memory ranges outside the application code regions.
     */

    if (!Bootloader_IsValidImageRange(address, length))
    {
        return 0U;
    }

    data = (const uint8_t *)address;

    for (uint32_t i = 0U; i < length; i++)
    {
        crc ^= data[i];

        for (uint32_t bit = 0U; bit < 8U; bit++)
        {
            if ((crc & 1UL) != 0U)
            {
                crc = (crc >> 1U) ^ 0xEDB88320UL;
            }
            else
            {
                crc >>= 1U;
            }
        }
    }

    return crc ^ 0xFFFFFFFFUL;
}

/* --------------------------------------------------------------------------
 * Validate application slot
 * -------------------------------------------------------------------------- */

static bool Bootloader_ValidateSlot(
    uint32_t slot_base,
    uint32_t expected_slot_id
)
{
    const ApplicationHeader_t *header;

    uint32_t application_address;

    uint32_t stack_pointer;
    uint32_t reset_handler;

    uint32_t calculated_crc;

    /*
     * Check that the requested slot is supported.
     */

    if ((slot_base != APP_SLOT_A_BASE) &&
        (slot_base != APP_SLOT_B_BASE))
    {
        return false;
    }

    header = Bootloader_GetHeader(slot_base);

    application_address = Bootloader_GetApplicationAddress(slot_base);

    /*
     * Validate header magic.
     */

    if (header->magic != APP_HEADER_MAGIC)
    {
        return false;
    }

    /*
     * Validate header format version.
     */

    if (header->header_version != APP_HEADER_VERSION)
    {
        return false;
    }

    /*
     * Validate application slot identity.
     */

    if (header->slot_id != expected_slot_id)
    {
        return false;
    }

    /*
     * Validate application image size.
     */

    if ((header->image_size < APPLICATION_VECTOR_SIZE) ||
        (header->image_size > APP_SLOT_CODE_MAX_SIZE))
    {
        return false;
    }

    /*
     * Validate the complete image memory range.
     */

    if (!Bootloader_IsValidImageRange(
            application_address,
            header->image_size))
    {
        return false;
    }

    /*
     * Read the initial stack pointer and reset handler.
     */

    stack_pointer = *(volatile uint32_t *)application_address;

    reset_handler = *(volatile uint32_t *)(application_address + 4UL);

    /*
     * Validate the initial stack pointer.
     */

    if (!Bootloader_IsValidStackPointer(stack_pointer))
    {
        return false;
    }

    /*
     * Validate the reset handler.
     */

    if (!Bootloader_IsValidResetHandler(
            reset_handler,
            application_address,
            header->image_size))
    {
        return false;
    }

    /*
     * Calculate application CRC32.
     *
     * The header itself is excluded from the CRC calculation.
     */

    calculated_crc = Bootloader_CalculateCRC32(
        application_address,
        header->image_size
    );

    if (calculated_crc != header->image_crc32)
    {
        return false;
    }

    return true;
}

/* --------------------------------------------------------------------------
 * Public application validation
 * -------------------------------------------------------------------------- */

bool Bootloader_ValidateApplication(uint32_t slot_base)
{
    if (slot_base == APP_SLOT_A_BASE)
    {
        return Bootloader_ValidateSlot(
            APP_SLOT_A_BASE,
            APP_SLOT_ID_A
        );
    }

    if (slot_base == APP_SLOT_B_BASE)
    {
        return Bootloader_ValidateSlot(
            APP_SLOT_B_BASE,
            APP_SLOT_ID_B
        );
    }

    return false;
}

/* --------------------------------------------------------------------------
 * Final application handover
 *
 * The application stack pointer and reset handler are passed in:
 *
 * R0 = Application initial stack pointer
 * R1 = Application Reset Handler
 *
 * The assembly sequence:
 *
 * 1. Set the application's MSP.
 * 2. Enable interrupts.
 * 3. Branch directly to the application's Reset Handler.
 *
 * No C instructions execute after changing MSP.
 * -------------------------------------------------------------------------- */

__attribute__((naked, noreturn))
static void Bootloader_ExecuteApplication(
    uint32_t stack_pointer,
    uint32_t reset_handler
)
{
    __asm volatile
    (
        "MSR MSP, r0 \n"
        "CPSIE i    \n"
        "BX r1      \n"
    );
}

/* --------------------------------------------------------------------------
 * Jump to application
 * -------------------------------------------------------------------------- */

void Bootloader_JumpToApplication(uint32_t application_address)
{
    uint32_t slot_base;

    uint32_t application_stack_pointer;
    uint32_t application_reset_handler;

    /*
     * Only the two configured application addresses are supported.
     */

    if (application_address == APP_SLOT_A_CODE_ADDRESS)
    {
        slot_base = APP_SLOT_A_BASE;
    }
    else if (application_address == APP_SLOT_B_CODE_ADDRESS)
    {
        slot_base = APP_SLOT_B_BASE;
    }
    else
    {
        while (1)
        {
            /* Invalid application address. */
        }
    }

    /*
     * Validate the selected application again before execution.
     */

    if (!Bootloader_ValidateApplication(slot_base))
    {
        while (1)
        {
            /* Invalid application image. */
        }
    }

    /*
     * Read the application vector table.
     */

    application_stack_pointer =
        *(volatile uint32_t *)application_address;

    application_reset_handler =
        *(volatile uint32_t *)(application_address + 4UL);

    /*
     * Disable interrupts before changing the execution environment.
     */

    __disable_irq();

    /*
     * Stop SysTick.
     */

    SysTick->CTRL = 0U;
    SysTick->LOAD = 0U;
    SysTick->VAL = 0U;

    /*
     * Disable and clear NVIC interrupts.
     *
     * STM32F103RB uses two implemented external interrupt banks.
     */

    for (uint32_t i = 0U; i < NVIC_REGISTER_BANK_COUNT; i++)
    {
        NVIC->ICER[i] = 0xFFFFFFFFUL;
        NVIC->ICPR[i] = 0xFFFFFFFFUL;
    }

    /*
     * Deinitialize HAL peripherals and clocks.
     */

    HAL_DeInit();

    HAL_RCC_DeInit();

    /*
     * Set the application's vector table address.
     *
     * Both application addresses are aligned to 0x400 bytes.
     */

    SCB->VTOR = application_address;

    __DSB();
    __ISB();

    /*
     * Restore privileged Thread mode using the Main Stack Pointer.
     */

    __set_CONTROL(0U);

    /*
     * Clear interrupt priority masking.
     */

    __set_BASEPRI(0U);
    __set_FAULTMASK(0U);

    __DSB();
    __ISB();

    /*
     * Transfer execution to the application.
     *
     * This function does not return.
     */

    Bootloader_ExecuteApplication(
        application_stack_pointer,
        application_reset_handler
    );

    /*
     * This point must never be reached.
     */

    while (1)
    {
    }
}

/* --------------------------------------------------------------------------
 * Select valid application and start it
 * -------------------------------------------------------------------------- */

void Bootloader_SelectAndStartApplication(void)
{
    bool slot_a_valid;
    bool slot_b_valid;

    const ApplicationHeader_t *header_a;
    const ApplicationHeader_t *header_b;

    uint32_t selected_application_address = 0U;

    /*
     * Validate both application slots.
     */

    slot_a_valid = Bootloader_ValidateApplication(APP_SLOT_A_BASE);

    slot_b_valid = Bootloader_ValidateApplication(APP_SLOT_B_BASE);

    header_a = Bootloader_GetHeader(APP_SLOT_A_BASE);

    header_b = Bootloader_GetHeader(APP_SLOT_B_BASE);

    /*
     * Case 1:
     * Both applications are invalid.
     */

    if ((!slot_a_valid) && (!slot_b_valid))
    {
        /*
         * No valid application exists.
         *
         * Stay inside the bootloader.
         * SWD remains available for recovery programming.
         */

        while (1)
        {
        }
    }

    /*
     * Case 2:
     * Only application A is valid.
     */

    if ((slot_a_valid) && (!slot_b_valid))
    {
        selected_application_address = APP_SLOT_A_CODE_ADDRESS;
    }

    /*
     * Case 3:
     * Only application B is valid.
     */

    else if ((!slot_a_valid) && (slot_b_valid))
    {
        selected_application_address = APP_SLOT_B_CODE_ADDRESS;
    }

    /*
     * Case 4:
     * Both applications are valid.
     *
     * Select the application with the newer generation number.
     *
     * Signed subtraction supports generation counter rollover,
     * provided the difference between generations is less than 2^31.
     */

    else
    {
        if ((int32_t)(header_b->generation - header_a->generation) > 0)
        {
            selected_application_address = APP_SLOT_B_CODE_ADDRESS;
        }
        else
        {
            selected_application_address = APP_SLOT_A_CODE_ADDRESS;
        }
    }

    /*
     * Start the selected application.
     */

    Bootloader_JumpToApplication(selected_application_address);
}
