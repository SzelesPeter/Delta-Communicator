//====include Guards (or #pragma once) Prevent the header from being included multiple times.====
#ifndef PET_SCPI_COMMANDS_H_
#define PET_SCPI_COMMANDS_H_

// Command set for the PET IEEE 488.2 / SCPI parser.
// The parser itself (PET_SCPI.h / PET_SCPI.c) knows nothing about specific commands;
// everything a command needs (its mnemonic node, parameter types and handler)
// is defined here and registered in PET_4882_function_init().
//
// Command reference (upper case = short form, lower case part optional, case-insensitive;
// the leading ':' is optional; integers are decimal or 0x-hex; <hex> = string of hex bytes,
// e.g. "0A1BFF" or "0A 1B FF"; <text> = string with escapes \n \r \t \\ \" \xHH):
//
//   *IDN?                              -> PeterFox,Delta,001,0.1
//   *RST                               restore default settings of all interfaces
//   *CLS                               delete all errors from the error queue
//   :SYSTem:ERRor?                     -> oldest error with the time it happened (removes it), e.g.
//                                         -113,"Undefined header;2026-11-25 14:05:09"   or  0,"No error"
//   :SYSTem:ERRor:COUNt?               -> number of errors in the queue
//   :SYSTem:Ld <led>,<0|1>             LED1..LED3 (LED3 is also the error LED)
//
//   :I2C:FREQuency <hz>                10000..400000
//   :I2C:SCAN?                         -> 0x50,0x68 or NONE
//   :I2C:WRITe <addr>,<hex>            7-bit address
//   :I2C:READ? <addr>,<count>          -> "<hex>"
//   :I2C:REGister:WRITe <addr>,<reg>,<hex>
//   :I2C:REGister:READ? <addr>,<reg>,<count>   -> "<hex>"
//   :I2C:CONFig?                       -> <hz>,<MASTER|SLAVE>,<slave address>
//   :I2C:ROLE <MASTer|SLAVe>           default MASTer; the master commands above need MASTer
//   :I2C:ROLE?                         -> MASTER or SLAVE
//   :I2C:ADDRess <0x08..0x77>          own 7-bit address in SLAVe role (default 0x42)
//   :I2C:ADDRess?                      -> 0x42
//   :I2C:SLAVe:REPLy <hex>             bytes sent when a master reads (from the first byte on each
//                                      read, 0xFF after the end); default "FF"
//   :I2C:SLAVe:REPLy?                  -> "<hex>"
//   :I2C:SLAVe:READ?                   -> "<hex>" bytes the master wrote (removed from the buffer)
//   :I2C:SLAVe:COUNt?                  -> bytes waiting
//
//   :SPI:FREQuency <hz>                rounded down to PCLK2 / 2^n (56 MHz: 218750..28000000)
//   :SPI:MODE <0..3>                   CPOL/CPHA
//   :SPI:ORDer <MSB|LSB>
//   :SPI:TRANsfer? <cs>,<hex>          full duplex -> "<hex>"; <cs> = 1..6 selects SPI1_CS1..SPI1_CS6
//                                      (active during the transfer), 0 = no chip select
//   :SPI:CS:POLarity <cs>,<LOW|HIGH>   active level of a chip select (default LOW for all six)
//   :SPI:CS:POLarity? <cs>             -> LOW or HIGH
//   :SPI:CONFig?                       -> <hz>,<mode>,<MSB|LSB>,<MASTER|SLAVE>
//   :SPI:ROLE <MASTer|SLAVe>           default MASTer; :SPI:TRAN? needs MASTer. SLAVe: always selected
//                                      (no slave select input), MODE and ORDer still apply
//   :SPI:ROLE?                         -> MASTER or SLAVE
//   :SPI:SLAVe:REPLy <hex>             bytes clocked out to the master, repeated (default "FF")
//   :SPI:SLAVe:REPLy?                  -> "<hex>"
//   :SPI:SLAVe:READ?                   -> "<hex>" bytes the master clocked in (removed from the buffer)
//   :SPI:SLAVe:COUNt?                  -> bytes waiting
//
//   :USART1:... and :RS485:... (RS485 = USART2 with the line driver on RS485_DE / RS485_RE)
//   :<port>:BAUD <baud>
//   :<port>:PARity <NONE|EVEN|ODD>
//   :<port>:STOP <1|2>
//   :<port>:WRITe <text>
//   :<port>:READ?                      -> "<text>" everything received so far (removed from buffer)
//   :<port>:COUNt?                     -> bytes waiting in the receive buffer
//   :<port>:CLEar                      empty the receive buffer
//   :<port>:CONFig?                    -> <baud>,<NONE|EVEN|ODD>,<1|2>
//
//   :CAN:BITRate <bps>                 10000..1000000
//   :CAN:MODE <NORMal|LOOPback|SILent>
//   :CAN:ENABle <ON|OFF>
//   :CAN:WRITe <id>,<hex>              id > 0x7FF is sent as an extended frame, up to 8 data bytes
//   :CAN:READ?                         -> STD,0x123,"0102" / EXT,0x12345,"" / STD,0x7,RTR or NONE
//   :CAN:COUNt?                        -> received frames waiting
//   :CAN:CONFig?                       -> <bps>,<NORMAL|LOOPBACK|SILENT>,<ON|OFF>
//
//   IO_1..IO_8 (<n> = 1..8; IO_1..IO_4 = PC0..PC3 can also be analog, IO_5..IO_8 = PE12..PE15)
//   Default (also after *RST): IO_1..IO_4 ANALog, IO_5..IO_8 INPut, no pull, output level 0
//   :IO:MODE <n>,<INPut|OUTPut|ANALog>
//   :IO:MODE? <n>                      -> INPUT, OUTPUT or ANALOG
//   :IO:PULL <n>,<NONE|UP|DOWN>        pull resistor used in INPut mode
//   :IO:WRITe <n>,<0|1|LOW|HIGH>       OUTPut mode only
//   :IO:READ? <n>                      -> 0 or 1, the pin level (INPut and OUTPut mode)
//   :IO:ANALog? <n>                    -> 0..4095, ANALog mode only (average of 8 conversions)
//   :IO:VOLTage? <n>                   -> e.g. 1.234 (volts, 3.3 V reference), ANALog mode only
//
//   BUTTON1..BUTTON5 (PD9, PD10, PD11, PD15, PE8), raw pin level, no pull resistor in the MCU
//   :BUTTon:READ? <n>                  -> 0 or 1, <n> = 1..5
//   :BUTTon:ALL?                       -> e.g. 1,1,0,1,1 (BUTTON1..BUTTON5)
//
//   RTC (clocked from HSE/128: runs only while the board is powered; kept over a reset once set)
//   :RTC:TIME <h>,<m>,<s>              0..23, 0..59, 0..59
//   :RTC:TIME?                         -> 14:05:09
//   :RTC:DATE <year>,<month>,<day>     2000..2099 (or 0..99), 1..12, 1..31
//   :RTC:DATE?                         -> 2026-11-25
//   :RTC:NOW?                          -> 2026-11-25 14:05:09 (date and time read together)
//   :RTC:CALibration <0..127>          slows the clock by n x 0.954 ppm (kept over a reset)
//   :RTC:CALibration?                  -> 0..127
//   :RTC:ALARm:TIME <h>,<m>,<s>        daily alarm time (default 00:00:00)
//   :RTC:ALARm:TIME?                   -> 07:30:00
//   :RTC:ALARm:ENABle <ON|OFF>         default OFF, also after *RST and a reset
//   :RTC:ALARm:ENABle?                 -> ON or OFF
//   :RTC:ALARm:TRIGgered?              -> 1 if the alarm time was reached since the last query, else 0

//====Other Header Includes====
#include "PET_SCPI.h"

//====Macro Definitions (#define)====
#define PET_IDN_MANUFACTURER      "PeterFox"
#define PET_IDN_MODEL             "Delta"
#define PET_IDN_SERIAL_NUMBER     "001"
#define PET_IDN_FIRMWARE_VERSION  "0.1"

// Signature shared by all command handlers
#define PET_HANDLER(name) uint8_t name(union data_union *var_1, union data_union *var_2, union data_union *var_3, union data_union *var_4, union data_union *var_5)

//====Function Declarations (Prototypes)====
void PET_4882_function_init(PET_488_2* pet_488_2_instance);

void PET_SCPI_Commands_Init(void);   // call once at startup, after the MX_*_Init() calls
void PET_SCPI_Commands_Poll(void);   // call from the main loop
bool PET_SCPI_Commands_RTC_Restore(void); // call in MX_RTC_Init (USER CODE Check_RTC_BKUP); true = keep the running clock
bool PET_SCPI_Commands_Read_command_byte(uint8_t* byte); // next byte received on the SCPI port (USART3), false if none

// Common Commands
PET_HANDLER(PET_4882_IDN_query);
PET_HANDLER(PET_4882_RST_command);
PET_HANDLER(PET_4882_CLS_command);

//Simple Commands

//Compound Commands
PET_HANDLER(PET_4882_SYSTem_Ld);
PET_HANDLER(PET_4882_SYSTem_ERRor_query);
PET_HANDLER(PET_4882_SYSTem_ERRor_COUNt_query);

PET_HANDLER(PET_4882_I2C_FREQuency);
PET_HANDLER(PET_4882_I2C_SCAN_query);
PET_HANDLER(PET_4882_I2C_WRITe);
PET_HANDLER(PET_4882_I2C_READ_query);
PET_HANDLER(PET_4882_I2C_REGister_WRITe);
PET_HANDLER(PET_4882_I2C_REGister_READ_query);
PET_HANDLER(PET_4882_I2C_CONFig_query);
PET_HANDLER(PET_4882_I2C_ROLE);
PET_HANDLER(PET_4882_I2C_ROLE_query);
PET_HANDLER(PET_4882_I2C_ADDRess);
PET_HANDLER(PET_4882_I2C_ADDRess_query);
PET_HANDLER(PET_4882_I2C_SLAVe_REPLy);
PET_HANDLER(PET_4882_I2C_SLAVe_REPLy_query);
PET_HANDLER(PET_4882_I2C_SLAVe_READ_query);
PET_HANDLER(PET_4882_I2C_SLAVe_COUNt_query);

PET_HANDLER(PET_4882_SPI_FREQuency);
PET_HANDLER(PET_4882_SPI_MODE);
PET_HANDLER(PET_4882_SPI_ORDer);
PET_HANDLER(PET_4882_SPI_TRANsfer_query);
PET_HANDLER(PET_4882_SPI_CS_POLarity);
PET_HANDLER(PET_4882_SPI_CS_POLarity_query);
PET_HANDLER(PET_4882_SPI_CONFig_query);
PET_HANDLER(PET_4882_SPI_ROLE);
PET_HANDLER(PET_4882_SPI_ROLE_query);
PET_HANDLER(PET_4882_SPI_SLAVe_REPLy);
PET_HANDLER(PET_4882_SPI_SLAVe_REPLy_query);
PET_HANDLER(PET_4882_SPI_SLAVe_READ_query);
PET_HANDLER(PET_4882_SPI_SLAVe_COUNt_query);

PET_HANDLER(PET_4882_USART1_BAUD);
PET_HANDLER(PET_4882_USART1_PARity);
PET_HANDLER(PET_4882_USART1_STOP);
PET_HANDLER(PET_4882_USART1_WRITe);
PET_HANDLER(PET_4882_USART1_READ_query);
PET_HANDLER(PET_4882_USART1_COUNt_query);
PET_HANDLER(PET_4882_USART1_CLEar);
PET_HANDLER(PET_4882_USART1_CONFig_query);

PET_HANDLER(PET_4882_RS485_BAUD);
PET_HANDLER(PET_4882_RS485_PARity);
PET_HANDLER(PET_4882_RS485_STOP);
PET_HANDLER(PET_4882_RS485_WRITe);
PET_HANDLER(PET_4882_RS485_READ_query);
PET_HANDLER(PET_4882_RS485_COUNt_query);
PET_HANDLER(PET_4882_RS485_CLEar);
PET_HANDLER(PET_4882_RS485_CONFig_query);

PET_HANDLER(PET_4882_CAN_BITRate);
PET_HANDLER(PET_4882_CAN_MODE);
PET_HANDLER(PET_4882_CAN_ENABle);
PET_HANDLER(PET_4882_CAN_WRITe);
PET_HANDLER(PET_4882_CAN_READ_query);
PET_HANDLER(PET_4882_CAN_COUNt_query);
PET_HANDLER(PET_4882_CAN_CONFig_query);

PET_HANDLER(PET_4882_IO_MODE);
PET_HANDLER(PET_4882_IO_MODE_query);
PET_HANDLER(PET_4882_IO_PULL);
PET_HANDLER(PET_4882_IO_WRITe);
PET_HANDLER(PET_4882_IO_READ_query);
PET_HANDLER(PET_4882_IO_ANALog_query);
PET_HANDLER(PET_4882_IO_VOLTage_query);

PET_HANDLER(PET_4882_BUTTon_READ_query);
PET_HANDLER(PET_4882_BUTTon_ALL_query);

PET_HANDLER(PET_4882_RTC_TIME);
PET_HANDLER(PET_4882_RTC_TIME_query);
PET_HANDLER(PET_4882_RTC_DATE);
PET_HANDLER(PET_4882_RTC_DATE_query);
PET_HANDLER(PET_4882_RTC_NOW_query);
PET_HANDLER(PET_4882_RTC_CALibration);
PET_HANDLER(PET_4882_RTC_CALibration_query);
PET_HANDLER(PET_4882_RTC_ALARm_TIME);
PET_HANDLER(PET_4882_RTC_ALARm_TIME_query);
PET_HANDLER(PET_4882_RTC_ALARm_ENABle);
PET_HANDLER(PET_4882_RTC_ALARm_ENABle_query);
PET_HANDLER(PET_4882_RTC_ALARm_TRIGgered_query);

//====include Guards (or #pragma once) Prevent the header from being included multiple times.====
#endif
