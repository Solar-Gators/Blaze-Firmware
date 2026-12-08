//
// Created by ahmed on 12/1/2026.
//
//
// LTC3300-2 active balancer driver
//

#ifndef BLAZEFIRMWARE_LTC3300_2_H
#define BLAZEFIRMWARE_LTC3300_2_H

#include <cstdint>

// each board only has its own family's HAL on the include path, so use whichever one exists
#if __has_include("stm32l4xx_hal.h")
#include "stm32l4xx_hal.h"
#elif __has_include("stm32g4xx_hal.h")
#include "stm32g4xx_hal.h"
#elif __has_include("stm32u5xx_hal.h")
#include "stm32u5xx_hal.h"
#endif

// HAL_SPI_MODULE_ENABLED comes from the board's *_hal_conf.h (CubeMX SPI enabled)
#if defined(HAL_SPI_MODULE_ENABLED)
#define LTC3300_2_AVAILABLE 1
#else
#define LTC3300_2_AVAILABLE 0
#endif

#if LTC3300_2_AVAILABLE

#define LTC3300_CRC4_POLY 0b10011

// command byte: A4 A3 A2 A1 A0 C1 C0 P
#define LTC3300_CMD_EXECUTE (0b11 << 1)
#define LTC3300_CMD_READ_STATUS (0b10 << 1)
#define LTC3300_CMD_READBACK (0b01 << 1)
#define LTC3300_CMD_WRITE (0b00 << 1)

class LTC3300_2
{
   public:
    static constexpr uint8_t CellsPerDevice = 6;
    static constexpr uint32_t SpiTimeoutMs = 10;

    LTC3300_2();

    // address is the 5 bit value strapped on the A0-A4 pins
    void Init(SPI_HandleTypeDef *hspi, GPIO_TypeDef *cs_port, uint16_t cs_pin, uint8_t address = 0);

    // bit n = cell n+1 of this device (6 cells). a cell can only be set in one mask.
    // returns HAL_ERROR without sending anything if the masks overlap or use bits 6/7
    HAL_StatusTypeDef WriteBalCommand(uint8_t charge_mask,
                                      uint8_t discharge_sync_mask,
                                      uint8_t discharge_non_mask = 0);

    // data[0..1] = the 2 bytes the LTC sends back
    HAL_StatusTypeDef ReadbackBalCommand(uint8_t data[2]);
    HAL_StatusTypeDef ReadBalanceStatus(uint8_t data[2]);

    // reads the command back and checks it matches the last one written
    [[nodiscard]] bool VerifyBalCommand();

    HAL_StatusTypeDef ExecuteBalanceCommand();
    HAL_StatusTypeDef HaltBalanceCommand();

    [[nodiscard]] uint8_t GetAddress() const;

   private:
    HAL_StatusTypeDef Transfer(bool read);

    SPI_HandleTypeDef *hspi_{};  // pointer, not a copy, so the HAL state stays in sync
    GPIO_TypeDef *cs_port_{};
    uint16_t cs_pin_{};
    uint8_t address_{};

    uint8_t tx_buff_[3]{};
    uint8_t rx_buff_[3]{};
    uint8_t last_cmd_[2]{};  // last balance command + CRC that was written
};

#endif

#endif  //BLAZEFIRMWARE_LTC3300_2_H