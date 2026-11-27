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
#include "stm32f1xx_hal.h"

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
#define IO_1_Pin GPIO_PIN_0
#define IO_1_GPIO_Port GPIOC
#define IO_2_Pin GPIO_PIN_1
#define IO_2_GPIO_Port GPIOC
#define IO_3_Pin GPIO_PIN_2
#define IO_3_GPIO_Port GPIOC
#define IO_4_Pin GPIO_PIN_3
#define IO_4_GPIO_Port GPIOC
#define RS485_DE_Pin GPIO_PIN_0
#define RS485_DE_GPIO_Port GPIOA
#define RS485_RE_Pin GPIO_PIN_1
#define RS485_RE_GPIO_Port GPIOA
#define LED1_Pin GPIO_PIN_0
#define LED1_GPIO_Port GPIOB
#define LED2_Pin GPIO_PIN_1
#define LED2_GPIO_Port GPIOB
#define LED3_Pin GPIO_PIN_2
#define LED3_GPIO_Port GPIOB
#define BUTTON5_Pin GPIO_PIN_8
#define BUTTON5_GPIO_Port GPIOE
#define IO_5_Pin GPIO_PIN_12
#define IO_5_GPIO_Port GPIOE
#define IO_6_Pin GPIO_PIN_13
#define IO_6_GPIO_Port GPIOE
#define IO_7_Pin GPIO_PIN_14
#define IO_7_GPIO_Port GPIOE
#define IO_8_Pin GPIO_PIN_15
#define IO_8_GPIO_Port GPIOE
#define SPI1_CS6_Pin GPIO_PIN_8
#define SPI1_CS6_GPIO_Port GPIOD
#define BUTTON1_Pin GPIO_PIN_9
#define BUTTON1_GPIO_Port GPIOD
#define BUTTON2_Pin GPIO_PIN_10
#define BUTTON2_GPIO_Port GPIOD
#define BUTTON3_Pin GPIO_PIN_11
#define BUTTON3_GPIO_Port GPIOD
#define BUTTON4_Pin GPIO_PIN_15
#define BUTTON4_GPIO_Port GPIOD
#define SPI1_CS1_Pin GPIO_PIN_3
#define SPI1_CS1_GPIO_Port GPIOD
#define SPI1_CS2_Pin GPIO_PIN_4
#define SPI1_CS2_GPIO_Port GPIOD
#define SPI1_CS3_Pin GPIO_PIN_5
#define SPI1_CS3_GPIO_Port GPIOD
#define SPI1_CS4_Pin GPIO_PIN_6
#define SPI1_CS4_GPIO_Port GPIOD
#define SPI1_CS5_Pin GPIO_PIN_7
#define SPI1_CS5_GPIO_Port GPIOD

/* USER CODE BEGIN Private defines */

/* USER CODE END Private defines */

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H */
