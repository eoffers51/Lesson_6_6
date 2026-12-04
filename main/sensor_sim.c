/*
 * sensor_sim: simulated analog sensor, uniform random values 0..SENSOR_ADC_MAX.
 */
#include "sensor.h"

#include "esp_random.h"

uint16_t sensor_read_adc(void)
{
    // 2^32 is a multiple of 4096, so % gives every value 0..4095 the same chance.
    // With Wi-Fi/BT off esp_random() is only pseudo-random, which is fine for a simulation.
    return (uint16_t)(esp_random() % (SENSOR_ADC_MAX + 1u));
}
