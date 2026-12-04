/*
 * sensor: the analog sensor, behind one function.
 * Today sensor_sim.c simulates it. A real ADC driver can replace that file later without
 * changing any caller.
 */
#pragma once

#include <stdint.h>

// Largest value of a 12-bit ADC.
#define SENSOR_ADC_MAX 4095u

// Simulated analog sensor: returns a random 12-bit "ADC" value.
uint16_t sensor_read_adc(void);
