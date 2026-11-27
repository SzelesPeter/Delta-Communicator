#include "PET_SCPI_Commands.h"
#include "PET_Error.h"
#include "main.h"
#include <stdint.h>
#include <stdlib.h>
#include <ctype.h>


extern UART_HandleTypeDef huart1;
extern UART_HandleTypeDef huart2;
extern UART_HandleTypeDef huart3;   // SCPI command port: all responses go here
extern I2C_HandleTypeDef hi2c1;
extern SPI_HandleTypeDef hspi1;
extern CAN_HandleTypeDef hcan;
extern ADC_HandleTypeDef hadc1;
extern RTC_HandleTypeDef hrtc;

//====Settings====
#define RESPONSE_BUFFER_SIZE   1100
#define MAX_TRANSFER_BYTES     128     // largest I2C / SPI / UART transfer of one command
#define UART_RX_BUFFER_SIZE    512
#define COMMAND_RX_BUFFER_SIZE 1024    // SCPI port (USART3) receive buffer
#define CAN_RX_BUFFER_SIZE     32      // frames
#define I2C_TIMEOUT_MS         100
#define SPI_TIMEOUT_MS         100
#define CAN_TX_TIMEOUT_MS      50

#define DEFAULT_I2C_FREQUENCY  100000
#define DEFAULT_SPI_PRESCALER  SPI_BAUDRATEPRESCALER_4   // PCLK2 / 4 (56 MHz / 4 = 14 MHz)
#define DEFAULT_UART_BAUD      115200
#define DEFAULT_CAN_BITRATE    500000
#define DEFAULT_I2C_SLAVE_ADDRESS 0x42

static char response[RESPONSE_BUFFER_SIZE];


//===========================================================================================================
// Command tree
//===========================================================================================================

#define PET_MAX_NODES 128

enum { KIND_ROOT, KIND_COMMON, KIND_SIMPLE, KIND_COMPOUND };

// Parameter list of a command, e.g. PARAMS(CHARACTER_PROGRAM_DATA, STRING_PROGRAM_DATA)
#define PARAMS(...) ((const PROGRAM_DATA[5]){__VA_ARGS__})
#define NO_PARAMS   PARAMS(NON)

// The tree is read-only once it is built, so all parser instances share these nodes.
static struct program_mnemonic node_pool[PET_MAX_NODES];
static uint8_t node_kind[PET_MAX_NODES];
static uint8_t node_count;
static struct program_mnemonic* root_mnemonic;

static struct program_mnemonic* Add_node(uint8_t kind, const char* name, struct program_mnemonic* parent, function_ptr_4882 function, const PROGRAM_DATA* params)
{
    if (node_count >= PET_MAX_NODES)
    {
        PET_Error_Push(PET_ERR_DEVICE_SPECIFIC, "Command table full");
        return root_mnemonic;
    }
    struct program_mnemonic* node = &node_pool[node_count];
    node_kind[node_count] = kind;
    node_count++;

    strncpy((char*)node->mnemonic_name, name, sizeof(node->mnemonic_name) - 1);
    node->mnemonic_name[sizeof(node->mnemonic_name) - 1] = '\0';
    node->parent = parent;
    memset(node->data_types, NON, sizeof(node->data_types));
    memcpy(node->data_types, params, 5 * sizeof(PROGRAM_DATA));
    node->function = function;
    node->is_end_mnemonic = (function != 0);
    return node;
}

static void Build_command_tree(void)
{
    const PROGRAM_DATA CHR = CHARACTER_PROGRAM_DATA;
    const PROGRAM_DATA STR = STRING_PROGRAM_DATA;
    struct program_mnemonic *n, *sub;

    node_count = 0;
    root_mnemonic = Add_node(KIND_ROOT, "ROOT", 0, 0, NO_PARAMS);
    struct program_mnemonic* root = root_mnemonic;

    // Common Commands
    Add_node(KIND_COMMON, "IDN?", root, PET_4882_IDN_query, NO_PARAMS);
    Add_node(KIND_COMMON, "RST",  root, PET_4882_RST_command, NO_PARAMS);
    Add_node(KIND_COMMON, "CLS",  root, PET_4882_CLS_command, NO_PARAMS);

    //Simple Commands

    //Compound Commands
    n = Add_node(KIND_COMPOUND, "SYSTem", root, 0, NO_PARAMS);
    Add_node(KIND_COMPOUND, "Ld", n, PET_4882_SYSTem_Ld, PARAMS(CHR, CHR));
    Add_node(KIND_COMPOUND, "ERRor?", n, PET_4882_SYSTem_ERRor_query, NO_PARAMS);
    sub = Add_node(KIND_COMPOUND, "ERRor", n, 0, NO_PARAMS);
    Add_node(KIND_COMPOUND, "COUNt?", sub, PET_4882_SYSTem_ERRor_COUNt_query, NO_PARAMS);

    n = Add_node(KIND_COMPOUND, "I2C", root, 0, NO_PARAMS);
    Add_node(KIND_COMPOUND, "FREQuency", n, PET_4882_I2C_FREQuency, PARAMS(CHR));
    Add_node(KIND_COMPOUND, "SCAN?", n, PET_4882_I2C_SCAN_query, NO_PARAMS);
    Add_node(KIND_COMPOUND, "WRITe", n, PET_4882_I2C_WRITe, PARAMS(CHR, STR));
    Add_node(KIND_COMPOUND, "READ?", n, PET_4882_I2C_READ_query, PARAMS(CHR, CHR));
    sub = Add_node(KIND_COMPOUND, "REGister", n, 0, NO_PARAMS);
    Add_node(KIND_COMPOUND, "WRITe", sub, PET_4882_I2C_REGister_WRITe, PARAMS(CHR, CHR, STR));
    Add_node(KIND_COMPOUND, "READ?", sub, PET_4882_I2C_REGister_READ_query, PARAMS(CHR, CHR, CHR));
    Add_node(KIND_COMPOUND, "CONFig?", n, PET_4882_I2C_CONFig_query, NO_PARAMS);
    Add_node(KIND_COMPOUND, "ROLE", n, PET_4882_I2C_ROLE, PARAMS(CHR));
    Add_node(KIND_COMPOUND, "ROLE?", n, PET_4882_I2C_ROLE_query, NO_PARAMS);
    Add_node(KIND_COMPOUND, "ADDRess", n, PET_4882_I2C_ADDRess, PARAMS(CHR));
    Add_node(KIND_COMPOUND, "ADDRess?", n, PET_4882_I2C_ADDRess_query, NO_PARAMS);
    sub = Add_node(KIND_COMPOUND, "SLAVe", n, 0, NO_PARAMS);
    Add_node(KIND_COMPOUND, "REPLy", sub, PET_4882_I2C_SLAVe_REPLy, PARAMS(STR));
    Add_node(KIND_COMPOUND, "REPLy?", sub, PET_4882_I2C_SLAVe_REPLy_query, NO_PARAMS);
    Add_node(KIND_COMPOUND, "READ?", sub, PET_4882_I2C_SLAVe_READ_query, NO_PARAMS);
    Add_node(KIND_COMPOUND, "COUNt?", sub, PET_4882_I2C_SLAVe_COUNt_query, NO_PARAMS);

    n = Add_node(KIND_COMPOUND, "SPI", root, 0, NO_PARAMS);
    Add_node(KIND_COMPOUND, "FREQuency", n, PET_4882_SPI_FREQuency, PARAMS(CHR));
    Add_node(KIND_COMPOUND, "MODE", n, PET_4882_SPI_MODE, PARAMS(CHR));
    Add_node(KIND_COMPOUND, "ORDer", n, PET_4882_SPI_ORDer, PARAMS(CHR));
    Add_node(KIND_COMPOUND, "TRANsfer?", n, PET_4882_SPI_TRANsfer_query, PARAMS(CHR, STR));
    sub = Add_node(KIND_COMPOUND, "CS", n, 0, NO_PARAMS);
    Add_node(KIND_COMPOUND, "POLarity", sub, PET_4882_SPI_CS_POLarity, PARAMS(CHR, CHR));
    Add_node(KIND_COMPOUND, "POLarity?", sub, PET_4882_SPI_CS_POLarity_query, PARAMS(CHR));
    Add_node(KIND_COMPOUND, "CONFig?", n, PET_4882_SPI_CONFig_query, NO_PARAMS);
    Add_node(KIND_COMPOUND, "ROLE", n, PET_4882_SPI_ROLE, PARAMS(CHR));
    Add_node(KIND_COMPOUND, "ROLE?", n, PET_4882_SPI_ROLE_query, NO_PARAMS);
    sub = Add_node(KIND_COMPOUND, "SLAVe", n, 0, NO_PARAMS);
    Add_node(KIND_COMPOUND, "REPLy", sub, PET_4882_SPI_SLAVe_REPLy, PARAMS(STR));
    Add_node(KIND_COMPOUND, "REPLy?", sub, PET_4882_SPI_SLAVe_REPLy_query, NO_PARAMS);
    Add_node(KIND_COMPOUND, "READ?", sub, PET_4882_SPI_SLAVe_READ_query, NO_PARAMS);
    Add_node(KIND_COMPOUND, "COUNt?", sub, PET_4882_SPI_SLAVe_COUNt_query, NO_PARAMS);

    n = Add_node(KIND_COMPOUND, "USART1", root, 0, NO_PARAMS);
    Add_node(KIND_COMPOUND, "BAUD", n, PET_4882_USART1_BAUD, PARAMS(CHR));
    Add_node(KIND_COMPOUND, "PARity", n, PET_4882_USART1_PARity, PARAMS(CHR));
    Add_node(KIND_COMPOUND, "STOP", n, PET_4882_USART1_STOP, PARAMS(CHR));
    Add_node(KIND_COMPOUND, "WRITe", n, PET_4882_USART1_WRITe, PARAMS(STR));
    Add_node(KIND_COMPOUND, "READ?", n, PET_4882_USART1_READ_query, NO_PARAMS);
    Add_node(KIND_COMPOUND, "COUNt?", n, PET_4882_USART1_COUNt_query, NO_PARAMS);
    Add_node(KIND_COMPOUND, "CLEar", n, PET_4882_USART1_CLEar, NO_PARAMS);
    Add_node(KIND_COMPOUND, "CONFig?", n, PET_4882_USART1_CONFig_query, NO_PARAMS);

    n = Add_node(KIND_COMPOUND, "RS485", root, 0, NO_PARAMS);
    Add_node(KIND_COMPOUND, "BAUD", n, PET_4882_RS485_BAUD, PARAMS(CHR));
    Add_node(KIND_COMPOUND, "PARity", n, PET_4882_RS485_PARity, PARAMS(CHR));
    Add_node(KIND_COMPOUND, "STOP", n, PET_4882_RS485_STOP, PARAMS(CHR));
    Add_node(KIND_COMPOUND, "WRITe", n, PET_4882_RS485_WRITe, PARAMS(STR));
    Add_node(KIND_COMPOUND, "READ?", n, PET_4882_RS485_READ_query, NO_PARAMS);
    Add_node(KIND_COMPOUND, "COUNt?", n, PET_4882_RS485_COUNt_query, NO_PARAMS);
    Add_node(KIND_COMPOUND, "CLEar", n, PET_4882_RS485_CLEar, NO_PARAMS);
    Add_node(KIND_COMPOUND, "CONFig?", n, PET_4882_RS485_CONFig_query, NO_PARAMS);

    n = Add_node(KIND_COMPOUND, "CAN", root, 0, NO_PARAMS);
    Add_node(KIND_COMPOUND, "BITRate", n, PET_4882_CAN_BITRate, PARAMS(CHR));
    Add_node(KIND_COMPOUND, "MODE", n, PET_4882_CAN_MODE, PARAMS(CHR));
    Add_node(KIND_COMPOUND, "ENABle", n, PET_4882_CAN_ENABle, PARAMS(CHR));
    Add_node(KIND_COMPOUND, "WRITe", n, PET_4882_CAN_WRITe, PARAMS(CHR, STR));
    Add_node(KIND_COMPOUND, "READ?", n, PET_4882_CAN_READ_query, NO_PARAMS);
    Add_node(KIND_COMPOUND, "COUNt?", n, PET_4882_CAN_COUNt_query, NO_PARAMS);
    Add_node(KIND_COMPOUND, "CONFig?", n, PET_4882_CAN_CONFig_query, NO_PARAMS);

    n = Add_node(KIND_COMPOUND, "IO", root, 0, NO_PARAMS);
    Add_node(KIND_COMPOUND, "MODE", n, PET_4882_IO_MODE, PARAMS(CHR, CHR));
    Add_node(KIND_COMPOUND, "MODE?", n, PET_4882_IO_MODE_query, PARAMS(CHR));
    Add_node(KIND_COMPOUND, "PULL", n, PET_4882_IO_PULL, PARAMS(CHR, CHR));
    Add_node(KIND_COMPOUND, "WRITe", n, PET_4882_IO_WRITe, PARAMS(CHR, CHR));
    Add_node(KIND_COMPOUND, "READ?", n, PET_4882_IO_READ_query, PARAMS(CHR));
    Add_node(KIND_COMPOUND, "ANALog?", n, PET_4882_IO_ANALog_query, PARAMS(CHR));
    Add_node(KIND_COMPOUND, "VOLTage?", n, PET_4882_IO_VOLTage_query, PARAMS(CHR));

    n = Add_node(KIND_COMPOUND, "BUTTon", root, 0, NO_PARAMS);
    Add_node(KIND_COMPOUND, "READ?", n, PET_4882_BUTTon_READ_query, PARAMS(CHR));
    Add_node(KIND_COMPOUND, "ALL?", n, PET_4882_BUTTon_ALL_query, NO_PARAMS);

    n = Add_node(KIND_COMPOUND, "RTC", root, 0, NO_PARAMS);
    Add_node(KIND_COMPOUND, "TIME", n, PET_4882_RTC_TIME, PARAMS(CHR, CHR, CHR));
    Add_node(KIND_COMPOUND, "TIME?", n, PET_4882_RTC_TIME_query, NO_PARAMS);
    Add_node(KIND_COMPOUND, "DATE", n, PET_4882_RTC_DATE, PARAMS(CHR, CHR, CHR));
    Add_node(KIND_COMPOUND, "DATE?", n, PET_4882_RTC_DATE_query, NO_PARAMS);
    Add_node(KIND_COMPOUND, "NOW?", n, PET_4882_RTC_NOW_query, NO_PARAMS);
    Add_node(KIND_COMPOUND, "CALibration", n, PET_4882_RTC_CALibration, PARAMS(CHR));
    Add_node(KIND_COMPOUND, "CALibration?", n, PET_4882_RTC_CALibration_query, NO_PARAMS);
    sub = Add_node(KIND_COMPOUND, "ALARm", n, 0, NO_PARAMS);
    Add_node(KIND_COMPOUND, "TIME", sub, PET_4882_RTC_ALARm_TIME, PARAMS(CHR, CHR, CHR));
    Add_node(KIND_COMPOUND, "TIME?", sub, PET_4882_RTC_ALARm_TIME_query, NO_PARAMS);
    Add_node(KIND_COMPOUND, "ENABle", sub, PET_4882_RTC_ALARm_ENABle, PARAMS(CHR));
    Add_node(KIND_COMPOUND, "ENABle?", sub, PET_4882_RTC_ALARm_ENABle_query, NO_PARAMS);
    Add_node(KIND_COMPOUND, "TRIGgered?", sub, PET_4882_RTC_ALARm_TRIGgered_query, NO_PARAMS);
}

void PET_4882_function_init(PET_488_2* pet_488_2_instance)
{
    if (node_count == 0)
    {
        Build_command_tree();
    }

    pet_488_2_instance->root_mnemonic = root_mnemonic;

    uint8_t common = 0, simple = 0, compound = 0;
    for (uint8_t i = 0; i < node_count; i++)
    {
        switch (node_kind[i])
        {
        case KIND_COMMON:
            if (common < PET_MNEMONIC_LIST_SIZE - 1) pet_488_2_instance->common_command_mnemonics[common++] = &node_pool[i];
            break;
        case KIND_SIMPLE:
            if (simple < PET_MNEMONIC_LIST_SIZE - 1) pet_488_2_instance->simple_command_mnemonics[simple++] = &node_pool[i];
            break;
        case KIND_COMPOUND:
            if (compound < PET_MNEMONIC_LIST_SIZE - 1) pet_488_2_instance->compound_command_mnemonics[compound++] = &node_pool[i];
            break;
        default:
            break;
        }
    }
    pet_488_2_instance->common_command_mnemonics[common] = 0;
    pet_488_2_instance->simple_command_mnemonics[simple] = 0;
    pet_488_2_instance->compound_command_mnemonics[compound] = 0;
}


//===========================================================================================================
// Helpers
//===========================================================================================================

static void Respond(const char* text)
{
    HAL_UART_Transmit(&huart3, (uint8_t*)text, strlen(text), 1000);
    HAL_UART_Transmit(&huart3, (uint8_t*)"\n", 1, 100);
}

static uint8_t Fail(int16_t number, const char* description)
{
    PET_Error_Push(number, description);
    return 1;
}

// Integer parameter: decimal or 0x-hex
static bool Parse_uint(const char* text, uint32_t* value)
{
    if (text[0] == '\0')
    {
        return false;
    }
    char* end;
    unsigned long result = strtoul(text, &end, 0);
    if (*end != '\0')
    {
        return false;
    }
    *value = (uint32_t)result;
    return true;
}

// Enumerated parameter: matches the long form ("LOOPBACK") or the short form ("LOOP") of a
// mnemonic written like "LOOPback", case-insensitive.
static bool Is_choice(const char* input, const char* mnemonic)
{
    char long_form[16], short_form[16], upper_input[16];
    uint8_t l = 0, s = 0, u = 0;
    for (const char* c = mnemonic; *c && l < 15; c++)
    {
        long_form[l++] = (char)toupper((unsigned char)*c);
        if (!islower((unsigned char)*c))
        {
            short_form[s++] = *c;
        }
    }
    long_form[l] = '\0';
    short_form[s] = '\0';
    for (const char* c = input; *c && u < 15; c++)
    {
        upper_input[u++] = (char)toupper((unsigned char)*c);
    }
    upper_input[u] = '\0';
    return (strcmp(upper_input, long_form) == 0) || (strcmp(upper_input, short_form) == 0);
}

static bool Parse_on_off(const char* text, bool* on)
{
    if (Is_choice(text, "ON") || strcmp(text, "1") == 0)
    {
        *on = true;
        return true;
    }
    if (Is_choice(text, "OFF") || strcmp(text, "0") == 0)
    {
        *on = false;
        return true;
    }
    return false;
}

static int8_t Hex_digit_value(char c)
{
    if (c >= '0' && c <= '9') return (int8_t)(c - '0');
    if (c >= 'a' && c <= 'f') return (int8_t)(c - 'a' + 10);
    if (c >= 'A' && c <= 'F') return (int8_t)(c - 'A' + 10);
    return -1;
}

// "0A1BFF", "0A 1B FF", "0x0A,0x1B" -> bytes. Returns the byte count, or -1 on bad input / too long.
static int Parse_hex(const char* text, uint8_t* out, int max_bytes)
{
    int count = 0;
    int high_nibble = -1;
    for (const char* c = text; *c; c++)
    {
        if (*c == ' ' || *c == ',' || *c == ':' || *c == '_')
        {
            continue;
        }
        if (*c == '0' && (c[1] == 'x' || c[1] == 'X') && high_nibble < 0)
        {
            c++; // skip "0x"
            continue;
        }
        int8_t value = Hex_digit_value(*c);
        if (value < 0)
        {
            return -1;
        }
        if (high_nibble < 0)
        {
            high_nibble = value;
        }
        else
        {
            if (count >= max_bytes)
            {
                return -1;
            }
            out[count++] = (uint8_t)((high_nibble << 4) | value);
            high_nibble = -1;
        }
    }
    return (high_nibble < 0) ? count : -1;
}

// bytes -> "0A1BFF" (with the quotes)
static void Format_hex(const uint8_t* data, uint16_t length, char* out)
{
    static const char digits[] = "0123456789ABCDEF";
    *out++ = '"';
    for (uint16_t i = 0; i < length; i++)
    {
        *out++ = digits[data[i] >> 4];
        *out++ = digits[data[i] & 0x0F];
    }
    *out++ = '"';
    *out = '\0';
}

// Text with escapes (\n \r \t \0 \\ \" \' \xHH) -> bytes. Returns the byte count, or -1 on a bad escape.
static int Parse_escaped(const char* text, uint8_t* out, int max_bytes)
{
    int count = 0;
    for (const char* c = text; *c; c++)
    {
        uint8_t byte = (uint8_t)*c;
        if (*c == '\\')
        {
            c++;
            switch (*c)
            {
            case 'n':  byte = '\n'; break;
            case 'r':  byte = '\r'; break;
            case 't':  byte = '\t'; break;
            case '0':  byte = 0;    break;
            case '\\': byte = '\\'; break;
            case '"':  byte = '"';  break;
            case '\'': byte = '\''; break;
            case 'x':
            case 'X':
                {
                    int8_t high = Hex_digit_value(c[1]);
                    int8_t low = (high >= 0) ? Hex_digit_value(c[2]) : -1;
                    if (low < 0)
                    {
                        return -1;
                    }
                    byte = (uint8_t)((high << 4) | low);
                    c += 2;
                }
                break;
            default:
                return -1;
            }
        }
        if (count >= max_bytes)
        {
            return -1;
        }
        out[count++] = byte;
    }
    return count;
}

// Appends one byte to out in escaped form; returns the number of characters written.
static uint8_t Format_escaped_byte(uint8_t byte, char* out)
{
    switch (byte)
    {
    case '\n': return (uint8_t)sprintf(out, "\\n");
    case '\r': return (uint8_t)sprintf(out, "\\r");
    case '\t': return (uint8_t)sprintf(out, "\\t");
    case '\\': return (uint8_t)sprintf(out, "\\\\");
    case '"':  return (uint8_t)sprintf(out, "\\\"");
    default:
        if (byte < 0x20 || byte > 0x7E)
        {
            return (uint8_t)sprintf(out, "\\x%02X", byte);
        }
        out[0] = (char)byte;
        out[1] = '\0';
        return 1;
    }
}



// Receive buffer for the I2C and SPI slaves: written by interrupts, read by the main loop
#define SLAVE_RX_BUFFER_SIZE 512

typedef struct Byte_ring
{
    uint8_t data[SLAVE_RX_BUFFER_SIZE];
    volatile uint16_t head;      // written by the interrupt
    volatile uint16_t tail;      // written by the main loop
    volatile bool overflow;
} Byte_ring;

static void Ring_put(Byte_ring* ring, uint8_t byte)
{
    uint16_t next = (uint16_t)((ring->head + 1) % SLAVE_RX_BUFFER_SIZE);
    if (next == ring->tail)
    {
        ring->overflow = true;
        return;
    }
    ring->data[ring->head] = byte;
    ring->head = next;
}

static uint16_t Ring_count(Byte_ring* ring)
{
    return (uint16_t)((ring->head + SLAVE_RX_BUFFER_SIZE - ring->tail) % SLAVE_RX_BUFFER_SIZE);
}

static void Ring_clear(Byte_ring* ring)
{
    ring->tail = ring->head;
    ring->overflow = false;
}

// Responds with everything received as "<hex>" and removes it
static void Ring_respond_hex(Byte_ring* ring)
{
    uint8_t data[SLAVE_RX_BUFFER_SIZE];
    uint16_t count = 0;
    while ((ring->tail != ring->head) && (count < sizeof(data)))
    {
        data[count++] = ring->data[ring->tail];
        ring->tail = (uint16_t)((ring->tail + 1) % SLAVE_RX_BUFFER_SIZE);
    }
    Format_hex(data, count, response);
    Respond(response);
}

typedef enum { ROLE_MASTER, ROLE_SLAVE } Bus_role;

static bool Parse_role(const char* text, Bus_role* role)
{
    if (Is_choice(text, "MASTer")) { *role = ROLE_MASTER; return true; }
    if (Is_choice(text, "SLAVe"))  { *role = ROLE_SLAVE;  return true; }
    return false;
}

// Sets a fixed slave reply from a <hex> parameter
static uint8_t Set_reply(const char* text, uint8_t* reply, uint16_t* length)
{
    uint8_t data[MAX_TRANSFER_BYTES];
    int count = Parse_hex(text, data, sizeof(data));
    if (count <= 0)
    {
        return Fail(PET_ERR_STRING_DATA, "Invalid hex data (1..128 bytes)");
    }
    __disable_irq();   // the interrupts read the reply
    memcpy(reply, data, (size_t)count);
    *length = (uint16_t)count;
    __enable_irq();
    return 0;
}

//===========================================================================================================
// Common Commands
//===========================================================================================================

static void Interfaces_set_defaults(void);

PET_HANDLER(PET_4882_IDN_query)
{
    Respond(PET_IDN_MANUFACTURER "," PET_IDN_MODEL "," PET_IDN_SERIAL_NUMBER "," PET_IDN_FIRMWARE_VERSION);
    return 0;
}

PET_HANDLER(PET_4882_RST_command)
{
    Interfaces_set_defaults();
    return 0;
}

PET_HANDLER(PET_4882_CLS_command)
{
    PET_Error_Clear();
    return 0;
}


//===========================================================================================================
// SYSTem
//===========================================================================================================

PET_HANDLER(PET_4882_SYSTem_Ld)
{
    //uint8_t response[] = "Firmware Version 1.0\n";
    //PET_4882_Send_response(response);
    //uint8_t message[256];
    //sprintf((char*)message, "ET_4882_SYSTem_NUMber_query %f\n", var_1->f);
    //printf("%s", message);
	if(var_1->string[0] == '1')
	{

		if(var_2->string[0] == '0')
		{
            uint8_t response[] = "GPIO_reset\n";
            printf("%s", response);
			//HAL_GPIO_WritePin(LD1_GPIO_Port, LD1_Pin, 0);
            HAL_GPIO_WritePin(LED1_GPIO_Port, LED1_Pin, GPIO_PIN_SET);
		}
		if(var_2->string[0] == '1')
		{
			//HAL_GPIO_WritePin(LD1_GPIO_Port, LD1_Pin, 1);
            HAL_GPIO_WritePin(LED1_GPIO_Port, LED1_Pin, GPIO_PIN_RESET);
		}
	}
	if(var_1->string[0] == '2')
	{
		if(var_2->string[0] == '0')
		{
			//HAL_GPIO_WritePin(LD2_GPIO_Port, LD2_Pin, 0);
            HAL_GPIO_WritePin(LED2_GPIO_Port, LED2_Pin, GPIO_PIN_SET);
		}
		if(var_2->string[0] == '1')
		{
			//HAL_GPIO_WritePin(LD2_GPIO_Port, LD2_Pin, 1);
            HAL_GPIO_WritePin(LED2_GPIO_Port, LED2_Pin, GPIO_PIN_RESET);
		}
	}
	if(var_1->string[0] == '3')
	{
		if(var_2->string[0] == '0')
		{
			HAL_GPIO_WritePin(LED3_GPIO_Port, LED3_Pin, GPIO_PIN_SET);
		}
		if(var_2->string[0] == '1')
		{
			HAL_GPIO_WritePin(LED3_GPIO_Port, LED3_Pin, GPIO_PIN_RESET);
		}
	}
    return 0;
}

PET_HANDLER(PET_4882_SYSTem_ERRor_query)
{
    // <number>,"<description>;<YYYY-MM-DD HH:MM:SS>"  (SCPI: device-dependent info after ';')
    PET_Error_entry entry;
    PET_Error_Pop(&entry);   // gives 0,"No error" when the queue is empty
    if (entry.timestamp.year == 0)
    {
        snprintf(response, sizeof(response), "%d,\"%s\"", entry.number, entry.description);
    }
    else
    {
        snprintf(response, sizeof(response), "%d,\"%s;%04u-%02u-%02u %02u:%02u:%02u\"", entry.number, entry.description,
                 entry.timestamp.year, entry.timestamp.month, entry.timestamp.day,
                 entry.timestamp.hours, entry.timestamp.minutes, entry.timestamp.seconds);
    }
    Respond(response);
    return 0;
}

PET_HANDLER(PET_4882_SYSTem_ERRor_COUNt_query)
{
    snprintf(response, sizeof(response), "%u", PET_Error_Count());
    Respond(response);
    return 0;
}


//===========================================================================================================
// I2C1
//===========================================================================================================

static uint32_t i2c_frequency = DEFAULT_I2C_FREQUENCY;

// I2C1 slave: answers to i2c_slave_address. Bytes the master writes go into i2c_slave_rx;
// when the master reads, it gets i2c_reply from the first byte on, then 0xFF.
static Bus_role i2c_role = ROLE_MASTER;
static uint8_t i2c_slave_address = DEFAULT_I2C_SLAVE_ADDRESS;
static uint8_t i2c_reply[MAX_TRANSFER_BYTES] = { 0xFF };
static uint16_t i2c_reply_length = 1;
static volatile uint16_t i2c_tx_index;
static uint8_t i2c_rx_byte, i2c_tx_byte;
static Byte_ring i2c_slave_rx;
static volatile bool i2c_slave_error;

static void I2C_slave_listen(void)
{
    if ((i2c_role == ROLE_SLAVE) && (hi2c1.State == HAL_I2C_STATE_READY))
    {
        HAL_I2C_EnableListen_IT(&hi2c1);
    }
}

static uint8_t I2C_reply_byte(uint16_t index)
{
    return (index < i2c_reply_length) ? i2c_reply[index] : 0xFF;
}

void HAL_I2C_AddrCallback(I2C_HandleTypeDef* hi2c, uint8_t TransferDirection, uint16_t AddrMatchCode)
{
    (void)AddrMatchCode;
    if (hi2c != &hi2c1)
    {
        return;
    }
    if (TransferDirection == I2C_DIRECTION_TRANSMIT)   // the master writes: receive byte by byte
    {
        HAL_I2C_Slave_Seq_Receive_IT(hi2c, &i2c_rx_byte, 1, I2C_NEXT_FRAME);
    }
    else                                                // the master reads: send the reply from the start
    {
        i2c_tx_index = 0;
        i2c_tx_byte = I2C_reply_byte(0);
        HAL_I2C_Slave_Seq_Transmit_IT(hi2c, &i2c_tx_byte, 1, I2C_NEXT_FRAME);
    }
}

void HAL_I2C_SlaveRxCpltCallback(I2C_HandleTypeDef* hi2c)
{
    if (hi2c != &hi2c1)
    {
        return;
    }
    Ring_put(&i2c_slave_rx, i2c_rx_byte);
    if (hi2c->State == HAL_I2C_STATE_LISTEN)
    {
        HAL_I2C_Slave_Seq_Receive_IT(hi2c, &i2c_rx_byte, 1, I2C_NEXT_FRAME);
    }
    else
    {
        I2C_slave_listen();
    }
}

void HAL_I2C_SlaveTxCpltCallback(I2C_HandleTypeDef* hi2c)
{
    if (hi2c != &hi2c1)
    {
        return;
    }
    if (hi2c->State == HAL_I2C_STATE_LISTEN)   // byte sent, the master keeps reading
    {
        i2c_tx_index++;
        i2c_tx_byte = I2C_reply_byte(i2c_tx_index);
        HAL_I2C_Slave_Seq_Transmit_IT(hi2c, &i2c_tx_byte, 1, I2C_NEXT_FRAME);
    }
    else                                       // the master ended the read with NACK
    {
        I2C_slave_listen();
    }
}

void HAL_I2C_ListenCpltCallback(I2C_HandleTypeDef* hi2c)
{
    if (hi2c == &hi2c1)
    {
        I2C_slave_listen();
    }
}

void HAL_I2C_ErrorCallback(I2C_HandleTypeDef* hi2c)
{
    if (hi2c != &hi2c1)
    {
        return;
    }
    // AF (NACK) is the normal end of a master read, and also reported at a STOP after a write
    if ((HAL_I2C_GetError(hi2c) & ~HAL_I2C_ERROR_AF) != 0U)
    {
        i2c_slave_error = true;
    }
    I2C_slave_listen();
}

static void I2C_slave_poll(void)
{
    if (i2c_role != ROLE_SLAVE)
    {
        return;
    }
    I2C_slave_listen();   // safety net: listen again if an error path left the peripheral idle
    if (i2c_slave_error)
    {
        i2c_slave_error = false;
        PET_Error_Push(PET_ERR_I2C_SLAVE, "I2C slave bus error");
    }
    if (i2c_slave_rx.overflow)
    {
        i2c_slave_rx.overflow = false;
        PET_Error_Push(PET_ERR_I2C_SLAVE, "I2C slave receive overflow");
    }
}

static uint8_t I2C_require_master(void)
{
    if (i2c_role != ROLE_MASTER)
    {
        return Fail(PET_ERR_SETTINGS_CONFLICT, "I2C is in SLAVe role");
    }
    return 0;
}

static uint8_t I2C_apply(uint32_t frequency)
{
    hi2c1.Init.ClockSpeed = frequency;
    hi2c1.Init.DutyCycle = I2C_DUTYCYCLE_2;
    hi2c1.Init.OwnAddress1 = (i2c_role == ROLE_SLAVE) ? ((uint32_t)i2c_slave_address << 1) : 0U;
    HAL_I2C_DeInit(&hi2c1);
    if (HAL_I2C_Init(&hi2c1) != HAL_OK)
    {
        return Fail(PET_ERR_I2C, "I2C init failed");
    }
    i2c_frequency = frequency;
    if ((i2c_role == ROLE_SLAVE) && (HAL_I2C_EnableListen_IT(&hi2c1) != HAL_OK))
    {
        return Fail(PET_ERR_I2C_SLAVE, "I2C slave start failed");
    }
    return 0;
}

static uint8_t I2C_fail(void)
{
    uint32_t error = HAL_I2C_GetError(&hi2c1);
    if (error & HAL_I2C_ERROR_AF)
    {
        return Fail(PET_ERR_I2C, "I2C no ACK from device");
    }
    // Bus error, arbitration lost or timeout: re-initialize to release a stuck bus
    I2C_apply(i2c_frequency);
    if (error & HAL_I2C_ERROR_BERR) return Fail(PET_ERR_I2C, "I2C bus error");
    if (error & HAL_I2C_ERROR_ARLO) return Fail(PET_ERR_I2C, "I2C arbitration lost");
    return Fail(PET_ERR_I2C, "I2C timeout");
}

static bool I2C_parse_address(const char* text, uint16_t* address)
{
    uint32_t value;
    if (!Parse_uint(text, &value) || value > 0x7F)
    {
        return false;
    }
    *address = (uint16_t)(value << 1); // HAL wants the address in bits 7..1
    return true;
}

PET_HANDLER(PET_4882_I2C_FREQuency)
{
    uint32_t frequency;
    if (!Parse_uint(var_1->string, &frequency))
    {
        return Fail(PET_ERR_ILLEGAL_PARAMETER, "Frequency must be an integer");
    }
    if (frequency < 10000 || frequency > 400000)
    {
        return Fail(PET_ERR_DATA_OUT_OF_RANGE, "I2C frequency 10000..400000");
    }
    return I2C_apply(frequency);
}

PET_HANDLER(PET_4882_I2C_SCAN_query)
{
    if (I2C_require_master() != 0)
    {
        return 1;
    }
    char* out = response;
    out[0] = '\0';
    for (uint16_t address = 0x08; address <= 0x77; address++)
    {
        HAL_StatusTypeDef status = HAL_I2C_IsDeviceReady(&hi2c1, (uint16_t)(address << 1), 1, 2);
        if (status == HAL_OK)
        {
            out += sprintf(out, "%s0x%02X", (out == response) ? "" : ",", address);
        }
        else if (status == HAL_BUSY)
        {
            // SDA or SCL held low (no pull-ups, or a device stuck): no point trying every address
            I2C_apply(i2c_frequency);
            return Fail(PET_ERR_I2C, "I2C bus busy, check pull-ups");
        }
    }
    Respond((out == response) ? "NONE" : response);
    return 0;
}

PET_HANDLER(PET_4882_I2C_WRITe)
{
    if (I2C_require_master() != 0)
    {
        return 1;
    }
    uint16_t address;
    uint8_t data[MAX_TRANSFER_BYTES];
    if (!I2C_parse_address(var_1->string, &address))
    {
        return Fail(PET_ERR_DATA_OUT_OF_RANGE, "I2C address 0..0x7F");
    }
    int length = Parse_hex(var_2->string, data, sizeof(data));
    if (length <= 0)
    {
        return Fail(PET_ERR_STRING_DATA, "Invalid hex data (1..128 bytes)");
    }
    if (HAL_I2C_Master_Transmit(&hi2c1, address, data, (uint16_t)length, I2C_TIMEOUT_MS) != HAL_OK)
    {
        return I2C_fail();
    }
    return 0;
}

PET_HANDLER(PET_4882_I2C_READ_query)
{
    if (I2C_require_master() != 0)
    {
        return 1;
    }
    uint16_t address;
    uint32_t count;
    uint8_t data[MAX_TRANSFER_BYTES];
    if (!I2C_parse_address(var_1->string, &address))
    {
        return Fail(PET_ERR_DATA_OUT_OF_RANGE, "I2C address 0..0x7F");
    }
    if (!Parse_uint(var_2->string, &count) || count < 1 || count > MAX_TRANSFER_BYTES)
    {
        return Fail(PET_ERR_DATA_OUT_OF_RANGE, "Byte count 1..128");
    }
    if (HAL_I2C_Master_Receive(&hi2c1, address, data, (uint16_t)count, I2C_TIMEOUT_MS) != HAL_OK)
    {
        return I2C_fail();
    }
    Format_hex(data, (uint16_t)count, response);
    Respond(response);
    return 0;
}

PET_HANDLER(PET_4882_I2C_REGister_WRITe)
{
    if (I2C_require_master() != 0)
    {
        return 1;
    }
    uint16_t address;
    uint32_t reg;
    uint8_t data[MAX_TRANSFER_BYTES];
    if (!I2C_parse_address(var_1->string, &address))
    {
        return Fail(PET_ERR_DATA_OUT_OF_RANGE, "I2C address 0..0x7F");
    }
    if (!Parse_uint(var_2->string, &reg) || reg > 0xFF)
    {
        return Fail(PET_ERR_DATA_OUT_OF_RANGE, "Register 0..0xFF");
    }
    int length = Parse_hex(var_3->string, data, sizeof(data));
    if (length <= 0)
    {
        return Fail(PET_ERR_STRING_DATA, "Invalid hex data (1..128 bytes)");
    }
    if (HAL_I2C_Mem_Write(&hi2c1, address, (uint16_t)reg, I2C_MEMADD_SIZE_8BIT, data, (uint16_t)length, I2C_TIMEOUT_MS) != HAL_OK)
    {
        return I2C_fail();
    }
    return 0;
}

PET_HANDLER(PET_4882_I2C_REGister_READ_query)
{
    if (I2C_require_master() != 0)
    {
        return 1;
    }
    uint16_t address;
    uint32_t reg, count;
    uint8_t data[MAX_TRANSFER_BYTES];
    if (!I2C_parse_address(var_1->string, &address))
    {
        return Fail(PET_ERR_DATA_OUT_OF_RANGE, "I2C address 0..0x7F");
    }
    if (!Parse_uint(var_2->string, &reg) || reg > 0xFF)
    {
        return Fail(PET_ERR_DATA_OUT_OF_RANGE, "Register 0..0xFF");
    }
    if (!Parse_uint(var_3->string, &count) || count < 1 || count > MAX_TRANSFER_BYTES)
    {
        return Fail(PET_ERR_DATA_OUT_OF_RANGE, "Byte count 1..128");
    }
    if (HAL_I2C_Mem_Read(&hi2c1, address, (uint16_t)reg, I2C_MEMADD_SIZE_8BIT, data, (uint16_t)count, I2C_TIMEOUT_MS) != HAL_OK)
    {
        return I2C_fail();
    }
    Format_hex(data, (uint16_t)count, response);
    Respond(response);
    return 0;
}

PET_HANDLER(PET_4882_I2C_CONFig_query)
{
    snprintf(response, sizeof(response), "%lu,%s,0x%02X", (unsigned long)i2c_frequency,
             (i2c_role == ROLE_SLAVE) ? "SLAVE" : "MASTER", i2c_slave_address);
    Respond(response);
    return 0;
}

PET_HANDLER(PET_4882_I2C_ROLE)
{
    Bus_role role;
    if (!Parse_role(var_1->string, &role))
    {
        return Fail(PET_ERR_ILLEGAL_PARAMETER, "Role MAST or SLAV");
    }
    i2c_role = role;
    Ring_clear(&i2c_slave_rx);
    return I2C_apply(i2c_frequency);
}

PET_HANDLER(PET_4882_I2C_ROLE_query)
{
    Respond((i2c_role == ROLE_SLAVE) ? "SLAVE" : "MASTER");
    return 0;
}

PET_HANDLER(PET_4882_I2C_ADDRess)
{
    uint32_t address;
    if (!Parse_uint(var_1->string, &address) || address < 0x08 || address > 0x77)
    {
        return Fail(PET_ERR_DATA_OUT_OF_RANGE, "I2C slave address 0x08..0x77");
    }
    i2c_slave_address = (uint8_t)address;
    if (i2c_role == ROLE_SLAVE)
    {
        return I2C_apply(i2c_frequency);
    }
    return 0;
}

PET_HANDLER(PET_4882_I2C_ADDRess_query)
{
    snprintf(response, sizeof(response), "0x%02X", i2c_slave_address);
    Respond(response);
    return 0;
}

PET_HANDLER(PET_4882_I2C_SLAVe_REPLy)
{
    return Set_reply(var_1->string, i2c_reply, &i2c_reply_length);
}

PET_HANDLER(PET_4882_I2C_SLAVe_REPLy_query)
{
    Format_hex(i2c_reply, i2c_reply_length, response);
    Respond(response);
    return 0;
}

PET_HANDLER(PET_4882_I2C_SLAVe_READ_query)
{
    Ring_respond_hex(&i2c_slave_rx);
    return 0;
}

PET_HANDLER(PET_4882_I2C_SLAVe_COUNt_query)
{
    snprintf(response, sizeof(response), "%u", Ring_count(&i2c_slave_rx));
    Respond(response);
    return 0;
}


//===========================================================================================================
// SPI1 (master) with six chip selects SPI1_CS1..SPI1_CS6 (PD3..PD8), each active low or active high
//===========================================================================================================

static const uint32_t spi_prescalers[8] = {
    SPI_BAUDRATEPRESCALER_2, SPI_BAUDRATEPRESCALER_4, SPI_BAUDRATEPRESCALER_8, SPI_BAUDRATEPRESCALER_16,
    SPI_BAUDRATEPRESCALER_32, SPI_BAUDRATEPRESCALER_64, SPI_BAUDRATEPRESCALER_128, SPI_BAUDRATEPRESCALER_256
};

static uint32_t SPI_frequency(void)
{
    for (uint8_t i = 0; i < 8; i++)
    {
        if (spi_prescalers[i] == hspi1.Init.BaudRatePrescaler)
        {
            return HAL_RCC_GetPCLK2Freq() >> (i + 1);
        }
    }
    return 0;
}

// SPI1 slave: always selected (no slave select input). Every byte the master clocks in goes into
// spi_slave_rx; the bytes clocked out are spi_reply, repeated over and over.
static Bus_role spi_role = ROLE_MASTER;
static uint8_t spi_reply[MAX_TRANSFER_BYTES] = { 0xFF };
static uint16_t spi_reply_length = 1;
static volatile uint16_t spi_tx_index;
static uint8_t spi_rx_byte, spi_tx_byte;
static Byte_ring spi_slave_rx;
static volatile bool spi_slave_error;

static void SPI_slave_arm(void)
{
    spi_tx_byte = spi_reply[spi_tx_index % spi_reply_length];
    HAL_SPI_TransmitReceive_IT(&hspi1, &spi_tx_byte, &spi_rx_byte, 1);
}

void HAL_SPI_TxRxCpltCallback(SPI_HandleTypeDef* hspi)
{
    if ((hspi != &hspi1) || (spi_role != ROLE_SLAVE))
    {
        return;
    }
    Ring_put(&spi_slave_rx, spi_rx_byte);
    spi_tx_index = (uint16_t)((spi_tx_index + 1) % spi_reply_length);
    SPI_slave_arm();
}

void HAL_SPI_ErrorCallback(SPI_HandleTypeDef* hspi)
{
    if ((hspi != &hspi1) || (spi_role != ROLE_SLAVE))
    {
        return;
    }
    __HAL_SPI_CLEAR_OVRFLAG(hspi);   // the master was faster than the byte-by-byte handling
    spi_slave_error = true;
    if (hspi->State == HAL_SPI_STATE_READY)
    {
        SPI_slave_arm();
    }
}

static void SPI_slave_poll(void)
{
    if (spi_role != ROLE_SLAVE)
    {
        return;
    }
    if (hspi1.State == HAL_SPI_STATE_READY)   // safety net: always be ready for the master
    {
        SPI_slave_arm();
    }
    if (spi_slave_error)
    {
        spi_slave_error = false;
        PET_Error_Push(PET_ERR_SPI_SLAVE, "SPI slave overrun, data lost");
    }
    if (spi_slave_rx.overflow)
    {
        spi_slave_rx.overflow = false;
        PET_Error_Push(PET_ERR_SPI_SLAVE, "SPI slave receive overflow");
    }
}

// Master: SCK and MOSI are outputs, MISO input. Slave: the other way round.
static void SPI_configure_pins(Bus_role role)
{
    GPIO_InitTypeDef init = {0};
    init.Speed = GPIO_SPEED_FREQ_HIGH;
    if (role == ROLE_SLAVE)
    {
        // Weak pulls keep unconnected inputs quiet: SCK at its idle level, MOSI low
        init.Mode = GPIO_MODE_INPUT;
        init.Pin = GPIO_PIN_5;                                // SCK
        init.Pull = (hspi1.Init.CLKPolarity == SPI_POLARITY_HIGH) ? GPIO_PULLUP : GPIO_PULLDOWN;
        HAL_GPIO_Init(GPIOA, &init);
        init.Pin = GPIO_PIN_7;                                // MOSI
        init.Pull = GPIO_PULLDOWN;
        HAL_GPIO_Init(GPIOA, &init);
    }
    else
    {
        init.Mode = GPIO_MODE_AF_PP;
        init.Pull = GPIO_NOPULL;
        init.Pin = GPIO_PIN_5 | GPIO_PIN_7;                   // SCK, MOSI
        HAL_GPIO_Init(GPIOA, &init);
    }
    init.Pull = GPIO_NOPULL;
    init.Pin = GPIO_PIN_6;                                    // MISO
    init.Mode = (role == ROLE_SLAVE) ? GPIO_MODE_AF_PP : GPIO_MODE_INPUT;
    HAL_GPIO_Init(GPIOA, &init);
}

static uint8_t SPI_require_master(void)
{
    if (spi_role != ROLE_MASTER)
    {
        return Fail(PET_ERR_SETTINGS_CONFLICT, "SPI is in SLAVe role");
    }
    return 0;
}

static uint8_t SPI_apply(void)
{
    HAL_SPI_Abort(&hspi1);   // stop a pending slave transfer
    if (spi_role == ROLE_SLAVE)
    {
        SPI_configure_pins(ROLE_SLAVE);   // stop driving SCK / MOSI before the master can clock
    }
    hspi1.Init.Mode = (spi_role == ROLE_SLAVE) ? SPI_MODE_SLAVE : SPI_MODE_MASTER;
    hspi1.Init.NSS = SPI_NSS_SOFT;        // slave: always selected
    uint32_t prescaler = hspi1.Init.BaudRatePrescaler;   // HAL_SPI_Init overwrites it in slave mode
    HAL_StatusTypeDef status = HAL_SPI_Init(&hspi1);
    hspi1.Init.BaudRatePrescaler = prescaler;            // keep the master clock setting
    if (status != HAL_OK)
    {
        return Fail(PET_ERR_SPI, "SPI init failed");
    }
    if (spi_role == ROLE_MASTER)
    {
        SPI_configure_pins(ROLE_MASTER);
    }
    else
    {
        spi_tx_index = 0;
        SPI_slave_arm();
    }
    return 0;
}

PET_HANDLER(PET_4882_SPI_FREQuency)
{
    uint32_t frequency;
    if (!Parse_uint(var_1->string, &frequency))
    {
        return Fail(PET_ERR_ILLEGAL_PARAMETER, "Frequency must be an integer");
    }
    // Fastest clock that is not above the requested one
    uint32_t pclk = HAL_RCC_GetPCLK2Freq();
    for (uint8_t i = 0; i < 8; i++)
    {
        if ((pclk >> (i + 1)) <= frequency)
        {
            hspi1.Init.BaudRatePrescaler = spi_prescalers[i];
            return SPI_apply();
        }
    }
    return Fail(PET_ERR_DATA_OUT_OF_RANGE, "SPI frequency too low");
}

PET_HANDLER(PET_4882_SPI_MODE)
{
    uint32_t mode;
    if (!Parse_uint(var_1->string, &mode) || mode > 3)
    {
        return Fail(PET_ERR_DATA_OUT_OF_RANGE, "SPI mode 0..3");
    }
    hspi1.Init.CLKPolarity = (mode & 2) ? SPI_POLARITY_HIGH : SPI_POLARITY_LOW;
    hspi1.Init.CLKPhase = (mode & 1) ? SPI_PHASE_2EDGE : SPI_PHASE_1EDGE;
    return SPI_apply();
}

PET_HANDLER(PET_4882_SPI_ORDer)
{
    if (Is_choice(var_1->string, "MSB"))
    {
        hspi1.Init.FirstBit = SPI_FIRSTBIT_MSB;
    }
    else if (Is_choice(var_1->string, "LSB"))
    {
        hspi1.Init.FirstBit = SPI_FIRSTBIT_LSB;
    }
    else
    {
        return Fail(PET_ERR_ILLEGAL_PARAMETER, "Bit order MSB or LSB");
    }
    return SPI_apply();
}

#define SPI_CS_COUNT 6

typedef struct Spi_cs
{
    GPIO_TypeDef* port;
    uint16_t pin;
} Spi_cs;

static const Spi_cs spi_cs[SPI_CS_COUNT] = {
    { SPI1_CS1_GPIO_Port, SPI1_CS1_Pin },
    { SPI1_CS2_GPIO_Port, SPI1_CS2_Pin },
    { SPI1_CS3_GPIO_Port, SPI1_CS3_Pin },
    { SPI1_CS4_GPIO_Port, SPI1_CS4_Pin },
    { SPI1_CS5_GPIO_Port, SPI1_CS5_Pin },
    { SPI1_CS6_GPIO_Port, SPI1_CS6_Pin },
};

static bool spi_cs_active_high[SPI_CS_COUNT];   // false = active low (default)

static void SPI_cs_set(uint8_t index, bool active)
{
    GPIO_PinState level = (active == spi_cs_active_high[index]) ? GPIO_PIN_SET : GPIO_PIN_RESET;
    HAL_GPIO_WritePin(spi_cs[index].port, spi_cs[index].pin, level);
}

static void SPI_cs_set_defaults(void)
{
    for (uint8_t i = 0; i < SPI_CS_COUNT; i++)
    {
        spi_cs_active_high[i] = false;
        SPI_cs_set(i, false);   // all deselected
    }
}

// "0".."6" -> -1 (no chip select) or 0..5
static bool SPI_parse_cs(const char* text, int8_t* index, bool allow_none)
{
    uint32_t number;
    if (!Parse_uint(text, &number) || number > SPI_CS_COUNT || (number == 0 && !allow_none))
    {
        return false;
    }
    *index = (int8_t)number - 1;
    return true;
}

PET_HANDLER(PET_4882_SPI_TRANsfer_query)
{
    if (SPI_require_master() != 0)
    {
        return 1;
    }
    int8_t cs;
    uint8_t tx[MAX_TRANSFER_BYTES];
    uint8_t rx[MAX_TRANSFER_BYTES];
    if (!SPI_parse_cs(var_1->string, &cs, true))
    {
        return Fail(PET_ERR_DATA_OUT_OF_RANGE, "SPI chip select 0..6");
    }
    int length = Parse_hex(var_2->string, tx, sizeof(tx));
    if (length <= 0)
    {
        return Fail(PET_ERR_STRING_DATA, "Invalid hex data (1..128 bytes)");
    }
    if (cs >= 0)
    {
        SPI_cs_set((uint8_t)cs, true);
    }
    HAL_StatusTypeDef status = HAL_SPI_TransmitReceive(&hspi1, tx, rx, (uint16_t)length, SPI_TIMEOUT_MS);
    if (cs >= 0)
    {
        SPI_cs_set((uint8_t)cs, false);
    }
    if (status != HAL_OK)
    {
        return Fail(PET_ERR_SPI, "SPI transfer failed");
    }
    Format_hex(rx, (uint16_t)length, response);
    Respond(response);
    return 0;
}

PET_HANDLER(PET_4882_SPI_CS_POLarity)
{
    int8_t cs;
    if (!SPI_parse_cs(var_1->string, &cs, false))
    {
        return Fail(PET_ERR_DATA_OUT_OF_RANGE, "SPI chip select 1..6");
    }
    if (Is_choice(var_2->string, "HIGH"))     spi_cs_active_high[cs] = true;
    else if (Is_choice(var_2->string, "LOW")) spi_cs_active_high[cs] = false;
    else return Fail(PET_ERR_ILLEGAL_PARAMETER, "Active level LOW or HIGH");
    SPI_cs_set((uint8_t)cs, false);   // drive the new inactive level right away
    return 0;
}

PET_HANDLER(PET_4882_SPI_CS_POLarity_query)
{
    int8_t cs;
    if (!SPI_parse_cs(var_1->string, &cs, false))
    {
        return Fail(PET_ERR_DATA_OUT_OF_RANGE, "SPI chip select 1..6");
    }
    Respond(spi_cs_active_high[cs] ? "HIGH" : "LOW");
    return 0;
}

PET_HANDLER(PET_4882_SPI_CONFig_query)
{
    uint8_t mode = ((hspi1.Init.CLKPolarity == SPI_POLARITY_HIGH) ? 2 : 0) + ((hspi1.Init.CLKPhase == SPI_PHASE_2EDGE) ? 1 : 0);
    snprintf(response, sizeof(response), "%lu,%u,%s,%s", (unsigned long)SPI_frequency(), mode,
             (hspi1.Init.FirstBit == SPI_FIRSTBIT_LSB) ? "LSB" : "MSB", (spi_role == ROLE_SLAVE) ? "SLAVE" : "MASTER");
    Respond(response);
    return 0;
}

PET_HANDLER(PET_4882_SPI_ROLE)
{
    Bus_role role;
    if (!Parse_role(var_1->string, &role))
    {
        return Fail(PET_ERR_ILLEGAL_PARAMETER, "Role MAST or SLAV");
    }
    spi_role = role;
    Ring_clear(&spi_slave_rx);
    return SPI_apply();
}

PET_HANDLER(PET_4882_SPI_ROLE_query)
{
    Respond((spi_role == ROLE_SLAVE) ? "SLAVE" : "MASTER");
    return 0;
}

PET_HANDLER(PET_4882_SPI_SLAVe_REPLy)
{
    uint8_t result = Set_reply(var_1->string, spi_reply, &spi_reply_length);
    if ((result == 0) && (spi_role == ROLE_SLAVE))
    {
        SPI_apply();   // restart the reply at its first byte
    }
    return result;
}

PET_HANDLER(PET_4882_SPI_SLAVe_REPLy_query)
{
    Format_hex(spi_reply, spi_reply_length, response);
    Respond(response);
    return 0;
}

PET_HANDLER(PET_4882_SPI_SLAVe_READ_query)
{
    Ring_respond_hex(&spi_slave_rx);
    return 0;
}

PET_HANDLER(PET_4882_SPI_SLAVe_COUNt_query)
{
    snprintf(response, sizeof(response), "%u", Ring_count(&spi_slave_rx));
    Respond(response);
    return 0;
}


//===========================================================================================================
// USART1 and RS485 (USART2)
//===========================================================================================================

typedef struct Uart_port
{
    UART_HandleTypeDef* huart;
    const char* name;
    bool is_rs485;
    int16_t error_number;
    int16_t overflow_error_number;
    uint8_t rx_byte;                    // HAL receives one byte at a time into this
    volatile uint16_t head;             // written by the interrupt
    volatile uint16_t tail;             // written by the main loop
    volatile bool overflow;
    uint8_t data[UART_RX_BUFFER_SIZE];
} Uart_port;

static Uart_port usart1_port = { .huart = &huart1, .name = "USART1", .is_rs485 = false,
                                 .error_number = PET_ERR_USART1, .overflow_error_number = PET_ERR_USART1_RX_OVERFLOW };
static Uart_port rs485_port  = { .huart = &huart2, .name = "RS485", .is_rs485 = true,
                                 .error_number = PET_ERR_RS485, .overflow_error_number = PET_ERR_RS485_RX_OVERFLOW };

// SCPI command port (USART3): received by interrupt so no byte is lost while a command runs
static uint8_t command_rx_byte;
static uint8_t command_rx_data[COMMAND_RX_BUFFER_SIZE];
static volatile uint16_t command_rx_head, command_rx_tail;
static volatile bool command_rx_overflow;

bool PET_SCPI_Commands_Read_command_byte(uint8_t* byte)
{
    if (command_rx_tail == command_rx_head)
    {
        return false;
    }
    *byte = command_rx_data[command_rx_tail];
    command_rx_tail = (uint16_t)((command_rx_tail + 1) % COMMAND_RX_BUFFER_SIZE);
    return true;
}

static void Command_rx_byte_received(void)
{
    uint16_t next = (uint16_t)((command_rx_head + 1) % COMMAND_RX_BUFFER_SIZE);
    if (next == command_rx_tail)
    {
        command_rx_overflow = true;
    }
    else
    {
        command_rx_data[command_rx_head] = command_rx_byte;
        command_rx_head = next;
    }
    HAL_UART_Receive_IT(&huart3, &command_rx_byte, 1);
}

static Uart_port* Uart_port_of(UART_HandleTypeDef* huart)
{
    if (huart == usart1_port.huart) return &usart1_port;
    if (huart == rs485_port.huart) return &rs485_port;
    return 0;
}

// RS485 line driver: DE high = transmit, /RE high = receiver off (no echo of our own frame)
static void RS485_set_transmit(bool transmit)
{
    GPIO_PinState level = transmit ? GPIO_PIN_SET : GPIO_PIN_RESET;
    HAL_GPIO_WritePin(RS485_DE_GPIO_Port, RS485_DE_Pin, level);
    HAL_GPIO_WritePin(RS485_RE_GPIO_Port, RS485_RE_Pin, level);
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef* huart)
{
    if (huart == &huart3)
    {
        Command_rx_byte_received();
        return;
    }
    Uart_port* port = Uart_port_of(huart);
    if (port == 0)
    {
        return;
    }
    uint16_t next = (uint16_t)((port->head + 1) % UART_RX_BUFFER_SIZE);
    if (next == port->tail)
    {
        port->overflow = true;
    }
    else
    {
        port->data[port->head] = port->rx_byte;
        port->head = next;
    }
    HAL_UART_Receive_IT(huart, &port->rx_byte, 1);
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef* huart)
{
    if ((huart == &huart3) && (huart->RxState == HAL_UART_STATE_READY))
    {
        HAL_UART_Receive_IT(&huart3, &command_rx_byte, 1);
        return;
    }
    Uart_port* port = Uart_port_of(huart);
    if ((port != 0) && (huart->RxState == HAL_UART_STATE_READY))
    {
        HAL_UART_Receive_IT(huart, &port->rx_byte, 1); // restart reception after an overrun / framing error
    }
}

static uint16_t Uart_rx_count(Uart_port* port)
{
    return (uint16_t)((port->head + UART_RX_BUFFER_SIZE - port->tail) % UART_RX_BUFFER_SIZE);
}

static uint8_t Uart_apply(Uart_port* port, uint32_t baud, uint32_t parity, uint32_t stop_bits)
{
    UART_HandleTypeDef* huart = port->huart;
    HAL_UART_AbortReceive(huart);
    huart->Init.BaudRate = baud;
    huart->Init.Parity = parity;
    huart->Init.WordLength = (parity == UART_PARITY_NONE) ? UART_WORDLENGTH_8B : UART_WORDLENGTH_9B; // 8 data bits + parity
    huart->Init.StopBits = stop_bits;
    if (HAL_UART_Init(huart) != HAL_OK)
    {
        snprintf(response, sizeof(response), "%s init failed", port->name);
        return Fail(port->error_number, response);
    }
    HAL_UART_Receive_IT(huart, &port->rx_byte, 1);
    return 0;
}

static uint8_t Uart_baud(Uart_port* port, const char* text)
{
    uint32_t baud;
    if (!Parse_uint(text, &baud))
    {
        return Fail(PET_ERR_ILLEGAL_PARAMETER, "Baud rate must be an integer");
    }
    uint32_t pclk = (port->huart->Instance == USART1) ? HAL_RCC_GetPCLK2Freq() : HAL_RCC_GetPCLK1Freq();
    if (baud < 300 || baud > pclk / 16)
    {
        return Fail(PET_ERR_DATA_OUT_OF_RANGE, "Baud rate out of range");
    }
    return Uart_apply(port, baud, port->huart->Init.Parity, port->huart->Init.StopBits);
}

static uint8_t Uart_parity(Uart_port* port, const char* text)
{
    uint32_t parity;
    if (Is_choice(text, "NONE"))      parity = UART_PARITY_NONE;
    else if (Is_choice(text, "EVEN")) parity = UART_PARITY_EVEN;
    else if (Is_choice(text, "ODD"))  parity = UART_PARITY_ODD;
    else return Fail(PET_ERR_ILLEGAL_PARAMETER, "Parity NONE, EVEN or ODD");
    return Uart_apply(port, port->huart->Init.BaudRate, parity, port->huart->Init.StopBits);
}

static uint8_t Uart_stop(Uart_port* port, const char* text)
{
    uint32_t stop_bits;
    if (strcmp(text, "1") == 0)      stop_bits = UART_STOPBITS_1;
    else if (strcmp(text, "2") == 0) stop_bits = UART_STOPBITS_2;
    else return Fail(PET_ERR_ILLEGAL_PARAMETER, "Stop bits 1 or 2");
    return Uart_apply(port, port->huart->Init.BaudRate, port->huart->Init.Parity, stop_bits);
}

static uint8_t Uart_write(Uart_port* port, const char* text)
{
    uint8_t data[256];
    int length = Parse_escaped(text, data, sizeof(data));
    if (length < 0)
    {
        return Fail(PET_ERR_STRING_DATA, "Invalid escape sequence");
    }
    if (length == 0)
    {
        return 0;
    }
    uint32_t timeout = (uint32_t)length * 12U * 1000U / port->huart->Init.BaudRate + 50U;
    if (port->is_rs485)
    {
        RS485_set_transmit(true);
    }
    HAL_StatusTypeDef status = HAL_UART_Transmit(port->huart, data, (uint16_t)length, timeout); // returns after the last stop bit
    if (port->is_rs485)
    {
        RS485_set_transmit(false);
    }
    if (status != HAL_OK)
    {
        snprintf(response, sizeof(response), "%s transmit failed", port->name);
        return Fail(port->error_number, response);
    }
    return 0;
}

static uint8_t Uart_read(Uart_port* port)
{
    char* out = response;
    *out++ = '"';
    // Leave room for one escaped byte (4), the closing quote and '\0'
    while ((port->tail != port->head) && ((out - response) < (RESPONSE_BUFFER_SIZE - 6)))
    {
        out += Format_escaped_byte(port->data[port->tail], out);
        port->tail = (uint16_t)((port->tail + 1) % UART_RX_BUFFER_SIZE);
    }
    *out++ = '"';
    *out = '\0';
    Respond(response);
    return 0;
}

static uint8_t Uart_count(Uart_port* port)
{
    snprintf(response, sizeof(response), "%u", Uart_rx_count(port));
    Respond(response);
    return 0;
}

static uint8_t Uart_clear(Uart_port* port)
{
    port->tail = port->head;
    return 0;
}

static uint8_t Uart_config(Uart_port* port)
{
    UART_InitTypeDef* init = &port->huart->Init;
    const char* parity = (init->Parity == UART_PARITY_EVEN) ? "EVEN" : (init->Parity == UART_PARITY_ODD) ? "ODD" : "NONE";
    snprintf(response, sizeof(response), "%lu,%s,%u", (unsigned long)init->BaudRate, parity,
             (init->StopBits == UART_STOPBITS_2) ? 2 : 1);
    Respond(response);
    return 0;
}

static void Uart_poll(Uart_port* port)
{
    if (port->overflow)
    {
        port->overflow = false;
        snprintf(response, sizeof(response), "%s receive buffer overflow", port->name);
        PET_Error_Push(port->overflow_error_number, response);
    }
}

PET_HANDLER(PET_4882_USART1_BAUD)          { return Uart_baud(&usart1_port, var_1->string); }
PET_HANDLER(PET_4882_USART1_PARity)        { return Uart_parity(&usart1_port, var_1->string); }
PET_HANDLER(PET_4882_USART1_STOP)          { return Uart_stop(&usart1_port, var_1->string); }
PET_HANDLER(PET_4882_USART1_WRITe)         { return Uart_write(&usart1_port, var_1->string); }
PET_HANDLER(PET_4882_USART1_READ_query)    { return Uart_read(&usart1_port); }
PET_HANDLER(PET_4882_USART1_COUNt_query)   { return Uart_count(&usart1_port); }
PET_HANDLER(PET_4882_USART1_CLEar)         { return Uart_clear(&usart1_port); }
PET_HANDLER(PET_4882_USART1_CONFig_query)  { return Uart_config(&usart1_port); }

PET_HANDLER(PET_4882_RS485_BAUD)           { return Uart_baud(&rs485_port, var_1->string); }
PET_HANDLER(PET_4882_RS485_PARity)         { return Uart_parity(&rs485_port, var_1->string); }
PET_HANDLER(PET_4882_RS485_STOP)           { return Uart_stop(&rs485_port, var_1->string); }
PET_HANDLER(PET_4882_RS485_WRITe)          { return Uart_write(&rs485_port, var_1->string); }
PET_HANDLER(PET_4882_RS485_READ_query)     { return Uart_read(&rs485_port); }
PET_HANDLER(PET_4882_RS485_COUNt_query)    { return Uart_count(&rs485_port); }
PET_HANDLER(PET_4882_RS485_CLEar)          { return Uart_clear(&rs485_port); }
PET_HANDLER(PET_4882_RS485_CONFig_query)   { return Uart_config(&rs485_port); }


//===========================================================================================================
// CAN
//===========================================================================================================

typedef struct Can_frame
{
    uint32_t id;
    bool extended;
    bool remote;
    uint8_t length;
    uint8_t data[8];
} Can_frame;

static uint32_t can_bitrate = DEFAULT_CAN_BITRATE;
static uint32_t can_mode = CAN_MODE_NORMAL;
static bool can_enabled = false;
static bool can_rx_overflow = false;
static Can_frame can_rx_frames[CAN_RX_BUFFER_SIZE];
static uint8_t can_rx_head, can_rx_tail;

// Bit timing for the bit rate, sample point near 87.5 %. Returns false if not possible.
static bool CAN_timing(uint32_t bitrate, uint32_t* prescaler, uint32_t* bs1, uint32_t* bs2)
{
    uint32_t pclk = HAL_RCC_GetPCLK1Freq();
    for (uint32_t p = 1; p <= 1024; p++)
    {
        if (pclk % (p * bitrate) != 0)
        {
            continue;
        }
        uint32_t quanta = pclk / (p * bitrate);  // 1 (sync) + BS1 + BS2
        if (quanta < 8 || quanta > 25)
        {
            continue;
        }
        uint32_t seg1 = (quanta * 875U) / 1000U - 1U;
        uint32_t seg2 = quanta - 1U - seg1;
        if (seg1 >= 1 && seg1 <= 16 && seg2 >= 1 && seg2 <= 8)
        {
            *prescaler = p;
            *bs1 = seg1;
            *bs2 = seg2;
            return true;
        }
    }
    return false;
}

static uint8_t CAN_start(void)
{
    CAN_FilterTypeDef filter = {0};
    filter.FilterBank = 0;
    filter.FilterMode = CAN_FILTERMODE_IDMASK;
    filter.FilterScale = CAN_FILTERSCALE_32BIT;
    filter.FilterIdHigh = 0;
    filter.FilterIdLow = 0;
    filter.FilterMaskIdHigh = 0;      // mask 0 = accept every frame
    filter.FilterMaskIdLow = 0;
    filter.FilterFIFOAssignment = CAN_FILTER_FIFO0;
    filter.FilterActivation = ENABLE;
    filter.SlaveStartFilterBank = 14;
    if (HAL_CAN_ConfigFilter(&hcan, &filter) != HAL_OK)
    {
        return Fail(PET_ERR_CAN, "CAN filter setup failed");
    }
    if (HAL_CAN_Start(&hcan) != HAL_OK)
    {
        return Fail(PET_ERR_CAN, "CAN start failed");
    }
    return 0;
}

// (Re)configures the CAN with can_bitrate / can_mode and starts it if can_enabled.
static uint8_t CAN_apply(void)
{
    uint32_t prescaler, bs1, bs2;
    if (!CAN_timing(can_bitrate, &prescaler, &bs1, &bs2))
    {
        return Fail(PET_ERR_DATA_OUT_OF_RANGE, "CAN bit rate not possible");
    }
    if (hcan.State == HAL_CAN_STATE_LISTENING)
    {
        HAL_CAN_Stop(&hcan);
    }
    hcan.Init.Prescaler = prescaler;
    hcan.Init.Mode = can_mode;
    hcan.Init.SyncJumpWidth = CAN_SJW_1TQ;
    hcan.Init.TimeSeg1 = (bs1 - 1U) << CAN_BTR_TS1_Pos;
    hcan.Init.TimeSeg2 = (bs2 - 1U) << CAN_BTR_TS2_Pos;
    if (HAL_CAN_Init(&hcan) != HAL_OK)
    {
        return Fail(PET_ERR_CAN, "CAN init failed");
    }
    if (can_enabled)
    {
        return CAN_start();
    }
    return 0;
}

static void CAN_poll(void)
{
    if (!can_enabled)
    {
        return;
    }
    while (HAL_CAN_GetRxFifoFillLevel(&hcan, CAN_RX_FIFO0) > 0)
    {
        CAN_RxHeaderTypeDef header;
        uint8_t data[8];
        if (HAL_CAN_GetRxMessage(&hcan, CAN_RX_FIFO0, &header, data) != HAL_OK)
        {
            break;
        }
        uint8_t next = (uint8_t)((can_rx_head + 1) % CAN_RX_BUFFER_SIZE);
        if (next == can_rx_tail)
        {
            can_rx_overflow = true;
            continue;
        }
        Can_frame* frame = &can_rx_frames[can_rx_head];
        frame->extended = (header.IDE == CAN_ID_EXT);
        frame->id = frame->extended ? header.ExtId : header.StdId;
        frame->remote = (header.RTR == CAN_RTR_REMOTE);
        frame->length = (header.DLC > 8) ? 8 : (uint8_t)header.DLC;
        memcpy(frame->data, data, frame->length);
        can_rx_head = next;
    }
    if (__HAL_CAN_GET_FLAG(&hcan, CAN_FLAG_FOV0))
    {
        __HAL_CAN_CLEAR_FLAG(&hcan, CAN_FLAG_FOV0);
        can_rx_overflow = true;
    }
    if (can_rx_overflow)
    {
        can_rx_overflow = false;
        PET_Error_Push(PET_ERR_CAN_RX_OVERFLOW, "CAN receive overflow, frames lost");
    }
}

PET_HANDLER(PET_4882_CAN_BITRate)
{
    uint32_t bitrate;
    if (!Parse_uint(var_1->string, &bitrate))
    {
        return Fail(PET_ERR_ILLEGAL_PARAMETER, "Bit rate must be an integer");
    }
    uint32_t prescaler, bs1, bs2;
    if (bitrate < 10000 || bitrate > 1000000 || !CAN_timing(bitrate, &prescaler, &bs1, &bs2))
    {
        return Fail(PET_ERR_DATA_OUT_OF_RANGE, "CAN bit rate not possible");
    }
    can_bitrate = bitrate;
    return CAN_apply();
}

PET_HANDLER(PET_4882_CAN_MODE)
{
    if (Is_choice(var_1->string, "NORMal"))        can_mode = CAN_MODE_NORMAL;
    else if (Is_choice(var_1->string, "LOOPback")) can_mode = CAN_MODE_LOOPBACK;
    else if (Is_choice(var_1->string, "SILent"))   can_mode = CAN_MODE_SILENT;
    else return Fail(PET_ERR_ILLEGAL_PARAMETER, "CAN mode NORM, LOOP or SIL");
    return CAN_apply();
}

PET_HANDLER(PET_4882_CAN_ENABle)
{
    bool on;
    if (!Parse_on_off(var_1->string, &on))
    {
        return Fail(PET_ERR_ILLEGAL_PARAMETER, "ON or OFF expected");
    }
    if (on == can_enabled)
    {
        return 0;
    }
    if (on)
    {
        can_enabled = true;
        can_rx_head = can_rx_tail = 0;
        if (CAN_apply() != 0)
        {
            can_enabled = false;
            return 1;
        }
    }
    else
    {
        can_enabled = false;
        HAL_CAN_Stop(&hcan);
    }
    return 0;
}

PET_HANDLER(PET_4882_CAN_WRITe)
{
    uint32_t id;
    uint8_t data[8];
    if (!can_enabled)
    {
        return Fail(PET_ERR_SETTINGS_CONFLICT, "CAN is off, send :CAN:ENAB ON");
    }
    if (!Parse_uint(var_1->string, &id) || id > 0x1FFFFFFF)
    {
        return Fail(PET_ERR_DATA_OUT_OF_RANGE, "CAN id 0..0x1FFFFFFF");
    }
    int length = Parse_hex(var_2->string, data, sizeof(data));
    if (length < 0)
    {
        return Fail(PET_ERR_STRING_DATA, "Invalid hex data (0..8 bytes)");
    }

    CAN_TxHeaderTypeDef header = {0};
    if (id > 0x7FF)
    {
        header.IDE = CAN_ID_EXT;
        header.ExtId = id;
    }
    else
    {
        header.IDE = CAN_ID_STD;
        header.StdId = id;
    }
    header.RTR = CAN_RTR_DATA;
    header.DLC = (uint32_t)length;
    header.TransmitGlobalTime = DISABLE;

    uint32_t mailbox;
    if (HAL_CAN_AddTxMessage(&hcan, &header, data, &mailbox) != HAL_OK)
    {
        return Fail(PET_ERR_CAN_TX, "CAN no free transmit mailbox");
    }
    uint32_t start = HAL_GetTick();
    while (HAL_CAN_IsTxMessagePending(&hcan, mailbox))
    {
        if (HAL_GetTick() - start > CAN_TX_TIMEOUT_MS)
        {
            HAL_CAN_AbortTxRequest(&hcan, mailbox);
            return Fail(PET_ERR_CAN_TX, "CAN transmit timeout");
        }
    }
    uint32_t mailbox_index = (mailbox == CAN_TX_MAILBOX0) ? 0U : (mailbox == CAN_TX_MAILBOX1) ? 1U : 2U;
    if ((hcan.Instance->TSR & (CAN_TSR_TXOK0 << (8U * mailbox_index))) == 0U)
    {
        return Fail(PET_ERR_CAN_TX, "CAN frame not acknowledged");
    }
    return 0;
}

PET_HANDLER(PET_4882_CAN_READ_query)
{
    CAN_poll();
    if (can_rx_tail == can_rx_head)
    {
        Respond("NONE");
        return 0;
    }
    Can_frame* frame = &can_rx_frames[can_rx_tail];
    int length = snprintf(response, sizeof(response), "%s,0x%lX,", frame->extended ? "EXT" : "STD", (unsigned long)frame->id);
    if (frame->remote)
    {
        snprintf(response + length, sizeof(response) - length, "RTR");
    }
    else
    {
        Format_hex(frame->data, frame->length, response + length);
    }
    can_rx_tail = (uint8_t)((can_rx_tail + 1) % CAN_RX_BUFFER_SIZE);
    Respond(response);
    return 0;
}

PET_HANDLER(PET_4882_CAN_COUNt_query)
{
    CAN_poll();
    snprintf(response, sizeof(response), "%u", (unsigned)((can_rx_head + CAN_RX_BUFFER_SIZE - can_rx_tail) % CAN_RX_BUFFER_SIZE));
    Respond(response);
    return 0;
}

PET_HANDLER(PET_4882_CAN_CONFig_query)
{
    const char* mode = (can_mode == CAN_MODE_LOOPBACK) ? "LOOPBACK" : (can_mode == CAN_MODE_SILENT) ? "SILENT" : "NORMAL";
    snprintf(response, sizeof(response), "%lu,%s,%s", (unsigned long)can_bitrate, mode, can_enabled ? "ON" : "OFF");
    Respond(response);
    return 0;
}


//===========================================================================================================
// IO_1..IO_8 general purpose pins
// IO_1..IO_4 (PC0..PC3, ADC1 channels 10..13) can be input, output or analog input.
// IO_5..IO_8 (PE12..PE15) can be input or output.
//===========================================================================================================

#define IO_COUNT          8
#define ADC_REFERENCE_MV  3300U   // VDDA / VREF+ of the board
#define ADC_FULL_SCALE    4095U
#define ADC_AVERAGE       8       // conversions averaged per reading
#define ADC_TIMEOUT_MS    5

typedef enum { IO_MODE_INPUT, IO_MODE_OUTPUT, IO_MODE_ANALOG } Io_mode;

typedef struct Io_pin
{
    GPIO_TypeDef* port;
    uint16_t pin;
    bool has_adc;
    uint32_t adc_channel;
} Io_pin;

static const Io_pin io_pins[IO_COUNT] = {
    { IO_1_GPIO_Port, IO_1_Pin, true,  ADC_CHANNEL_10 },
    { IO_2_GPIO_Port, IO_2_Pin, true,  ADC_CHANNEL_11 },
    { IO_3_GPIO_Port, IO_3_Pin, true,  ADC_CHANNEL_12 },
    { IO_4_GPIO_Port, IO_4_Pin, true,  ADC_CHANNEL_13 },
    { IO_5_GPIO_Port, IO_5_Pin, false, 0 },
    { IO_6_GPIO_Port, IO_6_Pin, false, 0 },
    { IO_7_GPIO_Port, IO_7_Pin, false, 0 },
    { IO_8_GPIO_Port, IO_8_Pin, false, 0 },
};

static Io_mode io_mode[IO_COUNT];
static uint32_t io_pull[IO_COUNT];               // GPIO_NOPULL / GPIO_PULLUP / GPIO_PULLDOWN, used in input mode
static GPIO_PinState io_output_level[IO_COUNT];  // level driven in output mode

static void IO_apply(uint8_t index)
{
    const Io_pin* io = &io_pins[index];
    GPIO_InitTypeDef init = {0};
    init.Pin = io->pin;
    init.Pull = GPIO_NOPULL;
    init.Speed = GPIO_SPEED_FREQ_LOW;
    switch (io_mode[index])
    {
    case IO_MODE_OUTPUT:
        // Set the level first, so the pin does not glitch when it becomes an output
        HAL_GPIO_WritePin(io->port, io->pin, io_output_level[index]);
        init.Mode = GPIO_MODE_OUTPUT_PP;
        break;
    case IO_MODE_ANALOG:
        init.Mode = GPIO_MODE_ANALOG;
        break;
    case IO_MODE_INPUT:
    default:
        init.Mode = GPIO_MODE_INPUT;
        init.Pull = io_pull[index];
        break;
    }
    HAL_GPIO_Init(io->port, &init);
}

static void IO_set_defaults(void)
{
    // Same as the CubeMX configuration: IO_1..IO_4 analog, IO_5..IO_8 floating inputs
    for (uint8_t i = 0; i < IO_COUNT; i++)
    {
        io_mode[i] = io_pins[i].has_adc ? IO_MODE_ANALOG : IO_MODE_INPUT;
        io_pull[i] = GPIO_NOPULL;
        io_output_level[i] = GPIO_PIN_RESET;
        IO_apply(i);
    }
}

// "1".."8" -> 0..7
static bool IO_parse_number(const char* text, uint8_t* index)
{
    uint32_t number;
    if (!Parse_uint(text, &number) || number < 1 || number > IO_COUNT)
    {
        return false;
    }
    *index = (uint8_t)(number - 1);
    return true;
}

static uint8_t IO_fail(int16_t number, uint8_t index, const char* text)
{
    snprintf(response, sizeof(response), "IO_%u %s", index + 1, text);
    return Fail(number, response);
}

static bool ADC_read(uint32_t channel, uint16_t* value)
{
    ADC_ChannelConfTypeDef config = {0};
    config.Channel = channel;
    config.Rank = ADC_REGULAR_RANK_1;
    config.SamplingTime = ADC_SAMPLETIME_239CYCLES_5;   // long sampling time: tolerates high source impedance
    if (HAL_ADC_ConfigChannel(&hadc1, &config) != HAL_OK)
    {
        return false;
    }
    uint32_t sum = 0;
    for (uint8_t i = 0; i < ADC_AVERAGE; i++)
    {
        if ((HAL_ADC_Start(&hadc1) != HAL_OK) || (HAL_ADC_PollForConversion(&hadc1, ADC_TIMEOUT_MS) != HAL_OK))
        {
            HAL_ADC_Stop(&hadc1);
            return false;
        }
        sum += HAL_ADC_GetValue(&hadc1);
    }
    HAL_ADC_Stop(&hadc1);
    *value = (uint16_t)((sum + ADC_AVERAGE / 2) / ADC_AVERAGE);
    return true;
}

// Checks the pin number and that the pin is in analog mode, then reads it
static uint8_t IO_read_analog(const char* text, uint16_t* value)
{
    uint8_t index;
    if (!IO_parse_number(text, &index))
    {
        return Fail(PET_ERR_DATA_OUT_OF_RANGE, "IO number 1..8");
    }
    if (!io_pins[index].has_adc)
    {
        return IO_fail(PET_ERR_ILLEGAL_PARAMETER, index, "has no analog input");
    }
    if (io_mode[index] != IO_MODE_ANALOG)
    {
        return IO_fail(PET_ERR_SETTINGS_CONFLICT, index, "is not in ANALog mode");
    }
    if (!ADC_read(io_pins[index].adc_channel, value))
    {
        return Fail(PET_ERR_ADC, "ADC conversion failed");
    }
    return 0;
}

PET_HANDLER(PET_4882_IO_MODE)
{
    uint8_t index;
    Io_mode mode;
    if (!IO_parse_number(var_1->string, &index))
    {
        return Fail(PET_ERR_DATA_OUT_OF_RANGE, "IO number 1..8");
    }
    if (Is_choice(var_2->string, "INPut"))        mode = IO_MODE_INPUT;
    else if (Is_choice(var_2->string, "OUTPut"))  mode = IO_MODE_OUTPUT;
    else if (Is_choice(var_2->string, "ANALog"))  mode = IO_MODE_ANALOG;
    else return Fail(PET_ERR_ILLEGAL_PARAMETER, "Mode INP, OUTP or ANAL");
    if ((mode == IO_MODE_ANALOG) && !io_pins[index].has_adc)
    {
        return Fail(PET_ERR_ILLEGAL_PARAMETER, "Analog only on IO_1..IO_4");
    }
    io_mode[index] = mode;
    IO_apply(index);
    return 0;
}

PET_HANDLER(PET_4882_IO_MODE_query)
{
    uint8_t index;
    if (!IO_parse_number(var_1->string, &index))
    {
        return Fail(PET_ERR_DATA_OUT_OF_RANGE, "IO number 1..8");
    }
    Respond((io_mode[index] == IO_MODE_OUTPUT) ? "OUTPUT" : (io_mode[index] == IO_MODE_ANALOG) ? "ANALOG" : "INPUT");
    return 0;
}

PET_HANDLER(PET_4882_IO_PULL)
{
    uint8_t index;
    if (!IO_parse_number(var_1->string, &index))
    {
        return Fail(PET_ERR_DATA_OUT_OF_RANGE, "IO number 1..8");
    }
    if (Is_choice(var_2->string, "NONE"))      io_pull[index] = GPIO_NOPULL;
    else if (Is_choice(var_2->string, "UP"))   io_pull[index] = GPIO_PULLUP;
    else if (Is_choice(var_2->string, "DOWN")) io_pull[index] = GPIO_PULLDOWN;
    else return Fail(PET_ERR_ILLEGAL_PARAMETER, "Pull NONE, UP or DOWN");
    if (io_mode[index] == IO_MODE_INPUT)
    {
        IO_apply(index);   // in the other modes the setting is kept for later
    }
    return 0;
}

PET_HANDLER(PET_4882_IO_WRITe)
{
    uint8_t index;
    bool high;
    if (!IO_parse_number(var_1->string, &index))
    {
        return Fail(PET_ERR_DATA_OUT_OF_RANGE, "IO number 1..8");
    }
    if (Is_choice(var_2->string, "HIGH"))     high = true;
    else if (Is_choice(var_2->string, "LOW")) high = false;
    else if (!Parse_on_off(var_2->string, &high))
    {
        return Fail(PET_ERR_ILLEGAL_PARAMETER, "Level 0, 1, LOW or HIGH");
    }
    if (io_mode[index] != IO_MODE_OUTPUT)
    {
        return IO_fail(PET_ERR_SETTINGS_CONFLICT, index, "is not an OUTPut");
    }
    io_output_level[index] = high ? GPIO_PIN_SET : GPIO_PIN_RESET;
    HAL_GPIO_WritePin(io_pins[index].port, io_pins[index].pin, io_output_level[index]);
    return 0;
}

PET_HANDLER(PET_4882_IO_READ_query)
{
    uint8_t index;
    if (!IO_parse_number(var_1->string, &index))
    {
        return Fail(PET_ERR_DATA_OUT_OF_RANGE, "IO number 1..8");
    }
    if (io_mode[index] == IO_MODE_ANALOG)
    {
        return IO_fail(PET_ERR_SETTINGS_CONFLICT, index, "is analog, use :IO:ANAL?");
    }
    // The input data register holds the real pin level, in output mode too
    Respond((HAL_GPIO_ReadPin(io_pins[index].port, io_pins[index].pin) == GPIO_PIN_SET) ? "1" : "0");
    return 0;
}

PET_HANDLER(PET_4882_IO_ANALog_query)
{
    uint16_t value;
    if (IO_read_analog(var_1->string, &value) != 0)
    {
        return 1;
    }
    snprintf(response, sizeof(response), "%u", value);
    Respond(response);
    return 0;
}

PET_HANDLER(PET_4882_IO_VOLTage_query)
{
    uint16_t value;
    if (IO_read_analog(var_1->string, &value) != 0)
    {
        return 1;
    }
    uint32_t millivolts = ((uint32_t)value * ADC_REFERENCE_MV + ADC_FULL_SCALE / 2) / ADC_FULL_SCALE;
    snprintf(response, sizeof(response), "%lu.%03lu", (unsigned long)(millivolts / 1000U), (unsigned long)(millivolts % 1000U));
    Respond(response);
    return 0;
}


//===========================================================================================================
// BUTTON1..BUTTON5 (PD9, PD10, PD11, PD15, PE8): digital inputs, read as the raw pin level
//===========================================================================================================

#define BUTTON_COUNT 5

static const Io_pin buttons[BUTTON_COUNT] = {
    { BUTTON1_GPIO_Port, BUTTON1_Pin, false, 0 },
    { BUTTON2_GPIO_Port, BUTTON2_Pin, false, 0 },
    { BUTTON3_GPIO_Port, BUTTON3_Pin, false, 0 },
    { BUTTON4_GPIO_Port, BUTTON4_Pin, false, 0 },
    { BUTTON5_GPIO_Port, BUTTON5_Pin, false, 0 },
};

static char Button_level(uint8_t index)
{
    return (HAL_GPIO_ReadPin(buttons[index].port, buttons[index].pin) == GPIO_PIN_SET) ? '1' : '0';
}

PET_HANDLER(PET_4882_BUTTon_READ_query)
{
    uint32_t number;
    if (!Parse_uint(var_1->string, &number) || number < 1 || number > BUTTON_COUNT)
    {
        return Fail(PET_ERR_DATA_OUT_OF_RANGE, "Button number 1..5");
    }
    char text[2] = { Button_level((uint8_t)(number - 1)), '\0' };
    Respond(text);
    return 0;
}

PET_HANDLER(PET_4882_BUTTon_ALL_query)
{
    // "b1,b2,b3,b4,b5"
    char* out = response;
    for (uint8_t i = 0; i < BUTTON_COUNT; i++)
    {
        if (i > 0)
        {
            *out++ = ',';
        }
        *out++ = Button_level(i);
    }
    *out = '\0';
    Respond(response);
    return 0;
}


//===========================================================================================================
// RTC (clock: HSE / 128 = 125 kHz)
// The date is kept in backup registers, because the F1 RTC hardware only counts seconds. Once a time or
// date has been set, MX_RTC_Init() calls PET_SCPI_Commands_RTC_Restore() and keeps the running clock
// over a reset instead of starting again at 2000-01-01 00:00:00.
// The alarm is done in software: PET_SCPI_Commands_Poll() compares the time of day with it.
//===========================================================================================================

#define RTC_BKP_MAGIC        0x32F2U          // in RTC_BKP_DR1: time and date were set by a command
#define RTC_POLL_PERIOD_MS   200U
#define SECONDS_PER_DAY      86400U

static bool rtc_alarm_enabled;
static bool rtc_alarm_triggered;
static uint32_t rtc_alarm_seconds;            // time of day of the alarm, 0..86399
static uint32_t rtc_last_seconds;             // time of day seen by the last poll
static bool rtc_last_seconds_valid;
static uint32_t rtc_poll_tick;

static void RTC_save_date(void)
{
    if (HAL_RTCEx_BKUPRead(&hrtc, RTC_BKP_DR1) == RTC_BKP_MAGIC)
    {
        HAL_RTCEx_BKUPWrite(&hrtc, RTC_BKP_DR2, hrtc.DateToUpdate.Year);
        HAL_RTCEx_BKUPWrite(&hrtc, RTC_BKP_DR3, hrtc.DateToUpdate.Month);
        HAL_RTCEx_BKUPWrite(&hrtc, RTC_BKP_DR4, hrtc.DateToUpdate.Date);
    }
}

static void RTC_mark_set(void)
{
    HAL_RTCEx_BKUPWrite(&hrtc, RTC_BKP_DR1, RTC_BKP_MAGIC);
    RTC_save_date();
    rtc_last_seconds_valid = false;   // the clock jumped: do not fire the alarm for the skipped time
}

bool PET_SCPI_Commands_RTC_Restore(void)
{
    if (HAL_RTCEx_BKUPRead(&hrtc, RTC_BKP_DR1) != RTC_BKP_MAGIC)
    {
        return false;
    }
    // Restore the date directly: HAL_RTC_SetDate() would drop the days counted while we were in reset.
    hrtc.DateToUpdate.Year = (uint8_t)HAL_RTCEx_BKUPRead(&hrtc, RTC_BKP_DR2);
    hrtc.DateToUpdate.Month = (uint8_t)HAL_RTCEx_BKUPRead(&hrtc, RTC_BKP_DR3);
    hrtc.DateToUpdate.Date = (uint8_t)HAL_RTCEx_BKUPRead(&hrtc, RTC_BKP_DR4);
    return true;
}

// Reads time and date (GetTime first: it moves whole days from the counter into the date)
static bool RTC_read(RTC_TimeTypeDef* time, RTC_DateTypeDef* date)
{
    if (HAL_RTC_GetTime(&hrtc, time, RTC_FORMAT_BIN) != HAL_OK)
    {
        return false;
    }
    HAL_RTC_GetDate(&hrtc, date, RTC_FORMAT_BIN);
    RTC_save_date();
    return true;
}

static uint8_t Days_in_month(uint32_t year, uint32_t month)
{
    static const uint8_t days[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (month == 2 && (year % 4 == 0) && ((year % 100 != 0) || (year % 400 == 0)))
    {
        return 29;
    }
    return days[month - 1];
}

// h,m,s parameters -> seconds of the day
static bool RTC_parse_time(union data_union* h, union data_union* m, union data_union* s, uint32_t* seconds)
{
    uint32_t hours, minutes, secs;
    if (!Parse_uint(h->string, &hours) || !Parse_uint(m->string, &minutes) || !Parse_uint(s->string, &secs) ||
        hours > 23 || minutes > 59 || secs > 59)
    {
        return false;
    }
    *seconds = hours * 3600U + minutes * 60U + secs;
    return true;
}

static void Format_time_of_day(uint32_t seconds, char* out)
{
    sprintf(out, "%02lu:%02lu:%02lu", (unsigned long)(seconds / 3600U), (unsigned long)((seconds / 60U) % 60U),
            (unsigned long)(seconds % 60U));
}

static uint8_t RTC_fail_read(void)
{
    return Fail(PET_ERR_RTC, "RTC read failed");
}

PET_HANDLER(PET_4882_RTC_TIME)
{
    uint32_t seconds;
    if (!RTC_parse_time(var_1, var_2, var_3, &seconds))
    {
        return Fail(PET_ERR_DATA_OUT_OF_RANGE, "Time 0..23,0..59,0..59");
    }
    RTC_TimeTypeDef time = {0};
    RTC_DateTypeDef date;
    RTC_read(&time, &date);   // take over any day rollover before the counter is rewritten
    time.Hours = (uint8_t)(seconds / 3600U);
    time.Minutes = (uint8_t)((seconds / 60U) % 60U);
    time.Seconds = (uint8_t)(seconds % 60U);
    if (HAL_RTC_SetTime(&hrtc, &time, RTC_FORMAT_BIN) != HAL_OK)
    {
        return Fail(PET_ERR_RTC, "RTC set time failed");
    }
    RTC_mark_set();
    return 0;
}

PET_HANDLER(PET_4882_RTC_TIME_query)
{
    RTC_TimeTypeDef time;
    RTC_DateTypeDef date;
    if (!RTC_read(&time, &date))
    {
        return RTC_fail_read();
    }
    Format_time_of_day(time.Hours * 3600U + time.Minutes * 60U + time.Seconds, response);
    Respond(response);
    return 0;
}

PET_HANDLER(PET_4882_RTC_DATE)
{
    uint32_t year, month, day;
    if (!Parse_uint(var_1->string, &year) || !Parse_uint(var_2->string, &month) || !Parse_uint(var_3->string, &day))
    {
        return Fail(PET_ERR_ILLEGAL_PARAMETER, "Date must be integers");
    }
    if (year < 100)
    {
        year += 2000;
    }
    if (year < 2000 || year > 2099 || month < 1 || month > 12 || day < 1 || day > Days_in_month(year, month))
    {
        return Fail(PET_ERR_DATA_OUT_OF_RANGE, "Date 2000..2099,1..12,1..31");
    }
    RTC_TimeTypeDef time;
    RTC_DateTypeDef date = {0};
    RTC_read(&time, &date);   // take over any day rollover first
    date.Year = (uint8_t)(year - 2000);
    date.Month = (uint8_t)month;
    date.Date = (uint8_t)day;
    if (HAL_RTC_SetDate(&hrtc, &date, RTC_FORMAT_BIN) != HAL_OK)
    {
        return Fail(PET_ERR_RTC, "RTC set date failed");
    }
    RTC_mark_set();
    return 0;
}

PET_HANDLER(PET_4882_RTC_DATE_query)
{
    RTC_TimeTypeDef time;
    RTC_DateTypeDef date;
    if (!RTC_read(&time, &date))
    {
        return RTC_fail_read();
    }
    snprintf(response, sizeof(response), "%04u-%02u-%02u", 2000U + date.Year, date.Month, date.Date);
    Respond(response);
    return 0;
}

PET_HANDLER(PET_4882_RTC_NOW_query)
{
    RTC_TimeTypeDef time;
    RTC_DateTypeDef date;
    if (!RTC_read(&time, &date))
    {
        return RTC_fail_read();
    }
    snprintf(response, sizeof(response), "%04u-%02u-%02u %02u:%02u:%02u", 2000U + date.Year, date.Month, date.Date,
             time.Hours, time.Minutes, time.Seconds);
    Respond(response);
    return 0;
}

PET_HANDLER(PET_4882_RTC_CALibration)
{
    uint32_t value;
    if (!Parse_uint(var_1->string, &value) || value > 127)
    {
        return Fail(PET_ERR_DATA_OUT_OF_RANGE, "Calibration 0..127");
    }
    if (HAL_RTCEx_SetSmoothCalib(&hrtc, 0, 0, value) != HAL_OK)
    {
        return Fail(PET_ERR_RTC, "RTC calibration failed");
    }
    return 0;
}

PET_HANDLER(PET_4882_RTC_CALibration_query)
{
    snprintf(response, sizeof(response), "%lu", (unsigned long)(BKP->RTCCR & BKP_RTCCR_CAL));
    Respond(response);
    return 0;
}

PET_HANDLER(PET_4882_RTC_ALARm_TIME)
{
    uint32_t seconds;
    if (!RTC_parse_time(var_1, var_2, var_3, &seconds))
    {
        return Fail(PET_ERR_DATA_OUT_OF_RANGE, "Time 0..23,0..59,0..59");
    }
    rtc_alarm_seconds = seconds;
    return 0;
}

PET_HANDLER(PET_4882_RTC_ALARm_TIME_query)
{
    Format_time_of_day(rtc_alarm_seconds, response);
    Respond(response);
    return 0;
}

PET_HANDLER(PET_4882_RTC_ALARm_ENABle)
{
    bool on;
    if (!Parse_on_off(var_1->string, &on))
    {
        return Fail(PET_ERR_ILLEGAL_PARAMETER, "ON or OFF expected");
    }
    rtc_alarm_enabled = on;
    rtc_alarm_triggered = false;
    rtc_last_seconds_valid = false;   // start watching from now
    return 0;
}

PET_HANDLER(PET_4882_RTC_ALARm_ENABle_query)
{
    Respond(rtc_alarm_enabled ? "ON" : "OFF");
    return 0;
}

PET_HANDLER(PET_4882_RTC_ALARm_TRIGgered_query)
{
    Respond(rtc_alarm_triggered ? "1" : "0");
    rtc_alarm_triggered = false;
    return 0;
}

static void RTC_poll(void)
{
    if (HAL_GetTick() - rtc_poll_tick < RTC_POLL_PERIOD_MS)
    {
        return;
    }
    rtc_poll_tick = HAL_GetTick();

    RTC_TimeTypeDef time;
    RTC_DateTypeDef date;
    if (!RTC_read(&time, &date))   // also keeps the date in the backup registers up to date
    {
        return;
    }
    uint32_t now = time.Hours * 3600U + time.Minutes * 60U + time.Seconds;
    if (rtc_alarm_enabled && rtc_last_seconds_valid && (now != rtc_last_seconds))
    {
        // Did the time of day pass the alarm since the last poll? (also across midnight)
        bool passed = (now > rtc_last_seconds)
                    ? (rtc_alarm_seconds > rtc_last_seconds && rtc_alarm_seconds <= now)
                    : (rtc_alarm_seconds > rtc_last_seconds || rtc_alarm_seconds <= now);
        if (passed)
        {
            rtc_alarm_triggered = true;
        }
    }
    rtc_last_seconds = now;
    rtc_last_seconds_valid = true;
}

// Time source of the error queue: every error gets the RTC date and time
static void RTC_error_timestamp(PET_Error_timestamp* timestamp)
{
    RTC_TimeTypeDef time;
    RTC_DateTypeDef date;
    if (RTC_read(&time, &date))
    {
        timestamp->year = (uint16_t)(2000U + date.Year);
        timestamp->month = date.Month;
        timestamp->day = date.Date;
        timestamp->hours = time.Hours;
        timestamp->minutes = time.Minutes;
        timestamp->seconds = time.Seconds;
    }
}

static void RTC_set_defaults(void)
{
    // Time, date and calibration are kept; only the alarm is switched off
    rtc_alarm_enabled = false;
    rtc_alarm_triggered = false;
    rtc_alarm_seconds = 0;
    rtc_last_seconds_valid = false;
}


//===========================================================================================================
// Start-up, defaults and polling
//===========================================================================================================

static void Interfaces_set_defaults(void)
{
    i2c_role = ROLE_MASTER;
    i2c_slave_address = DEFAULT_I2C_SLAVE_ADDRESS;
    i2c_reply[0] = 0xFF;
    i2c_reply_length = 1;
    Ring_clear(&i2c_slave_rx);
    I2C_apply(DEFAULT_I2C_FREQUENCY);

    spi_role = ROLE_MASTER;
    spi_reply[0] = 0xFF;
    spi_reply_length = 1;
    Ring_clear(&spi_slave_rx);

    hspi1.Init.BaudRatePrescaler = DEFAULT_SPI_PRESCALER;
    hspi1.Init.CLKPolarity = SPI_POLARITY_LOW;
    hspi1.Init.CLKPhase = SPI_PHASE_1EDGE;
    hspi1.Init.FirstBit = SPI_FIRSTBIT_MSB;
    SPI_apply();
    SPI_cs_set_defaults();   // all chip selects active low and deselected

    RS485_set_transmit(false);
    Uart_apply(&usart1_port, DEFAULT_UART_BAUD, UART_PARITY_NONE, UART_STOPBITS_1);
    Uart_apply(&rs485_port, DEFAULT_UART_BAUD, UART_PARITY_NONE, UART_STOPBITS_1);
    usart1_port.tail = usart1_port.head;
    rs485_port.tail = rs485_port.head;

    if (can_enabled)
    {
        can_enabled = false;
        HAL_CAN_Stop(&hcan);
    }
    IO_set_defaults();
    RTC_set_defaults();

    can_bitrate = DEFAULT_CAN_BITRATE;
    can_mode = CAN_MODE_NORMAL;
    can_rx_head = can_rx_tail = 0;
    CAN_apply();
}

void PET_SCPI_Commands_Init(void)
{
    PET_Error_Set_timestamp_source(RTC_error_timestamp);
    if (HAL_ADCEx_Calibration_Start(&hadc1) != HAL_OK)
    {
        PET_Error_Push(PET_ERR_ADC, "ADC calibration failed");
    }
    Interfaces_set_defaults();
    command_rx_head = command_rx_tail = 0;
    HAL_UART_Receive_IT(&huart3, &command_rx_byte, 1);
}

void PET_SCPI_Commands_Poll(void)
{
    if (command_rx_overflow)
    {
        command_rx_overflow = false;
        PET_Error_Push(PET_ERR_INPUT_BUFFER_OVERRUN, "SCPI port receive overflow");
    }
    Uart_poll(&usart1_port);
    Uart_poll(&rs485_port);
    CAN_poll();
    RTC_poll();
    I2C_slave_poll();
    SPI_slave_poll();
}
