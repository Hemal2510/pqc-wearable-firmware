#ifndef BLE_MANAGER_H
#define BLE_MANAGER_H

#include <stdint.h>

int  ble_manager_init(void);
void ble_manager_notify_status(const char *status);
int  ble_manager_send_data(const uint8_t *data,
                           uint16_t       len);

#endif