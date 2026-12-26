/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.h
  * @brief          : Header for main.c file.
  *                   This file contains the common defines of the application.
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

/* Define to prevent recursive inclusion -------------------------------------*/
#ifndef __MAIN_H
#define __MAIN_H

#ifdef __cplusplus
extern "C" {
#endif

/* Includes ------------------------------------------------------------------*/
#include "stm32g4xx_hal.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */

/* USER CODE END Includes */

/* Exported types ------------------------------------------------------------*/
/* USER CODE BEGIN ET */

/* USER CODE END ET */

/* Exported constants --------------------------------------------------------*/
/* USER CODE BEGIN EC */

/* USER CODE END EC */

/* Exported macro ------------------------------------------------------------*/
/* USER CODE BEGIN EM */

/* USER CODE END EM */

/* Exported functions prototypes ---------------------------------------------*/
void Error_Handler(void);

/* USER CODE BEGIN EFP */

/* USER CODE END EFP */

/* Private defines -----------------------------------------------------------*/
#define CANOPY_CTRL_Pin GPIO_PIN_3
#define CANOPY_CTRL_GPIO_Port GPIOC
#define EXTRA1_CTRL_Pin GPIO_PIN_0
#define EXTRA1_CTRL_GPIO_Port GPIOA
#define EXTRA2_CTRL_Pin GPIO_PIN_1
#define EXTRA2_CTRL_GPIO_Port GPIOA
#define STROBE_CTRL_Pin GPIO_PIN_2
#define STROBE_CTRL_GPIO_Port GPIOA
#define OK_LED_Pin GPIO_PIN_3
#define OK_LED_GPIO_Port GPIOA
#define ERROR_LED_Pin GPIO_PIN_4
#define ERROR_LED_GPIO_Port GPIOA
#define STROBE_LED_Pin GPIO_PIN_5
#define STROBE_LED_GPIO_Port GPIOA
#define HSS2_IS_Pin GPIO_PIN_6
#define HSS2_IS_GPIO_Port GPIOA
#define KILL_SW_Pin GPIO_PIN_7
#define KILL_SW_GPIO_Port GPIOA
#define HSS1_IS_Pin GPIO_PIN_0
#define HSS1_IS_GPIO_Port GPIOB
#define HSS1_CS_Pin GPIO_PIN_12
#define HSS1_CS_GPIO_Port GPIOB
#define HSS1_SCK_Pin GPIO_PIN_13
#define HSS1_SCK_GPIO_Port GPIOB
#define HSS1_MISO_Pin GPIO_PIN_14
#define HSS1_MISO_GPIO_Port GPIOB
#define HSS1_MOSI_Pin GPIO_PIN_15
#define HSS1_MOSI_GPIO_Port GPIOB
#define IMU_SCL_Pin GPIO_PIN_6
#define IMU_SCL_GPIO_Port GPIOC
#define IMU_SDA_Pin GPIO_PIN_7
#define IMU_SDA_GPIO_Port GPIOC
#define PRE_ARRAY_CTRL_Pin GPIO_PIN_8
#define PRE_ARRAY_CTRL_GPIO_Port GPIOC
#define ARRAY_CTRL_Pin GPIO_PIN_9
#define ARRAY_CTRL_GPIO_Port GPIOC
#define HSS2_SCK_Pin GPIO_PIN_10
#define HSS2_SCK_GPIO_Port GPIOC
#define HSS2_MISO_Pin GPIO_PIN_11
#define HSS2_MISO_GPIO_Port GPIOC
#define HSS2_MOSI_Pin GPIO_PIN_12
#define HSS2_MOSI_GPIO_Port GPIOC
#define HSS2_CS_Pin GPIO_PIN_2
#define HSS2_CS_GPIO_Port GPIOD

/* USER CODE BEGIN Private defines */

/* USER CODE END Private defines */

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H */
