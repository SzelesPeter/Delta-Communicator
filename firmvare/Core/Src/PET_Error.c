#include "PET_Error.h"
#include "main.h"
#include <string.h>

static PET_Error_entry error_queue[PET_ERROR_QUEUE_SIZE];
static uint8_t error_read_index;
static uint8_t error_count;
static PET_Error_timestamp_source timestamp_source;

static void Error_LED_update(void)
{
    HAL_GPIO_WritePin(LED3_GPIO_Port, LED3_Pin, (error_count > 0) ? PET_LED_ON_LEVEL : PET_LED_OFF_LEVEL);
}

static void Error_entry_set(PET_Error_entry* entry, int16_t number, const char* description)
{
    entry->number = number;
    strncpy(entry->description, description, PET_ERROR_DESCRIPTION_SIZE - 1);
    entry->description[PET_ERROR_DESCRIPTION_SIZE - 1] = '\0';
    memset(&entry->timestamp, 0, sizeof(entry->timestamp));
    if (timestamp_source != 0)
    {
        timestamp_source(&entry->timestamp);
    }
}

void PET_Error_Set_timestamp_source(PET_Error_timestamp_source source)
{
    timestamp_source = source;
}

void PET_Error_Init(void)
{
    PET_Error_Clear();
}

void PET_Error_Push(int16_t number, const char* description)
{
    if (error_count < PET_ERROR_QUEUE_SIZE)
    {
        uint8_t write_index = (error_read_index + error_count) % PET_ERROR_QUEUE_SIZE;
        Error_entry_set(&error_queue[write_index], number, description);
        error_count++;
    }
    else
    {
        // SCPI rule: when the queue is full, the newest entry is replaced by "Queue overflow".
        uint8_t last_index = (error_read_index + PET_ERROR_QUEUE_SIZE - 1) % PET_ERROR_QUEUE_SIZE;
        Error_entry_set(&error_queue[last_index], PET_ERR_QUEUE_OVERFLOW, "Queue overflow");
    }
    Error_LED_update();
}

bool PET_Error_Pop(PET_Error_entry* entry)
{
    if (error_count == 0)
    {
        Error_entry_set(entry, PET_ERR_NONE, "No error");
        memset(&entry->timestamp, 0, sizeof(entry->timestamp));   // "No error" has no time
        return false;
    }
    *entry = error_queue[error_read_index];
    error_read_index = (error_read_index + 1) % PET_ERROR_QUEUE_SIZE;
    error_count--;
    Error_LED_update();
    return true;
}

uint8_t PET_Error_Count(void)
{
    return error_count;
}

void PET_Error_Clear(void)
{
    error_read_index = 0;
    error_count = 0;
    Error_LED_update();
}
