#ifndef PROVISION_NETWORKS_H
#define PROVISION_NETWORKS_H

#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#define PROVISION_NETWORK_JSON_CAPACITY 512

// Refresh the ESP32 scan cache when requested and serialize secured SSIDs as a JSON array.
int provision_networks_json(char *out, size_t out_len, bool refresh);
esp_err_t provision_networks_start_scan(void);

#endif
