// Build-time options for the OV02C10 driver (DeskOS). In Espressif's esp_cam_sensor these
// would come from Kconfig; this sensor is not in that component, so they are fixed here.
#pragma once

#include "sdkconfig.h"

#define OV02C10_GAIN_LIMIT 66016
#define OV02C10_HMIRROR 0
#define OV02C10_VFLIP 0

#define CONFIG_CAMERA_OV02C10 1
#define CONFIG_CAMERA_OV02C10_AUTO_DETECT_MIPI_INTERFACE_SENSOR 1
#define CONFIG_CAMERA_OV02C10_ABSOLUTE_GAIN_LIMIT OV02C10_GAIN_LIMIT

// 1288x728, one data lane: the mode the board vendor's demo validated, and the smallest buffers.
#define CONFIG_CAMERA_OV02C10_MIPI_RAW10_1288X728_30FPS 1
#define CONFIG_CAMERA_OV02C10_MIPI_IF_FORMAT_INDEX_DEFAULT 0
