# OV02C10 camera sensor driver for Espressif's esp_cam_sensor framework.
# WHOLE_ARCHIVE keeps the driver's auto-detect table entry, which nothing references by name.
idf_component_register(SRCS "ov02c10.c"
                       INCLUDE_DIRS "."
                       REQUIRES esp_driver_gpio
                       WHOLE_ARCHIVE)
