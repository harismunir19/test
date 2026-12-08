
#ifndef BOOTLOADER_H
#define BOOTLOADER_H

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"
#include <stdint.h>
#include <stdbool.h>

/* --------------------------------------------------------------------------
 * Bootloader memory configuration
 * -------------------------------------------------------------------------- */

#define BOOTLOADER_FLASH_BASE       0x08000000UL
#define BOOTLOADER_FLASH_SIZE       (15UL * 1024UL)
#define BOOTLOADER_FLASH_END        (BOOTLOADER_FLASH_BASE + BOOTLOADER_FLASH_SIZE)

#define FLASH_RESERVED_BASE         0x08003C00UL
#define FLASH_RESERVED_SIZE         0x00000400UL

/*
 * Use a project-specific name to avoid conflict with STM32 HAL.
 */

#define BOOTLOADER_PAGE_SIZE        1024UL

#define APP_SLOT_A_BASE             0x08004000UL
#define APP_SLOT_B_BASE             0x08012000UL

#define APP_SLOT_SIZE               (56UL * 1024UL)
#define APP_HEADER_SIZE             BOOTLOADER_PAGE_SIZE

#define APP_SLOT_A_HEADER_ADDRESS   APP_SLOT_A_BASE
#define APP_SLOT_B_HEADER_ADDRESS   APP_SLOT_B_BASE

#define APP_SLOT_A_CODE_ADDRESS     (APP_SLOT_A_BASE + APP_HEADER_SIZE)
#define APP_SLOT_B_CODE_ADDRESS     (APP_SLOT_B_BASE + APP_HEADER_SIZE)

#define APP_SLOT_CODE_MAX_SIZE      (APP_SLOT_SIZE - APP_HEADER_SIZE)

/* --------------------------------------------------------------------------
 * Application image header
 * -------------------------------------------------------------------------- */

#define APP_HEADER_MAGIC            0x424F4F54UL
#define APP_HEADER_VERSION          1U

#define APP_SLOT_ID_A               1U
#define APP_SLOT_ID_B               2U

typedef struct
{
    uint32_t magic;
    uint16_t header_version;
    uint16_t slot_id;

    uint32_t image_size;
    uint32_t image_crc32;
    uint32_t generation;

    uint32_t reserved[3];

} ApplicationHeader_t;

/* --------------------------------------------------------------------------
 * Application information
 * -------------------------------------------------------------------------- */

typedef struct
{
    uint32_t slot_base;
    uint32_t header_address;
    uint32_t application_address;
    uint32_t slot_id;

    const ApplicationHeader_t *header;

} ApplicationSlot_t;

/* --------------------------------------------------------------------------
 * Public functions
 * -------------------------------------------------------------------------- */

void Bootloader_Init(void);

bool Bootloader_ValidateApplication(uint32_t slot_base);

uint32_t Bootloader_CalculateCRC32(uint32_t address, uint32_t length);

void Bootloader_JumpToApplication(uint32_t application_address);

void Bootloader_SelectAndStartApplication(void);

#ifdef __cplusplus
}
#endif

#endif /* BOOTLOADER_H */
