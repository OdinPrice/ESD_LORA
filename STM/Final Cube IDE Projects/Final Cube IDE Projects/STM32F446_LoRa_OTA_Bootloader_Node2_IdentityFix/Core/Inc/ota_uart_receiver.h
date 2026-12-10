#ifndef OTA_UART_RECEIVER_H
#define OTA_UART_RECEIVER_H

#include "stm32f4xx_hal.h"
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

/* ACK status values. A status of zero means accepted. */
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

    /* Last accepted DATA frame: used to ACK a retransmission safely. */
    uint8_t  last_data_valid;
    uint8_t  last_data_length;
    uint16_t last_data_sequence;
    uint32_t last_data_offset;
    uint8_t  last_data[OTA_MAX_CHUNK_SIZE];
} OTA_Context;

void OTA_UART_InitContext(OTA_Context *ctx);

/*
 * Process at most one incoming frame. UART: 115200 baud, 8-N-1.
 * HAL_TIMEOUT means no complete frame was received during this call.
 */
HAL_StatusTypeDef OTA_UART_ProcessOne(UART_HandleTypeDef *huart,
                                      OTA_Context *ctx);

#ifdef __cplusplus
}
#endif

#endif /* OTA_UART_RECEIVER_H */
