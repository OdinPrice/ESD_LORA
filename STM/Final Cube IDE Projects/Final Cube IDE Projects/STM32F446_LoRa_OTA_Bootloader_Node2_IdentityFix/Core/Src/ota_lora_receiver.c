#include "ota_lora_receiver.h"
#include "LoRa.h"

#include <string.h>

#include "bootloader_config.h"
#include "bootloader_crc.h"
#include "bootloader_metadata_write.h"

/*
 * Frame format:
 * A5 5A | type:u8 | sequence:u16 LE | offset:u32 LE | length:u8 |
 * payload | CRC16:u16 LE
 * CRC16/CCITT-FALSE covers type through the final payload byte.
 */
#define OTA_HEADER_SIZE          8U
#define OTA_MAX_WIRE_PAYLOAD     255U
#define OTA_FLASH_ERASE_VOLTAGE  FLASH_VOLTAGE_RANGE_3

#if ((OTA_TARGET_NODE_ID != 1U) && (OTA_TARGET_NODE_ID != 2U))
#error "OTA_TARGET_NODE_ID must be 1 (TMP102) or 2 (BMA400)"
#endif

static uint16_t OTA_ReadU16LE(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t OTA_ReadU32LE(const uint8_t *p)
{
    return ((uint32_t)p[0]) |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static void OTA_WriteU16LE(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)(value & 0xFFU);
    p[1] = (uint8_t)(value >> 8);
}

static void OTA_WriteU32LE(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)(value & 0xFFU);
    p[1] = (uint8_t)((value >> 8) & 0xFFU);
    p[2] = (uint8_t)((value >> 16) & 0xFFU);
    p[3] = (uint8_t)(value >> 24);
}

static uint16_t OTA_CRC16(const uint8_t *data, uint32_t length)
{
    uint16_t crc = 0xFFFFU;

    for (uint32_t i = 0U; i < length; i++)
    {
        crc ^= (uint16_t)data[i] << 8;
        for (uint8_t bit = 0U; bit < 8U; bit++)
        {
            if ((crc & 0x8000U) != 0U)
            {
                crc = (uint16_t)((crc << 1) ^ 0x1021U);
            }
            else
            {
                crc <<= 1;
            }
        }
    }
    return crc;
}

/* Reflected IEEE CRC-32, compatible with Python zlib.crc32(). */
static uint32_t OTA_CRC32Update(uint32_t crc, const uint8_t *data,
                                uint32_t length)
{
    for (uint32_t i = 0U; i < length; i++)
    {
        crc ^= data[i];
        for (uint8_t bit = 0U; bit < 8U; bit++)
        {
            if ((crc & 1U) != 0U)
            {
                crc = (crc >> 1U) ^ 0xEDB88320UL;
            }
            else
            {
                crc >>= 1U;
            }
        }
    }
    return crc;
}

static uint8_t OTA_SendAck(LoRa *radio,
                           uint8_t acknowledged_type,
                           uint16_t sequence,
                           uint32_t offset,
                           uint8_t status)
{
    /* RPi transport prefix + destination/replying node ID + OTA ACK frame. */
    uint8_t packet[19];
    uint8_t *frame = &packet[5];
    uint16_t crc;

    if (radio == NULL)
    {
        return 0U;
    }

    packet[0] = OTA_RPI_PREFIX_0;
    packet[1] = OTA_RPI_PREFIX_1;
    packet[2] = OTA_RPI_PREFIX_2;
    packet[3] = OTA_RPI_PREFIX_3;
    packet[4] = (uint8_t)OTA_TARGET_NODE_ID;

    frame[0] = OTA_SYNC_0;
    frame[1] = OTA_SYNC_1;
    frame[2] = OTA_PACKET_ACK;
    OTA_WriteU16LE(&frame[3], sequence);
    OTA_WriteU32LE(&frame[5], offset);
    frame[9]  = 2U;
    frame[10] = acknowledged_type;
    frame[11] = status;
    crc = OTA_CRC16(&frame[2], 10U);
    OTA_WriteU16LE(&frame[12], crc);

    return LoRa_transmit(radio, packet, (uint8_t)sizeof(packet),
                         OTA_LORA_ACK_TX_TIMEOUT_MS);
}

/* Erase only application sectors 5, 6 and 7. Bootloader and metadata survive. */
static bool OTA_EraseApplicationFlash(void)
{
    FLASH_EraseInitTypeDef erase_config = {0};
    uint32_t sector_error = 0xFFFFFFFFUL;
    HAL_StatusTypeDef status;

    if (HAL_FLASH_Unlock() != HAL_OK)
    {
        return false;
    }

    erase_config.TypeErase = FLASH_TYPEERASE_SECTORS;
    erase_config.Sector = APP_FIRST_FLASH_SECTOR;
    erase_config.NbSectors =
        (APP_LAST_FLASH_SECTOR - APP_FIRST_FLASH_SECTOR) + 1U;
    erase_config.VoltageRange = OTA_FLASH_ERASE_VOLTAGE;

    status = HAL_FLASHEx_Erase(&erase_config, &sector_error);
    HAL_FLASH_Lock();

    return ((status == HAL_OK) && (sector_error == 0xFFFFFFFFUL));
}

/*
 * Program one accepted DATA payload at APP_FLASH_BASE + offset.
 * STM32F4 word programming is used. A final partial word is padded with 0xFF;
 * the CRC and metadata image_size still cover only the actual image bytes.
 */
static bool OTA_ProgramFlashChunk(uint32_t offset,
                                  const uint8_t *payload,
                                  uint8_t length)
{
    uint32_t address;
    bool success = true;

    if ((payload == NULL) || (length == 0U) || ((offset & 3U) != 0U) ||
        (offset > APP_MAX_SIZE) ||
        ((uint32_t)length > (APP_MAX_SIZE - offset)))
    {
        return false;
    }

    address = APP_FLASH_BASE + offset;

    if (HAL_FLASH_Unlock() != HAL_OK)
    {
        return false;
    }

    for (uint32_t i = 0U; i < (uint32_t)length; i += 4U)
    {
        uint8_t word_bytes[4] = {0xFFU, 0xFFU, 0xFFU, 0xFFU};
        uint32_t word_value;
        uint32_t bytes_left = (uint32_t)length - i;
        uint32_t copy_count = (bytes_left >= 4U) ? 4U : bytes_left;

        memcpy(word_bytes, &payload[i], copy_count);
        memcpy(&word_value, word_bytes, sizeof(word_value));

        if (HAL_FLASH_Program(FLASH_TYPEPROGRAM_WORD,
                              address + i, word_value) != HAL_OK)
        {
            success = false;
            break;
        }

        if (*(volatile const uint32_t *)(uintptr_t)(address + i) != word_value)
        {
            success = false;
            break;
        }
    }

    HAL_FLASH_Lock();
    return success;
}

static uint8_t OTA_HandleStart(LoRa *radio,
                                         OTA_Context *ctx,
                                         uint16_t sequence,
                                         uint32_t offset,
                                         const uint8_t *payload,
                                         uint8_t length)
{
    uint32_t image_size;
    uint32_t image_crc;
    uint16_t chunk_size;

    if ((sequence != 0U) || (offset != 0U) || (length != 10U))
    {
        return OTA_SendAck(radio, OTA_PACKET_START, sequence, offset,
                           OTA_STATUS_INVALID_PACKET);
    }

    image_size = OTA_ReadU32LE(&payload[0]);
    image_crc  = OTA_ReadU32LE(&payload[4]);
    chunk_size = OTA_ReadU16LE(&payload[8]);

    if ((image_size < 8U) || (image_size > OTA_MAX_IMAGE_SIZE) ||
        (image_size > APP_MAX_SIZE) || (chunk_size == 0U) ||
        (chunk_size > OTA_MAX_CHUNK_SIZE) || ((chunk_size & 3U) != 0U))
    {
        return OTA_SendAck(radio, OTA_PACKET_START, sequence, offset,
                           OTA_STATUS_INVALID_PACKET);
    }

    /* START retry after a lost ACK must not erase an in-progress image again. */
    if (ctx->active &&
        (ctx->image_size == image_size) &&
        (ctx->expected_crc32 == image_crc) &&
        (ctx->chunk_size == chunk_size))
    {
        return OTA_SendAck(radio, OTA_PACKET_START, sequence, offset,
                           OTA_STATUS_OK);
    }

#if OTA_LORA_LINK_TEST_ONLY
    /* Stage 1: prove the LoRa downlink/uplink and ACK format safely.
     * Do NOT erase or program application Flash in this build. */
    return OTA_SendAck(radio, OTA_PACKET_START, sequence, offset,
                       OTA_STATUS_OK);
#else
    /* Invalidate the RAM session before destructive Flash operations. */
    memset(ctx, 0, sizeof(*ctx));

    if (!OTA_EraseApplicationFlash())
    {
        return OTA_SendAck(radio, OTA_PACKET_START, sequence, offset,
                           OTA_STATUS_FLASH_ERROR);
    }

    ctx->active            = 1U;
    ctx->image_size        = image_size;
    ctx->expected_crc32    = image_crc;
    ctx->chunk_size        = chunk_size;
    ctx->crc32_state       = 0xFFFFFFFFUL;
    ctx->expected_sequence = 0U;

    return OTA_SendAck(radio, OTA_PACKET_START, sequence, offset,
                       OTA_STATUS_OK);
#endif /* OTA_LORA_LINK_TEST_ONLY */
}

static uint8_t OTA_HandleData(LoRa *radio,
                                        OTA_Context *ctx,
                                        uint16_t sequence,
                                        uint32_t offset,
                                        const uint8_t *payload,
                                        uint8_t length)
{
    uint32_t remaining;
    uint32_t required_length;

    if (!ctx->active)
    {
        return OTA_SendAck(radio, OTA_PACKET_DATA, sequence, offset,
                           OTA_STATUS_NO_SESSION);
    }

    /* Re-ACK only the exact last chunk, which is safe for stop-and-wait. */
    if (ctx->last_data_valid &&
        (sequence == ctx->last_data_sequence) &&
        (offset == ctx->last_data_offset) &&
        (length == ctx->last_data_length) &&
        (length <= OTA_MAX_CHUNK_SIZE) &&
        (memcmp(payload, ctx->last_data, length) == 0))
    {
        return OTA_SendAck(radio, OTA_PACKET_DATA, sequence, offset,
                           OTA_STATUS_OK);
    }

    if ((sequence != ctx->expected_sequence) ||
        (offset != ctx->received_bytes))
    {
        return OTA_SendAck(radio, OTA_PACKET_DATA, sequence, offset,
                           OTA_STATUS_SEQUENCE_OFFSET);
    }

    if ((length == 0U) || (length > ctx->chunk_size) ||
        (ctx->received_bytes >= ctx->image_size))
    {
        return OTA_SendAck(radio, OTA_PACKET_DATA, sequence, offset,
                           OTA_STATUS_BAD_LENGTH);
    }

    remaining = ctx->image_size - ctx->received_bytes;
    required_length = (remaining > ctx->chunk_size)
                    ? ctx->chunk_size : remaining;

    if (length != required_length)
    {
        return OTA_SendAck(radio, OTA_PACKET_DATA, sequence, offset,
                           OTA_STATUS_BAD_LENGTH);
    }

    /* Flash must be programmed successfully before this chunk is ACKed. */
    if (!OTA_ProgramFlashChunk(offset, payload, length))
    {
        ctx->active = 0U;
        return OTA_SendAck(radio, OTA_PACKET_DATA, sequence, offset,
                           OTA_STATUS_FLASH_ERROR);
    }

    ctx->crc32_state = OTA_CRC32Update(ctx->crc32_state, payload, length);
    ctx->received_bytes += length;

    ctx->last_data_valid    = 1U;
    ctx->last_data_length   = length;
    ctx->last_data_sequence = sequence;
    ctx->last_data_offset   = offset;
    memcpy(ctx->last_data, payload, length);
    ctx->expected_sequence++;

    return OTA_SendAck(radio, OTA_PACKET_DATA, sequence, offset,
                       OTA_STATUS_OK);
}

static uint8_t OTA_HandleEnd(LoRa *radio,
                                       OTA_Context *ctx,
                                       uint16_t sequence,
                                       uint32_t offset,
                                       const uint8_t *payload,
                                       uint8_t length)
{
    uint32_t end_size;
    uint32_t end_crc;
    uint32_t stream_crc;
    uint32_t flash_crc;
    uint32_t expected_chunks;
    app_metadata_t metadata;

    if (length != 8U)
    {
        return OTA_SendAck(radio, OTA_PACKET_END, sequence, offset,
                           OTA_STATUS_INVALID_PACKET);
    }

    end_size = OTA_ReadU32LE(&payload[0]);
    end_crc  = OTA_ReadU32LE(&payload[4]);

    /* If the END ACK was lost, acknowledge the already committed session. */
    if (ctx->complete && (ctx->chunk_size != 0U))
    {
        expected_chunks = (ctx->image_size + ctx->chunk_size - 1U) /
                          ctx->chunk_size;
        if ((end_size == ctx->image_size) &&
            (end_crc == ctx->expected_crc32) &&
            (offset == ctx->image_size) &&
            (sequence == (uint16_t)expected_chunks))
        {
            return OTA_SendAck(radio, OTA_PACKET_END, sequence, offset,
                               OTA_STATUS_OK);
        }
    }

    if (!ctx->active)
    {
        return OTA_SendAck(radio, OTA_PACKET_END, sequence, offset,
                           OTA_STATUS_NO_SESSION);
    }

    expected_chunks = (ctx->image_size + ctx->chunk_size - 1U) /
                      ctx->chunk_size;

    /* Continue with validation for the active transfer. */
    if ((end_size != ctx->image_size) ||
        (end_crc != ctx->expected_crc32) ||
        (offset != ctx->image_size) ||
        (ctx->received_bytes != ctx->image_size) ||
        (sequence != (uint16_t)expected_chunks))
    {
        return OTA_SendAck(radio, OTA_PACKET_END, sequence, offset,
                           OTA_STATUS_IMAGE_SIZE);
    }

    stream_crc = ctx->crc32_state ^ 0xFFFFFFFFUL;
    if (stream_crc != ctx->expected_crc32)
    {
        ctx->active = 0U;
        return OTA_SendAck(radio, OTA_PACKET_END, sequence, offset,
                           OTA_STATUS_IMAGE_CRC);
    }

    /* Independently verify the bytes actually stored in application Flash. */
    flash_crc = Bootloader_CalculateCRC32(
        (const uint8_t *)APP_FLASH_BASE, ctx->image_size);

    if (flash_crc != ctx->expected_crc32)
    {
        ctx->active = 0U;
        return OTA_SendAck(radio, OTA_PACKET_END, sequence, offset,
                           OTA_STATUS_IMAGE_CRC);
    }

    /* Metadata writer rechecks vector table and Flash CRC, then writes
       valid_marker last. Until that succeeds, the application is not valid. */
    metadata.magic           = APP_METADATA_MAGIC;
    metadata.image_size      = ctx->image_size;
    metadata.image_crc32     = ctx->expected_crc32;
    metadata.firmware_version = OTA_TARGET_FIRMWARE_VERSION;
    metadata.node_id         = OTA_TARGET_NODE_ID;
    metadata.valid_marker    = APP_METADATA_VALID;

    if (!Bootloader_WriteMetadata(&metadata))
    {
        ctx->active = 0U;
        return OTA_SendAck(radio, OTA_PACKET_END, sequence, offset,
                           OTA_STATUS_INVALID_IMAGE);
    }

    ctx->active = 0U;
    ctx->complete = 1U;

    return OTA_SendAck(radio, OTA_PACKET_END, sequence, offset,
                       OTA_STATUS_OK);
}


void OTA_LORA_InitContext(OTA_Context *ctx)
{
    if (ctx != NULL)
    {
        memset(ctx, 0, sizeof(*ctx));
    }
}

/*
 * One LoRa packet contains:
 * FF FF 00 00 | node_id | A5 5A | OTA frame body | CRC16
 *
 * The SX1278 delivers a complete packet, so no byte-stream sync scanner is
 * needed here. Bad CRC/length/address packets are silently discarded; the
 * sender will retry because it will not receive an ACK.
 */
uint8_t OTA_LORA_ProcessPacket(LoRa *radio, OTA_Context *ctx,
                               const uint8_t *packet, uint8_t packet_length)
{
    const uint8_t *frame;
    const uint8_t *payload;
    uint8_t payload_length;
    uint8_t packet_type;
    uint16_t sequence;
    uint16_t received_crc;
    uint16_t calculated_crc;
    uint32_t offset;
    uint16_t frame_length;

    if ((radio == NULL) || (ctx == NULL) || (packet == NULL))
    {
        return 0U;
    }

    /* Prefix (4) + node ID (1) + minimum OTA frame (12). */
    if (packet_length < 17U)
    {
        return 0U;
    }

    if ((packet[0] != OTA_RPI_PREFIX_0) ||
        (packet[1] != OTA_RPI_PREFIX_1) ||
        (packet[2] != OTA_RPI_PREFIX_2) ||
        (packet[3] != OTA_RPI_PREFIX_3))
    {
        return 0U;
    }

    /* This bootloader image is built for exactly one node. */
    if (packet[4] != (uint8_t)OTA_TARGET_NODE_ID)
    {
        return 0U;
    }

    frame = &packet[5];
    if ((frame[0] != OTA_SYNC_0) || (frame[1] != OTA_SYNC_1))
    {
        return 0U;
    }

    payload_length = frame[9];
    frame_length = (uint16_t)(12U + payload_length);

    /* Require exact packet length; reject truncated and trailing-byte frames. */
    if (((uint16_t)packet_length - 5U) != frame_length)
    {
        return 0U;
    }

    /* OTA payloads are capped at 128 bytes for this transport. */
    if (payload_length > OTA_MAX_CHUNK_SIZE)
    {
        return 0U;
    }

    received_crc = OTA_ReadU16LE(&frame[10U + payload_length]);
    calculated_crc = OTA_CRC16(&frame[2], (uint32_t)8U + payload_length);

    if (received_crc != calculated_crc)
    {
        return 0U;
    }

    packet_type = frame[2];
    sequence = OTA_ReadU16LE(&frame[3]);
    offset = OTA_ReadU32LE(&frame[5]);
    payload = &frame[10];

    switch (packet_type)
    {
        case OTA_PACKET_START:
            return OTA_HandleStart(radio, ctx, sequence, offset,
                                   payload, payload_length);

        case OTA_PACKET_DATA:
            return OTA_HandleData(radio, ctx, sequence, offset,
                                  payload, payload_length);

        case OTA_PACKET_END:
            return OTA_HandleEnd(radio, ctx, sequence, offset,
                                 payload, payload_length);

        default:
            return OTA_SendAck(radio, packet_type, sequence, offset,
                               OTA_STATUS_INVALID_PACKET);
    }
}
