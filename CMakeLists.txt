# Runtime PAW3222 settings (CPI / force-awake) exposed through
# zmk-feature-custom-settings, shown in DYA Studio's Trackball page.
if(CONFIG_ZMK_PAW3222_CUSTOM_SETTINGS)
    target_sources(app PRIVATE src/paw3222_settings.c)
endif()
