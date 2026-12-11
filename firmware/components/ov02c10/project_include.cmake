# Auto-exposure / white-balance tuning for the OV02C10, picked up by Espressif's esp_ipa.
# esp_ipa's generator splits its file list on spaces, and this project lives under
# "/Volumes/USB Stick", so the file is handed over from a copy at a path without spaces.
set(_ov02c10_ipa_dir "/tmp/deskos-ipa")
file(MAKE_DIRECTORY "${_ov02c10_ipa_dir}")
configure_file("${COMPONENT_PATH}/ov02c10_default_p4_eco5.json" "${_ov02c10_ipa_dir}/ov02c10.json" COPYONLY)
idf_build_set_property(ESP_IPA_JSON_CONFIG_FILE_PATH "${_ov02c10_ipa_dir}/ov02c10.json" APPEND)
