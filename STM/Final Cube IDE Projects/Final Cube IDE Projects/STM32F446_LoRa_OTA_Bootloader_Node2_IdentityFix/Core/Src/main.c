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
//#include "bootloader_metadata_write.h"
#include "bootloader_metadata.h"
#include "bootloader_validate.h"
#include "bootloader_jump.h"
#include "LoRa.h"
#include "ota_lora_receiver.h"
#include <string.h>
#include <stdio.h>
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
#define LORA_NSS_GPIO_Port   GPIOB
#define LORA_NSS_Pin         GPIO_PIN_6
#define LORA_RESET_GPIO_Port GPIOB
#define LORA_RESET_Pin       GPIO_PIN_0
#define OTA_RX_BUFFER_SIZE   255U
#define NODE_ID_RECORD_ADDRESS 0x0800FFF0UL
/*
 * Identity is compiled into this bootloader image.
 * Build the Node 1 bootloader with 0x01U, or Node 2 with 0x02U.
 * The linker must place the identity record at NODE_ID_RECORD_ADDRESS.
 */
//#define BOOTLOADER_NODE_ID_VALUE       0x02U
#define BOOTLOADER_NODE_ID_VALUE       0x01U
#define NODE_ID_RECORD_MAGIC          0x4E4F4445UL
#define NODE_ID_RECORD_MAGIC2         0x4944454EUL
/* Raspberry Pi wrapper prefix. The node-ID position depends on frame type. */
#define OTA_RPI_PREFIX_LENGTH       4U
#define OTA_POLL_SYNC_OFFSET        4U
#define OTA_DATA_SYNC_OFFSET        5U
#define OTA_POLL_NODE_ID_OFFSET     8U
#define OTA_DATA_NODE_ID_OFFSET     4U
#define OTA_SYNC_BYTE_1             0xA5U
#define OTA_SYNC_BYTE_2             0x5AU

/* Runtime update request marker shared with the application. */
#define OTA_BOOT_REQUEST_MAGIC    0xA5A55A5AUL

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
UART_HandleTypeDef huart2;
SPI_HandleTypeDef hspi1;

/* USER CODE BEGIN PV */
LoRa LoRaModule;
static OTA_Context ota_rx;
static uint8_t ota_rx_buffer[OTA_RX_BUFFER_SIZE];
static uint8_t bootloader_node_id = 0U;
uint32_t *record =
    (uint32_t *)NODE_ID_RECORD_ADDRESS;

/*
 * This constant is part of the bootloader image, not writable OTA data.
 * The linker script must map section .node_identity to 0x0800FFF0.
 * Words: magic, node ID, bitwise inverse, second magic.
 */
__attribute__((section(".node_identity"), used, aligned(4)))
const uint32_t BootloaderNodeIdentityRecord[4] =
{
    NODE_ID_RECORD_MAGIC,
    (uint32_t)BOOTLOADER_NODE_ID_VALUE,
    (uint32_t)(~BOOTLOADER_NODE_ID_VALUE),
    NODE_ID_RECORD_MAGIC2
};

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_USART2_UART_Init(void);
static void MX_SPI1_Init(void);
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */


/* UART2 debug output: ST-LINK Virtual COM Port, 115200-8-N-1. */
static void Debug_Print(const char *message)
{
    if (message != NULL)
    {
        (void)HAL_UART_Transmit(&huart2, (uint8_t *)message,
                                (uint16_t)strlen(message), 100U);
    }
}

static void Debug_PrintHexByte(uint8_t value)
{
    static const char hex[] = "0123456789ABCDEF";
    char out[3];

    out[0] = hex[(value >> 4) & 0x0FU];
    out[1] = hex[value & 0x0FU];
    out[2] = '\0';
    Debug_Print(out);
}

static void Debug_PrintHexWord(uint32_t value)
{
    Debug_PrintHexByte((uint8_t)(value >> 24));
    Debug_PrintHexByte((uint8_t)(value >> 16));
    Debug_PrintHexByte((uint8_t)(value >> 8));
    Debug_PrintHexByte((uint8_t)value);
}

static void Debug_PrintPacket(const uint8_t *data, uint8_t length)
{
    Debug_Print("RX packet (");
    Debug_PrintHexByte(length);
    Debug_Print(" bytes): ");

    for (uint16_t i = 0U; i < length; i++)
    {
        Debug_PrintHexByte(data[i]);
        Debug_Print(" ");
    }

    Debug_Print("\r\n");
}

/*
 * Read the bootloader-embedded identity record from its fixed flash address.
 * This only reads memory; it does not jump to or execute the record.
 */
static uint8_t Bootloader_ReadNodeIdentity(uint8_t *node_id)
{
    const volatile uint32_t *record =
        (const volatile uint32_t *)NODE_ID_RECORD_ADDRESS;

    if ((record[0] != NODE_ID_RECORD_MAGIC) ||
        (record[3] != NODE_ID_RECORD_MAGIC2) ||
        (record[2] != ~record[1]) ||
        ((record[1] != 0x01U) && (record[1] != 0x02U)))
    {
        return 0U;
    }

    *node_id = (uint8_t)record[1];
    return 1U;
}

/* Read and consume the one-shot application request to enter OTA recovery. */
static uint8_t Bootloader_ConsumeUpdateRequest(void)
{
    __HAL_RCC_PWR_CLK_ENABLE();
    HAL_PWR_EnableBkUpAccess();

    if (RTC->BKP0R == OTA_BOOT_REQUEST_MAGIC)
    {
        /* Clear immediately so a later reset does not reuse a stale request. */
        RTC->BKP0R = 0U;
        __DSB();
        __ISB();
        return 1U;
    }

    return 0U;
}

/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_USART2_UART_Init();
  Debug_Print("\r\n=== STM32F446 LoRa OTA Bootloader ===\r\n");
  Debug_Print("USART2 debug console ready (115200 8-N-1).\r\n");

  MX_SPI1_Init();
  Debug_Print("SPI1 initialized (PA5/PA6/PA7).\r\n");
  /* USER CODE BEGIN 2 */

  /*
   * Read the identity embedded in this bootloader image. If invalid, fail
   * closed: remain in recovery and do not accept OTA packets for any node.
   */
  if (Bootloader_ReadNodeIdentity(&bootloader_node_id) != 0U)
  {
      Debug_Print("Bootloader node ID from flash: 0x");
      Debug_PrintHexByte(bootloader_node_id);
      Debug_Print("\r\n");
  }
  else
  {
      const volatile uint32_t *record =
          (const volatile uint32_t *)NODE_ID_RECORD_ADDRESS;

      Debug_Print("ERROR: bootloader node identity record invalid. Raw words @0x0800FFF0: ");
      Debug_PrintHexWord(record[0]); Debug_Print(" ");
      Debug_PrintHexWord(record[1]); Debug_Print(" ");
      Debug_PrintHexWord(record[2]); Debug_Print(" ");
      Debug_PrintHexWord(record[3]); Debug_Print("\r\n");
  }

  /*
   * If identity is valid and no update was requested, launch the application.
   * Invalid identity keeps this device in recovery mode.
   */
  if ((bootloader_node_id != 0U) &&
      (Bootloader_ConsumeUpdateRequest() == 0U))
  {
      Debug_Print("No update request flag. Checking installed application...\r\n");
      if (Bootloader_JumpToApplication())
      {
          /* A successful jump does not return. */
      }
      Debug_Print("Application invalid; staying in bootloader recovery.\r\n");
  }
  else
  {
      Debug_Print("Update request flag detected; staying in recovery.\r\n");
  }

  OTA_LORA_InitContext(&ota_rx);

  /* Configure the same SX1278 connection and radio settings as the BMA400 app. */
  LoRaModule = newLoRa();
  LoRaModule.hSPIx = &hspi1;
  LoRaModule.CS_port = LORA_NSS_GPIO_Port;
  LoRaModule.CS_pin = LORA_NSS_Pin;
  LoRaModule.reset_port = LORA_RESET_GPIO_Port;
  LoRaModule.reset_pin = LORA_RESET_Pin;
  LoRaModule.power = LORA_POWER_17DBM;

  /* Stay in recovery and retry radio initialization if the RA-02 is absent. */
  Debug_Print("Initializing SX1278 / RA-02 at 433 MHz...\r\n");

  while (1)
  {
      uint16_t lora_status = LoRa_init(&LoRaModule);

      if (lora_status == LORA_OK)
      {
          Debug_Print("LoRa initialization successful.\r\n");
          break;
      }

      Debug_Print("LoRa initialization failed; status = 0x");
      Debug_PrintHexByte((uint8_t)(lora_status >> 8));
      Debug_PrintHexByte((uint8_t)lora_status);
      Debug_Print(". Check RA-02 power, SPI and NSS/RESET wiring. Retrying...\r\n");

      HAL_GPIO_TogglePin(GPIOC, GPIO_PIN_8);
      HAL_Delay(500U);
  }

  HAL_GPIO_WritePin(GPIOC, GPIO_PIN_8, GPIO_PIN_RESET);
  LoRa_startReceiving(&LoRaModule);
  Debug_Print("LoRa receiver active. Waiting for addressed OTA packets...\r\n");

  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    uint8_t rx_length;

    /* LoRa_receive() returns one complete packet or zero when none is ready. */
    rx_length = LoRa_receive(&LoRaModule, ota_rx_buffer,
                             (uint8_t)sizeof(ota_rx_buffer));

    if (rx_length > 0U)
    {
        uint8_t ack_transmitted;

        Debug_PrintPacket(ota_rx_buffer, rx_length);

        /*
         * The received packet formats observed from the Raspberry Pi are:
         *
         * Poll/control (11 bytes):
         * FF FF 00 00 A5 5A 01 01 NODE_ID ...
         *                              ^ index 8
         *
         * OTA data (27 bytes):
         * FF FF 00 00 NODE_ID A5 5A 01 ...
         *             ^ index 4
         *
         * Identify the layout from the A5 5A sync position, then filter
         * by destination before passing the original packet to the OTA
         * handler. Do not strip or rearrange packet bytes here.
         */

        if (rx_length < OTA_RPI_PREFIX_LENGTH)
        {
            Debug_Print("OTA REJECT: packet too short for Raspberry Pi prefix.\r\n");
            continue;
        }

        if ((ota_rx_buffer[0] != 0xFFU) ||
            (ota_rx_buffer[1] != 0xFFU) ||
            (ota_rx_buffer[2] != 0x00U) ||
            (ota_rx_buffer[3] != 0x00U))
        {
            Debug_Print("OTA REJECT: invalid Raspberry Pi packet prefix.\r\n");
            continue;
        }

        uint8_t node_id_offset;

        if ((rx_length >= (OTA_POLL_SYNC_OFFSET + 2U)) &&
            (ota_rx_buffer[OTA_POLL_SYNC_OFFSET] == OTA_SYNC_BYTE_1) &&
            (ota_rx_buffer[OTA_POLL_SYNC_OFFSET + 1U] == OTA_SYNC_BYTE_2))
        {
            /* Poll/control packet: node ID at absolute byte index 8. */
            node_id_offset = OTA_POLL_NODE_ID_OFFSET;
            Debug_Print("Packet format: poll/control.\r\n");
        }
        else if ((rx_length >= (OTA_DATA_SYNC_OFFSET + 2U)) &&
                 (ota_rx_buffer[OTA_DATA_SYNC_OFFSET] == OTA_SYNC_BYTE_1) &&
                 (ota_rx_buffer[OTA_DATA_SYNC_OFFSET + 1U] == OTA_SYNC_BYTE_2))
        {
            /* OTA data packet: node ID at absolute byte index 4. */
            node_id_offset = OTA_DATA_NODE_ID_OFFSET;
            Debug_Print("Packet format: OTA data.\r\n");
        }
        else
        {
            Debug_Print("OTA REJECT: unknown packet format; sync A5 5A not found at expected offset.\r\n");
            continue;
        }

        if (rx_length <= node_id_offset)
        {
            Debug_Print("OTA REJECT: packet does not contain destination node ID.\r\n");
            continue;
        }

        uint8_t target_node_id = ota_rx_buffer[node_id_offset];

        if ((bootloader_node_id == 0U) ||
            (target_node_id != bootloader_node_id))
        {
            Debug_Print("OTA REJECT: packet target node ID = 0x");
            Debug_PrintHexByte(target_node_id);
            Debug_Print("; this bootloader node ID = 0x");
            Debug_PrintHexByte(bootloader_node_id);
            Debug_Print(". No OTA processing or ACK.\r\n");
            continue;
        }

        Debug_Print("OTA ACCEPT: packet addressed to this bootloader, node ID = 0x");
        Debug_PrintHexByte(target_node_id);
        Debug_Print(". Processing OTA frame...\r\n");

        ack_transmitted = OTA_LORA_ProcessPacket(&LoRaModule, &ota_rx,
                                                  ota_rx_buffer, rx_length);
        if (ack_transmitted != 0U)
        {
            Debug_Print("OTA packet handled; ACK transmitted.\r\n");
        }
        else
        {
            Debug_Print("Matching-node packet ignored/rejected by OTA handler, or ACK transmission failed.\r\n");
        }

        /*
         * The END handler has sent its ACK after CRC/vector validation and
         * metadata commit. Reset into the normal boot path so the bootloader
         * validates the committed image and jumps to the new application.
         */
        if (ota_rx.complete != 0U)
        {
            HAL_GPIO_WritePin(GPIOC, GPIO_PIN_8, GPIO_PIN_SET);
            Debug_Print("OTA COMPLETE: image verified and metadata committed.\r\n");
            Debug_Print("Rebooting into the newly installed application...\r\n");

            /* Allow the final ACK and debug output to finish before reset. */
            HAL_Delay(500U);
            NVIC_SystemReset();

            while (1)
            {
                __NOP();
            }
        }
    }
    else
    {
        HAL_Delay(1U);
    }

    /* USER CODE BEGIN 3 */
  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Configure the main internal regulator output voltage
  */
  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE3);

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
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
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_2) != HAL_OK)
  {
    Error_Handler();
  }
}

/**
  * @brief USART2 Initialization Function
  * @param None
  * @retval None
  */
static void MX_USART2_UART_Init(void)
{

  /* USER CODE BEGIN USART2_Init 0 */

  /* USER CODE END USART2_Init 0 */

  /* USER CODE BEGIN USART2_Init 1 */

  /* USER CODE END USART2_Init 1 */
  huart2.Instance = USART2;
  huart2.Init.BaudRate = 115200;
  huart2.Init.WordLength = UART_WORDLENGTH_8B;
  huart2.Init.StopBits = UART_STOPBITS_1;
  huart2.Init.Parity = UART_PARITY_NONE;
  huart2.Init.Mode = UART_MODE_TX_RX;
  huart2.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart2.Init.OverSampling = UART_OVERSAMPLING_16;
  if (HAL_UART_Init(&huart2) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USART2_Init 2 */

  /* USER CODE END USART2_Init 2 */

}

/**
  * @brief SPI1 Initialization Function for SX1278 (same settings as app).
  */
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
  {
    Error_Handler();
  }
}

/**
  * @brief GPIO Initialization Function
  * @param None
  * @retval None
  */
static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};
  /* USER CODE BEGIN MX_GPIO_Init_1 */

  /* USER CODE END MX_GPIO_Init_1 */

  /* GPIO Ports Clock Enable */
  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOH_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOC, GPIO_PIN_8, GPIO_PIN_RESET);

  /* Keep SX1278 NSS and RESET inactive/high during SPI initialization. */
  HAL_GPIO_WritePin(GPIOB, LORA_NSS_Pin | LORA_RESET_Pin, GPIO_PIN_SET);

  /*Configure GPIO pin : B1_Pin */
  GPIO_InitStruct.Pin = B1_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_IT_FALLING;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(B1_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pin : PC8 */
  GPIO_InitStruct.Pin = GPIO_PIN_8;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);

  /* Configure SX1278 NSS and RESET pins. */
  GPIO_InitStruct.Pin = LORA_NSS_Pin | LORA_RESET_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

  /* USER CODE BEGIN MX_GPIO_Init_2 */

  /* USER CODE END MX_GPIO_Init_2 */
}

/* USER CODE BEGIN 4 */

/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}

#ifdef  USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
