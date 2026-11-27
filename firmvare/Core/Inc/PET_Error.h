//====include Guards (or #pragma once) Prevent the header from being included multiple times.====
#ifndef PET_ERROR_H_
#define PET_ERROR_H_

// Error queue for the PET SCPI parser (PET_SCPI.c) and its command set (PET_SCPI_Commands.c).
// Every entry holds an error number, a short description and the date and time it happened
// (from the RTC, through the source set with PET_Error_Set_timestamp_source()). Read the oldest entry
// with :SYSTem:ERRor? (which also removes it). LED3 is on while the queue holds at least one error.
//
// Only call these functions from the main loop, not from interrupt handlers.

//====Other Header Includes====
#include <stdint.h>
#include <stdbool.h>

//====Macro Definitions (#define)====
#define PET_ERROR_QUEUE_SIZE        16
#define PET_ERROR_DESCRIPTION_SIZE  48  // including the terminating '\0'

// GPIO level that lights an LED on this board.
#define PET_LED_ON_LEVEL   GPIO_PIN_SET
#define PET_LED_OFF_LEVEL  GPIO_PIN_RESET

// Error numbers. Negative numbers are the standard SCPI error codes,
// positive numbers are specific to this device.
#define PET_ERR_NONE                    0     // "No error"
#define PET_ERR_COMMAND                 -100  // Command error
#define PET_ERR_SYNTAX                  -102  // Syntax error
#define PET_ERR_INVALID_SEPARATOR       -103  // Invalid separator
#define PET_ERR_DATA_TYPE               -104  // Data type error
#define PET_ERR_PARAMETER_NOT_ALLOWED   -108  // Parameter not allowed
#define PET_ERR_MISSING_PARAMETER       -109  // Missing parameter
#define PET_ERR_UNDEFINED_HEADER        -113  // Undefined header
#define PET_ERR_STRING_DATA             -150  // String data error
#define PET_ERR_EXECUTION               -200  // Execution error
#define PET_ERR_SETTINGS_CONFLICT       -221  // Settings conflict
#define PET_ERR_DATA_OUT_OF_RANGE       -222  // Data out of range
#define PET_ERR_TOO_MUCH_DATA           -223  // Too much data
#define PET_ERR_ILLEGAL_PARAMETER       -224  // Illegal parameter value
#define PET_ERR_HARDWARE                -240  // Hardware error
#define PET_ERR_DEVICE_SPECIFIC         -300  // Device-specific error
#define PET_ERR_QUEUE_OVERFLOW          -350  // Queue overflow (error queue was full)
#define PET_ERR_INPUT_BUFFER_OVERRUN    -363  // Input buffer overrun

#define PET_ERR_I2C                     101   // I2C1 transfer failed
#define PET_ERR_I2C_SLAVE               102   // I2C1 slave: bus error, receive overflow or start failed
#define PET_ERR_SPI                     201   // SPI1 transfer failed
#define PET_ERR_SPI_SLAVE               202   // SPI1 slave: overrun or receive overflow, data lost
#define PET_ERR_USART1                  301   // USART1 transfer failed
#define PET_ERR_USART1_RX_OVERFLOW      302   // USART1 receive buffer overflow, data lost
#define PET_ERR_RS485                   401   // RS485 (USART2) transfer failed
#define PET_ERR_RS485_RX_OVERFLOW       402   // RS485 receive buffer overflow, data lost
#define PET_ERR_CAN                     501   // CAN configuration or start failed
#define PET_ERR_CAN_TX                  502   // CAN frame not sent
#define PET_ERR_CAN_RX_OVERFLOW         503   // CAN receive buffer overflow, frames lost
#define PET_ERR_ADC                     601   // ADC calibration or conversion failed (IO_1..IO_4 analog)
#define PET_ERR_RTC                     701   // RTC read or write failed

//====Type Definitions (typedef)====
typedef struct PET_Error_timestamp
{
  uint16_t year;      // 0 = no time available
  uint8_t month;
  uint8_t day;
  uint8_t hours;
  uint8_t minutes;
  uint8_t seconds;
} PET_Error_timestamp;

typedef struct PET_Error_entry
{
  int16_t number;
  char description[PET_ERROR_DESCRIPTION_SIZE];
  PET_Error_timestamp timestamp;
} PET_Error_entry;

typedef void (*PET_Error_timestamp_source)(PET_Error_timestamp* timestamp);

//====Function Declarations (Prototypes)====
void PET_Error_Init(void);                                  // Empty the queue and turn LED3 off
void PET_Error_Push(int16_t number, const char* description); // Add an error, turn LED3 on
bool PET_Error_Pop(PET_Error_entry* entry);                 // Take the oldest error; false (and 0,"No error") if empty
uint8_t PET_Error_Count(void);
void PET_Error_Clear(void);                                 // Delete all errors, turn LED3 off
void PET_Error_Set_timestamp_source(PET_Error_timestamp_source source); // called by every PET_Error_Push()

//====include Guards (or #pragma once) Prevent the header from being included multiple times.====
#endif
