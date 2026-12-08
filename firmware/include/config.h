// ===================================================================================
// User Configurations for CH552E USB MacroPad Mini
// ===================================================================================

#pragma once

// Pin definitions
#define PIN_NEO             P34         // pin connected to NeoPixel
#define PIN_KEY1            P11         // pin connected to key 1
#define PIN_KEY2            P17         // pin connected to key 2
#define PIN_KEY3            P16         // pin connected to key 3
#define PIN_ENC_SW          P33         // pin connected to knob switch
#define PIN_ENC_A           P31         // pin connected to knob outA
#define PIN_ENC_B           P30         // pin connected to knob outB

// NeoPixel configuration
#define NEO_GRB                         // type of pixel: NEO_GRB or NEO_RGB
#define NEO_MIN             0
#define NEO_GLOW            8
#define NEO_MAX             127

// USB device descriptor
#define USB_VENDOR_ID       0x046D      // VID: Logitech, so Android maps 0xB1 to MEDIA_PAUSE
#define USB_PRODUCT_ID      0xC532      // PID
#define USB_DEVICE_VERSION  0x0101      // v1.01 (BCD); bumped so Windows rereads the MS OS 2.0 descriptors

// USB configuration descriptor
#define USB_MAX_POWER_mA    50          // max power in mA

// USB descriptor strings
#define MANUFACTURER_STR    'M','e','d','i','a','P','a','d'
#define PRODUCT_STR         'M','e','d','i','a',' ','K','e','y','s'
#define SERIAL_STR          'C','H','5','5','2','x','H','I','D'
#define INTERFACE_STR       'H','I','D','-','K','e','y','b','o','a','r','d'
