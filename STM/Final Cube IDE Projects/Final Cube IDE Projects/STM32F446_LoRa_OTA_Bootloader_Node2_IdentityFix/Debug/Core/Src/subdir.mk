################################################################################
# Automatically-generated file. Do not edit!
# Toolchain: GNU Tools for STM32 (13.3.rel1)
################################################################################

# Add inputs and outputs from these tool invocations to the build variables 
C_SRCS += \
../Core/Src/LoRa.c \
../Core/Src/bootloader_app.c \
../Core/Src/bootloader_crc.c \
../Core/Src/bootloader_jump.c \
../Core/Src/bootloader_metadata.c \
../Core/Src/bootloader_metadata_write.c \
../Core/Src/bootloader_validate.c \
../Core/Src/main.c \
../Core/Src/ota_lora_receiver.c \
../Core/Src/ota_uart_receiver.c \
../Core/Src/stm32f4xx_hal_msp.c \
../Core/Src/stm32f4xx_it.c \
../Core/Src/syscalls.c \
../Core/Src/sysmem.c \
../Core/Src/system_stm32f4xx.c 

OBJS += \
./Core/Src/LoRa.o \
./Core/Src/bootloader_app.o \
./Core/Src/bootloader_crc.o \
./Core/Src/bootloader_jump.o \
./Core/Src/bootloader_metadata.o \
./Core/Src/bootloader_metadata_write.o \
./Core/Src/bootloader_validate.o \
./Core/Src/main.o \
./Core/Src/ota_lora_receiver.o \
./Core/Src/ota_uart_receiver.o \
./Core/Src/stm32f4xx_hal_msp.o \
./Core/Src/stm32f4xx_it.o \
./Core/Src/syscalls.o \
./Core/Src/sysmem.o \
./Core/Src/system_stm32f4xx.o 

C_DEPS += \
./Core/Src/LoRa.d \
./Core/Src/bootloader_app.d \
./Core/Src/bootloader_crc.d \
./Core/Src/bootloader_jump.d \
./Core/Src/bootloader_metadata.d \
./Core/Src/bootloader_metadata_write.d \
./Core/Src/bootloader_validate.d \
./Core/Src/main.d \
./Core/Src/ota_lora_receiver.d \
./Core/Src/ota_uart_receiver.d \
./Core/Src/stm32f4xx_hal_msp.d \
./Core/Src/stm32f4xx_it.d \
./Core/Src/syscalls.d \
./Core/Src/sysmem.d \
./Core/Src/system_stm32f4xx.d 


# Each subdirectory must supply rules for building sources it contributes
Core/Src/%.o Core/Src/%.su Core/Src/%.cyclo: ../Core/Src/%.c Core/Src/subdir.mk
	arm-none-eabi-gcc "$<" -mcpu=cortex-m4 -std=gnu11 -g3 -DDEBUG -DUSE_HAL_DRIVER -DSTM32F446xx -c -I../Core/Inc -I../Drivers/STM32F4xx_HAL_Driver/Inc -I../Drivers/STM32F4xx_HAL_Driver/Inc/Legacy -I../Drivers/CMSIS/Device/ST/STM32F4xx/Include -I../Drivers/CMSIS/Include -O0 -ffunction-sections -fdata-sections -Wall -fstack-usage -fcyclomatic-complexity -MMD -MP -MF"$(@:%.o=%.d)" -MT"$@" --specs=nano.specs -mfpu=fpv4-sp-d16 -mfloat-abi=hard -mthumb -o "$@"

clean: clean-Core-2f-Src

clean-Core-2f-Src:
	-$(RM) ./Core/Src/LoRa.cyclo ./Core/Src/LoRa.d ./Core/Src/LoRa.o ./Core/Src/LoRa.su ./Core/Src/bootloader_app.cyclo ./Core/Src/bootloader_app.d ./Core/Src/bootloader_app.o ./Core/Src/bootloader_app.su ./Core/Src/bootloader_crc.cyclo ./Core/Src/bootloader_crc.d ./Core/Src/bootloader_crc.o ./Core/Src/bootloader_crc.su ./Core/Src/bootloader_jump.cyclo ./Core/Src/bootloader_jump.d ./Core/Src/bootloader_jump.o ./Core/Src/bootloader_jump.su ./Core/Src/bootloader_metadata.cyclo ./Core/Src/bootloader_metadata.d ./Core/Src/bootloader_metadata.o ./Core/Src/bootloader_metadata.su ./Core/Src/bootloader_metadata_write.cyclo ./Core/Src/bootloader_metadata_write.d ./Core/Src/bootloader_metadata_write.o ./Core/Src/bootloader_metadata_write.su ./Core/Src/bootloader_validate.cyclo ./Core/Src/bootloader_validate.d ./Core/Src/bootloader_validate.o ./Core/Src/bootloader_validate.su ./Core/Src/main.cyclo ./Core/Src/main.d ./Core/Src/main.o ./Core/Src/main.su ./Core/Src/ota_lora_receiver.cyclo ./Core/Src/ota_lora_receiver.d ./Core/Src/ota_lora_receiver.o ./Core/Src/ota_lora_receiver.su ./Core/Src/ota_uart_receiver.cyclo ./Core/Src/ota_uart_receiver.d ./Core/Src/ota_uart_receiver.o ./Core/Src/ota_uart_receiver.su ./Core/Src/stm32f4xx_hal_msp.cyclo ./Core/Src/stm32f4xx_hal_msp.d ./Core/Src/stm32f4xx_hal_msp.o ./Core/Src/stm32f4xx_hal_msp.su ./Core/Src/stm32f4xx_it.cyclo ./Core/Src/stm32f4xx_it.d ./Core/Src/stm32f4xx_it.o ./Core/Src/stm32f4xx_it.su ./Core/Src/syscalls.cyclo ./Core/Src/syscalls.d ./Core/Src/syscalls.o ./Core/Src/syscalls.su ./Core/Src/sysmem.cyclo ./Core/Src/sysmem.d ./Core/Src/sysmem.o ./Core/Src/sysmem.su ./Core/Src/system_stm32f4xx.cyclo ./Core/Src/system_stm32f4xx.d ./Core/Src/system_stm32f4xx.o ./Core/Src/system_stm32f4xx.su

.PHONY: clean-Core-2f-Src

