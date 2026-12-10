#ifndef OTA_LORA_RECEIVER_H
#define OTA_LORA_RECEIVER_H

#include "stm32f4xx_hal.h"
#include "LoRa.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OTA_SYNC_0              0xA5U
#define OTA_SYNC_1              0x5AU

#define OTA_PACKET_START        0x01U
#define OTA_PACKET_DATA         0x02U
#define OTA_PACKET_END          0x03U
#define OTA_PACKET_ACK          0x80U

#define OTA_MAX_CHUNK_SIZE      128U
#define OTA_MAX_IMAGE_SIZE      (384UL * 1024UL)

/* Four-byte prefix used by the existing Raspberry Pi <-> node protocol. */
#define OTA_RPI_PREFIX_0        0xFFU
#define OTA_RPI_PREFIX_1        0xFFU
#define OTA_RPI_PREFIX_2        0x00U
#define OTA_RPI_PREFIX_3        0x00U
#define OTA_LORA_ACK_TX_TIMEOUT_MS 3000U

/* Full OTA enabled: START erases app sectors, DATA programs/readbacks,
 * END verifies image and commits metadata before rebooting into the app. */
#ifndef OTA_LORA_LINK_TEST_ONLY
#define OTA_LORA_LINK_TEST_ONLY 0U
#endif

#define OTA_STATUS_OK               0U
#define OTA_STATUS_INVALID_PACKET   1U
#define OTA_STATUS_NO_SESSION       2U
#define OTA_STATUS_SEQUENCE_OFFSET  3U
#define OTA_STATUS_BAD_LENGTH       4U
#define OTA_STATUS_IMAGE_CRC        5U
#define OTA_STATUS_IMAGE_SIZE       6U
#define OTA_STATUS_FLASH_ERROR      7U
#define OTA_STATUS_INVALID_IMAGE    8U

typedef struct
{
    uint8_t  active;
    uint8_t  complete;
    uint32_t image_size;
    uint32_t expected_crc32;
    uint32_t received_bytes;
    uint32_t crc32_state;
    uint16_t chunk_size;
    uint16_t expected_sequence;
    uint8_t  last_data_valid;
    uint8_t  last_data_length;
    uint16_t last_data_sequence;
    uint32_t last_data_offset;
    uint8_t  last_data[OTA_MAX_CHUNK_SIZE];
} OTA_Context;

void OTA_LORA_InitContext(OTA_Context *ctx);

/* Process one complete SX1278 payload. Returns 1 if an ACK was transmitted. */
uint8_t OTA_LORA_ProcessPacket(LoRa *radio, OTA_Context *ctx,
                               const uint8_t *packet, uint8_t packet_length);

#ifdef __cplusplus
}
#endif

#endif /* OTA_LORA_RECEIVER_H */
