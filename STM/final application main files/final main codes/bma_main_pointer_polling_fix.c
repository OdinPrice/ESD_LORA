
/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include <stdio.h>
#include <string.h>
#include "LoRa.h"
#include "bma400.h"
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
#define LORA_NSS_GPIO_Port  GPIOB
#define LORA_NSS_Pin        GPIO_PIN_6

#define LORA_RESET_GPIO_Port GPIOB
#define LORA_RESET_Pin       GPIO_PIN_0

/* DIO0/RxDone OTA wrapper layout: prefix[4], node, sync A5 5A, type. */
#define OTA_WRAPPER_NODE_OFFSET 4U
#define OTA_FRAME_OFFSET        5U
#define OTA_FRAME_TYPE_OFFSET  (OTA_FRAME_OFFSET + 2U)
#define OTA_FRAME_START         0xA5U
#define OTA_FRAME_START2        0x5AU
#define OTA_FRAME_TYPE_START    0x01U

/* Runtime OTA request: must match the bootloader value exactly. */
#define OTA_BOOT_REQUEST_MAGIC  0xA5A55A5AUL
#define OTA_COMMAND_LENGTH      6U

/* Read the node identity programmed by this board's bootloader.
 * The application BIN is identical across nodes; OTA packets cannot alter this.
 * Record layout at 0x0800FFF0: magic, node ID, inverse ID, magic2.
 */
#define NODE_ID_RECORD_ADDRESS  0x0800FFF0UL
#define NODE_ID_RECORD_MAGIC    0x4E4F4445UL
#define NODE_ID_RECORD_MAGIC2   0x4944454EUL

typedef struct
{
    uint32_t magic;
    uint32_t node_id;
    uint32_t node_id_inverse;
    uint32_t magic2;
} BootloaderNodeIdentityRecord;


/* BMA400 chip-select: SPI2 uses PC3 as manually controlled NSS. */
#define BMA400_CS_GPIO_Port     GPIOC
#define BMA400_CS_Pin           GPIO_PIN_3

/* Poll packet format: A5 5A VERSION TYPE DEST SEQ_L SEQ_H */
#define PACKET_START_1          0xA5U
#define PACKET_START_2          0x5AU
#define PROTOCOL_VERSION        0x01U
#define PACKET_TYPE_POLL        0x01U
#define PACKET_TYPE_RESPONSE    0x02U
#define POLL_PACKET_LENGTH      7U
#define RPI_PREFIX_LENGTH      4U
#define EXPECTED_RX_LENGTH     (RPI_PREFIX_LENGTH + POLL_PACKET_LENGTH)
#define SENSOR_PAYLOAD_LENGTH  6U
#define RESPONSE_PACKET_LENGTH (8U + SENSOR_PAYLOAD_LENGTH)
#define RESPONSE_DELAY_MS      20U
#define LORA_TX_TIMEOUT_MS     3000U

extern volatile uint8_t LoRa_RxProbe1;
extern volatile uint8_t LoRa_RxProbe2;
/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
I2C_HandleTypeDef hi2c1;

SPI_HandleTypeDef hspi1;
SPI_HandleTypeDef hspi2;

UART_HandleTypeDef huart2;

/* USER CODE BEGIN PV */
LoRa LoRaModule;
static uint8_t node_id = 0U;

uint8_t rxBuffer[64];
uint8_t txBuffer[RESPONSE_PACKET_LENGTH];
uint8_t rxLength = 0U;
uint8_t txStatus = 0U;

BMA400_t bma400;
BMA400_AccelData_t acceleration;
HAL_StatusTypeDef bma400Status;

/* USART2 receives the UPDATE command asynchronously, including during LoRa TX. */
static uint8_t ota_uart_rx_byte;
static volatile uint8_t ota_update_requested = 0U;
static volatile uint8_t lora_rx_done_pending = 0U;
static uint8_t ota_command_index = 0U;
static uint8_t lora_ready = 0U;
static uint8_t bma400_ready = 0U;
static const uint8_t ota_update_command[OTA_COMMAND_LENGTH] =
    {'U', 'P', 'D', 'A', 'T', 'E'};
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_USART2_UART_Init(void);
static void MX_SPI1_Init(void);
static void MX_I2C1_Init(void);
static void MX_SPI2_Init(void);
/* USER CODE BEGIN PFP */
uint8_t SX1278_ReadRegister(uint8_t address);
int __io_putchar(int ch);
static int16_t AccelerationG_To_mg(float accelerationG);
static void OTA_RequestBootloaderAndReset(void);
static uint8_t Bootloader_ReadNodeIdentity(void);
/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
static uint8_t Bootloader_ReadNodeIdentity(void)
{
    const volatile BootloaderNodeIdentityRecord *record =
        (const volatile BootloaderNodeIdentityRecord *)NODE_ID_RECORD_ADDRESS;

    uint32_t id = record->node_id;

    if ((record->magic != NODE_ID_RECORD_MAGIC) ||
        (record->magic2 != NODE_ID_RECORD_MAGIC2) ||
        (record->node_id_inverse != ~id) ||
        ((id != 1U) && (id != 2U)))
    {
        return 0U; /* Invalid/unprogrammed identity: fail closed. */
    }

    return (uint8_t)id;
}


/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{
  HAL_Init();
  SystemClock_Config();

  MX_GPIO_Init();
  HAL_NVIC_SetPriority(EXTI1_IRQn, 6U, 0U);
  HAL_NVIC_EnableIRQ(EXTI1_IRQn);

  MX_USART2_UART_Init();

  node_id = Bootloader_ReadNodeIdentity();
  if (node_id == 0U)
  {
      printf("ERROR: bootloader node identity record invalid.\r\n");
      Error_Handler();
  }
  printf("Bootloader-assigned Node ID: 0x%02X\r\n", node_id);


  /* Enable USART2 IRQ for the one-byte interrupt-driven command receiver. */
  HAL_NVIC_SetPriority(USART2_IRQn, 5U, 0U);
  HAL_NVIC_EnableIRQ(USART2_IRQn);

  /* Arm command reception before initializing external devices. */
  if (HAL_UART_Receive_IT(&huart2, &ota_uart_rx_byte, 1U) != HAL_OK)
  {
      printf("Warning: could not start OTA command reception.\r\n");
  }

  MX_SPI1_Init();
  MX_I2C1_Init();
  MX_SPI2_Init();

  printf("\r\nBMA400 LoRa poll-node starting...\r\n");

  /* Configure and initialize the SX1278 LoRa module. */
  LoRaModule = newLoRa();

  LoRaModule.hSPIx = &hspi1;
  LoRaModule.CS_port = LORA_NSS_GPIO_Port;
  LoRaModule.CS_pin = LORA_NSS_Pin;
  LoRaModule.reset_port = LORA_RESET_GPIO_Port;
  LoRaModule.reset_pin = LORA_RESET_Pin;

  /* Retain the output power used in the standalone LoRa test. */
  LoRaModule.power = LORA_POWER_17DBM;

  /*
   * Same retry-until-success behavior as the verified bootloader:
   * retry LoRa_init() every 500 ms until it returns LORA_OK.
   */
  printf("Initializing SX1278 / RA-02...\r\n");

  while (1)
  {
      uint16_t loraInitStatus = LoRa_init(&LoRaModule);

      if (loraInitStatus == LORA_OK)
      {
          lora_ready = 1U;
          uint8_t opMode = LoRa_read(&LoRaModule, REG_OP_MODE);
          printf("SX1278 OP_MODE register: 0x%02X\r\n", opMode);
          printf("LoRa initialization successful. Frequency: %d MHz\r\n",
                 LoRaModule.frequency);
          break;
      }

      lora_ready = 0U;
      printf("LoRa initialization failed; status = 0x%04X\r\n",
             (unsigned int)loraInitStatus);
      printf("Retrying in 500 ms...\r\n");
      HAL_Delay(500U);
  }

  /*
   * Initialize BMA400 on SPI2.
   * The driver verifies chip ID 0x90 and configures +/-2g at 100 Hz.
   * PC3 is the manually controlled chip-select pin.
   */
  bma400Status = BMA400_Init(&bma400,
                             &hspi2,
                             BMA400_CS_GPIO_Port,
                             BMA400_CS_Pin);

  if (bma400Status != HAL_OK)
  {
      printf("BMA400 initialization failed! HAL status = %d\r\n",
             (int)bma400Status);
      printf("Continuing without the sensor; LoRa and UART OTA remain available.\r\n");
      bma400_ready = 0U;
  }
  else
  {
      bma400_ready = 1U;
      printf("BMA400 initialization successful. Chip ID = 0x%02X\r\n",
             bma400.chip_id);
  }

  /* Receive LoRa frames even if sensor initialization failed. */
  if (lora_ready != 0U)
  {
      LoRa_startReceiving(&LoRaModule);
      printf("SX1278 RX OP_MODE: 0x%02X\r\n",
             LoRa_read(&LoRaModule, REG_OP_MODE));
      printf("Node ID: 0x%02X\r\n", node_id);
      printf("LoRa node ready. Listening for poll packets...\r\n");
  }
  else
  {
      printf("Radio unavailable. Waiting for UART OTA command.\r\n");
  }

  while (1)
  {
    /* Handle a PC-requested update before normal node work. */
    if (ota_update_requested != 0U)
    {
        ota_update_requested = 0U;
        OTA_RequestBootloaderAndReset();
    }
    if (lora_ready != 0U)
    {
        /* Poll SX1278 RxDone directly, as in the working bootloader.
           DIO0/EXTI is optional: a missing edge must not stop reception. */
        lora_rx_done_pending = 0U;
        rxLength = LoRa_receive(&LoRaModule, rxBuffer, sizeof(rxBuffer));

        if (rxLength > 0U)
        {
            printf("\r\nReceived %u bytes: ", (unsigned int)rxLength);
            for (uint8_t i = 0U; i < rxLength; i++)
                printf("%02X ", rxBuffer[i]);
            printf("\r\n");

            /* OTA START: FF FF 00 00 | node | A5 5A | type=1 ... */
            if ((rxLength >= (OTA_FRAME_TYPE_OFFSET + 1U)) &&
                (rxBuffer[0] == 0xFFU) && (rxBuffer[1] == 0xFFU) &&
                (rxBuffer[2] == 0x00U) && (rxBuffer[3] == 0x00U) &&
                (rxBuffer[OTA_WRAPPER_NODE_OFFSET] == node_id) &&
                (rxBuffer[OTA_FRAME_OFFSET] == OTA_FRAME_START) &&
                (rxBuffer[OTA_FRAME_OFFSET + 1U] == OTA_FRAME_START2) &&
                (rxBuffer[OTA_FRAME_TYPE_OFFSET] == OTA_FRAME_TYPE_START))
            {
                printf("OTA_START for BMA400 node received. Switching to bootloader.\r\n");
                OTA_RequestBootloaderAndReset();
            }

            /* RPi library prefix = FF FF 00 00; actual poll starts at offset 4. */
            if (rxLength != EXPECTED_RX_LENGTH)
            {
                printf("Rejected: expected %u bytes (4-byte prefix + 7-byte poll), got %u.\r\n",
                       (unsigned int)EXPECTED_RX_LENGTH, (unsigned int)rxLength);
            }
            else
            {
                uint8_t *poll = &rxBuffer[RPI_PREFIX_LENGTH];

                printf("Ignoring 4-byte prefix: %02X %02X %02X %02X\r\n",
                       rxBuffer[0], rxBuffer[1], rxBuffer[2], rxBuffer[3]);

                if (poll[0] != PACKET_START_1 || poll[1] != PACKET_START_2)
                    printf("Rejected: invalid poll start marker.\r\n");
                else if (poll[2] != PROTOCOL_VERSION)
                    printf("Rejected: unsupported protocol version 0x%02X.\r\n", poll[2]);
                else if (poll[3] != PACKET_TYPE_POLL)
                    printf("Rejected: packet is not a POLL (type 0x%02X).\r\n", poll[3]);
                else
                {
                    uint8_t destinationID = poll[4];
                    uint16_t sequenceNumber = (uint16_t)poll[5] |
                                              ((uint16_t)poll[6] << 8);

                    if (destinationID == node_id)
                    {
                        printf("Valid poll for node 0x%02X, sequence %u.\r\n",
                               node_id, (unsigned int)sequenceNumber);
                        HAL_Delay(RESPONSE_DELAY_MS);

                        /* Read one consistent X/Y/Z acceleration sample. */
                        if ((bma400_ready != 0U) &&
                            (BMA400_ReadAcceleration(&bma400, &acceleration) == HAL_OK))
                        {
                            int16_t x_mg = AccelerationG_To_mg(acceleration.x_g);
                            int16_t y_mg = AccelerationG_To_mg(acceleration.y_g);
                            int16_t z_mg = AccelerationG_To_mg(acceleration.z_g);
                            uint16_t x_bits = (uint16_t)x_mg;
                            uint16_t y_bits = (uint16_t)y_mg;
                            uint16_t z_bits = (uint16_t)z_mg;

                            /* Response: A5 5A VER TYPE NODE SEQ_L SEQ_H LEN X Y Z */
                            txBuffer[0] = PACKET_START_1;
                            txBuffer[1] = PACKET_START_2;
                            txBuffer[2] = PROTOCOL_VERSION;
                            txBuffer[3] = PACKET_TYPE_RESPONSE;
                            txBuffer[4] = node_id;
                            txBuffer[5] = (uint8_t)(sequenceNumber & 0xFFU);
                            txBuffer[6] = (uint8_t)(sequenceNumber >> 8);
                            txBuffer[7] = SENSOR_PAYLOAD_LENGTH;
                            txBuffer[8]  = (uint8_t)(x_bits & 0xFFU);
                            txBuffer[9]  = (uint8_t)(x_bits >> 8);
                            txBuffer[10] = (uint8_t)(y_bits & 0xFFU);
                            txBuffer[11] = (uint8_t)(y_bits >> 8);
                            txBuffer[12] = (uint8_t)(z_bits & 0xFFU);
                            txBuffer[13] = (uint8_t)(z_bits >> 8);

                            printf("Acceleration: X=%d mg, Y=%d mg, Z=%d mg\r\n",
                                   (int)x_mg, (int)y_mg, (int)z_mg);
                            printf("TX response: ");
                            for (uint8_t i = 0U; i < RESPONSE_PACKET_LENGTH; i++)
                                printf("%02X ", txBuffer[i]);
                            printf("\r\n");

                            txStatus = LoRa_transmit(&LoRaModule, txBuffer,
                                                     RESPONSE_PACKET_LENGTH,
                                                     LORA_TX_TIMEOUT_MS);
                            if (txStatus != 0U)
                                printf("Response transmitted successfully.\r\n");
                            else
                            {
                                printf("Response transmission failed / timed out.\r\n");
                                LoRa_startReceiving(&LoRaModule);
                            }
                        }
                        else
                        {
                            printf("BMA400 unavailable or acceleration read failed; no response sent.\r\n");
                        }
                    }
                    else
                    {
                        printf("Poll for node 0x%02X; this is node 0x%02X. Ignoring.\r\n",
                               destinationID, node_id);
                    }
                }
            }
        }
    }

    /* Keep the loop responsive if an external sensor/radio is unavailable. */
    HAL_Delay(2U);
  }
}
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE3);

  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSI;
  RCC_OscInitStruct.PLL.PLLM = 16;
  RCC_OscInitStruct.PLL.PLLN = 336;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV4;
  RCC_OscInitStruct.PLL.PLLQ = 2;
  RCC_OscInitStruct.PLL.PLLR = 2;

  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
      Error_Handler();

  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK |
                                RCC_CLOCKTYPE_SYSCLK |
                                RCC_CLOCKTYPE_PCLK1 |
                                RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_2) != HAL_OK)
      Error_Handler();
}

static void MX_I2C1_Init(void)
{
  hi2c1.Instance = I2C1;
  hi2c1.Init.ClockSpeed = 100000;
  hi2c1.Init.DutyCycle = I2C_DUTYCYCLE_2;
  hi2c1.Init.OwnAddress1 = 0;
  hi2c1.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
  hi2c1.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
  hi2c1.Init.OwnAddress2 = 0;
  hi2c1.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
  hi2c1.Init.NoStretchMode = I2C_NOSTRETCH_DISABLE;

  if (HAL_I2C_Init(&hi2c1) != HAL_OK)
      Error_Handler();
}

static void MX_SPI1_Init(void)
{
  hspi1.Instance = SPI1;
  hspi1.Init.Mode = SPI_MODE_MASTER;
  hspi1.Init.Direction = SPI_DIRECTION_2LINES;
  hspi1.Init.DataSize = SPI_DATASIZE_8BIT;
  hspi1.Init.CLKPolarity = SPI_POLARITY_LOW;
  hspi1.Init.CLKPhase = SPI_PHASE_1EDGE;
  hspi1.Init.NSS = SPI_NSS_SOFT;
  hspi1.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_16;
  hspi1.Init.FirstBit = SPI_FIRSTBIT_MSB;
  hspi1.Init.TIMode = SPI_TIMODE_DISABLE;
  hspi1.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
  hspi1.Init.CRCPolynomial = 10;

  if (HAL_SPI_Init(&hspi1) != HAL_OK)
      Error_Handler();
}
static void MX_SPI2_Init(void)
{
  hspi2.Instance = SPI2;
  hspi2.Init.Mode = SPI_MODE_MASTER;
  hspi2.Init.Direction = SPI_DIRECTION_2LINES;
  hspi2.Init.DataSize = SPI_DATASIZE_8BIT;
  hspi2.Init.CLKPolarity = SPI_POLARITY_LOW;
  hspi2.Init.CLKPhase = SPI_PHASE_1EDGE;
  hspi2.Init.NSS = SPI_NSS_SOFT;
  hspi2.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_64;
  hspi2.Init.FirstBit = SPI_FIRSTBIT_MSB;
  hspi2.Init.TIMode = SPI_TIMODE_DISABLE;
  hspi2.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
  hspi2.Init.CRCPolynomial = 10;

  if (HAL_SPI_Init(&hspi2) != HAL_OK)
      Error_Handler();
}

static void MX_USART2_UART_Init(void)
{
  huart2.Instance = USART2;
  huart2.Init.BaudRate = 115200;
  huart2.Init.WordLength = UART_WORDLENGTH_8B;
  huart2.Init.StopBits = UART_STOPBITS_1;
  huart2.Init.Parity = UART_PARITY_NONE;
  huart2.Init.Mode = UART_MODE_TX_RX;
  huart2.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart2.Init.OverSampling = UART_OVERSAMPLING_16;

  if (HAL_UART_Init(&huart2) != HAL_OK)
      Error_Handler();
}

static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};

  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOH_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();

  HAL_GPIO_WritePin(GPIOC, GPIO_PIN_3, GPIO_PIN_SET);
  HAL_GPIO_WritePin(GPIOB, LORA_RESET_Pin | LORA_NSS_Pin, GPIO_PIN_SET);

  GPIO_InitStruct.Pin = B1_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_IT_FALLING;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(B1_GPIO_Port, &GPIO_InitStruct);

  GPIO_InitStruct.Pin = GPIO_PIN_3;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);

  GPIO_InitStruct.Pin = LORA_RESET_Pin | LORA_NSS_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

  GPIO_InitStruct.Pin = LORA_DIO0_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_IT_RISING;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(LORA_DIO0_GPIO_Port, &GPIO_InitStruct);
}

/* USER CODE BEGIN 4 */
static int16_t AccelerationG_To_mg(float accelerationG)
{
    float milliG = accelerationG * 1000.0f;

    if (milliG >= 0.0f)
        return (int16_t)(milliG + 0.5f);

    return (int16_t)(milliG - 0.5f);
}

uint8_t SX1278_ReadRegister(uint8_t address)
{
    uint8_t tx[2] = { (uint8_t)(address & 0x7F), 0x00 };
    uint8_t rx[2] = {0};

    HAL_GPIO_WritePin(LORA_NSS_GPIO_Port, LORA_NSS_Pin, GPIO_PIN_RESET);
    HAL_SPI_TransmitReceive(&hspi1, tx, rx, 2, 100);
    HAL_GPIO_WritePin(LORA_NSS_GPIO_Port, LORA_NSS_Pin, GPIO_PIN_SET);

    return rx[1];
}

int __io_putchar(int ch)
{
    uint8_t ch8 = (uint8_t)ch;
    HAL_UART_Transmit(&huart2, &ch8, 1, HAL_MAX_DELAY);
    return ch;
}

void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
    if (GPIO_Pin == LORA_DIO0_Pin)
        lora_rx_done_pending = 1U;
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART2)
    {
        uint8_t received = ota_uart_rx_byte;

        if ((received == '\r') || (received == '\n'))
        {
            if (ota_command_index == OTA_COMMAND_LENGTH)
                ota_update_requested = 1U;

            ota_command_index = 0U;
        }
        else if (ota_command_index < OTA_COMMAND_LENGTH)
        {
            if (received == ota_update_command[ota_command_index])
                ota_command_index++;
            else
                ota_command_index = (received == 'U') ? 1U : 0U;
        }
        else
        {
            ota_command_index = (received == 'U') ? 1U : 0U;
        }

        (void)HAL_UART_Receive_IT(&huart2, &ota_uart_rx_byte, 1U);
    }
}

static void OTA_RequestBootloaderAndReset(void)
{
    printf("\r\nOTA update requested. Rebooting into bootloader...\r\n");
    HAL_Delay(100U);

    __HAL_RCC_PWR_CLK_ENABLE();
    HAL_PWR_EnableBkUpAccess();
    RTC->BKP0R = OTA_BOOT_REQUEST_MAGIC;

    __DSB();
    __ISB();
    NVIC_SystemReset();

    while (1) { }
}
/* USER CODE END 4 */

void Error_Handler(void)
{
  __disable_irq();
  while (1) { }
}

#ifdef USE_FULL_ASSERT
void assert_failed(uint8_t *file, uint32_t line)
{
  /* Add assert reporting here if required. */
}
#endif