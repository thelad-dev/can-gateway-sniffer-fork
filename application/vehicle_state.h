#ifndef VEHICLE_STATE_H
#define VEHICLE_STATE_H

#include <stdint.h>

typedef struct {
        float engine_load;
        uint8_t coolant_temp;
        uint8_t air_temp;
        uint8_t oil_temp;
        uint32_t rpm;
        uint8_t speed;
        float throttle;
        uint32_t time;
        float fuel;
        uint32_t fuel_rate;
        float battery_flt;
        uint32_t odometer;
} vehicle_state_t;

extern vehicle_state_t g_vehicle_state;

#endif /* VEHICLE_STATE_H */
