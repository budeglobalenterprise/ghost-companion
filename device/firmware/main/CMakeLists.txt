idf_component_register(SRCS "main.cpp" "face.cpp" "menu.cpp" "link.cpp" "cloud.cpp" "talk.cpp"
                       EMBED_TXTFILES "anedya_ca.pem"
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES esp_lcd esp_partition esp_timer esp_psram nvs_flash
                         esp_wifi esp_event esp_netif esp_http_client mbedtls json mqtt)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-missing-field-initializers)

# Flash the voice pack when present; otherwise skip the voice partition so firmware builds cleanly without voices.
set(PACK "${CMAKE_CURRENT_LIST_DIR}/../../voices/pack.bin")
if(EXISTS "${PACK}")
    esptool_py_flash_to_partition(flash "voice" "${PACK}")
else()
    message(WARNING "voices/pack.bin is missing. Skipping the voice partition flash; the box will boot without recorded voices.")
endif()
