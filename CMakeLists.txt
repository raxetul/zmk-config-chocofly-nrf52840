if(CONFIG_CHOCOFLY_OS_DETECT)
  target_sources(app PRIVATE src/os_detect.c)
  # Read each EP0 SETUP packet without patching the Zephyr USB stack.
  zephyr_ld_options(-Wl,--wrap=usb_dc_ep_read)
endif()

if(CONFIG_CHOCOFLY_HFXO_ALWAYS_ON)
  target_sources(app PRIVATE src/hfxo_on.c)
endif()
