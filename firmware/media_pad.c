// ===================================================================================
// Media pad firmware for the 3-key + 1-knob CH552 macro pad
// Based on wagiminator's MacroPad Mini / biemster 3keys_1knob / MisterRager's
// consumer-key branch (CC BY-SA 3.0).
//
// Inputs: KEY1, KEY2, KEY3 (short and long press), knob push, knob turn right/left.
// What each input does is set per profile (two profiles) in a settings block kept
// in data flash, and can be read and changed over WebUSB (settings page, see
// ../docs/). Default, both profiles the same:
//
//   KEY1 Play, KEY2 Pause, KEY3 Next / long: Previous, knob push Mute,
//   knob turn volume
//
// The second profile is for other uses; it starts as a copy.
//
// Host detection: each system sets up USB devices in its own way, so the pad can tell
// from the setup requests which one it is plugged into (see host_setup()). The
// play/pause actions are then sent the way that system understands them:
//   Android: "Play/Pause toggle" sends Play or Pause from the remembered state (the
//            plain toggle 0xCD does not reach Android with this USB ID).
//   Linux:   Pause sends the toggle 0xCD (Linux sees 0xB1 as the Pause/Break key).
//   Apple:   Stop sends Pause (iPadOS ignores Stop 0xB7).
//   Windows, not detected: sent as chosen.
// All keys blink twice in the system's colour once it is known: Android green, Apple
// white, Windows blue, Linux yellow. The "System" setting can set it by hand or turn
// this off.
//
// A key with no long-press action fires on press (instant). A key with one fires
// its short action on release, or the long action once held long enough.
//
// Holding the knob switches profile when turned on in the settings (off by
// default). The LEDs blink 1x / 2x.
// LEDs: KEY1 glows while "playing", KEY2 while "paused" (guessed from own presses;
// the tablet does not report it). Pressed keys flash.
//
// Bootloader: hold KEY1 while plugging in, hold KEY1 + KEY3 for 5 s, or from the
// settings page.
//
// Debug build (make debug, defines DEBUG_LOG): logs the first 64 USB control
// requests and bus events after power-up, to see how each host sets the pad up.
// Read it on the settings page (GET_LOG), or hold KEY2 + KEY3 for 3 s and the pad
// types it as hex into whatever has keyboard focus (works without WebUSB, e.g. on
// iPadOS). Format: see "USB request log" in ../README.md.
//
// USB: ID 046D:C532 (Logitech) so Android uses its key layout, where 0xB1 is
// MEDIA_PAUSE. Interfaces 0..2 are empty vendor interfaces (Linux hid-logitech-dj
// rejects plain HID interfaces 0..2 of this ID); interface 0 also takes the
// WebUSB settings requests. The HID keyboard is interface 3.
// ===================================================================================

#include <config.h>
#include <system.h>
#include <delay.h>
#include <neo.h>
#include <usb_conkbd.h>
#include <usb_handler.h>
#include <usb_descr.h>

#define CON_MEDIA_PLAYPAUSE 0xCD

void USB_interrupt(void);
void USB_ISR(void) __interrupt(INT_NO_USB) {
  USB_interrupt();
}

// ===================================================================================
// Millisecond clock: timer 0 (Fsys/12) interrupts every 1 ms
// ===================================================================================
#define T0_RELOAD  (65536 - FREQ_SYS / 12 / 1000)
static volatile uint16_t ms_count;

void TMR0_ISR(void) __interrupt(INT_NO_TMR0) {
  TL0 = (uint8_t)(T0_RELOAD & 0xFF);
  TH0 = (uint8_t)(T0_RELOAD >> 8);
  ms_count++;
}

static void ms_init(void) {
  TMOD = (TMOD & 0xF0) | bT0_M0;   // timer 0, 16-bit mode
  TL0  = (uint8_t)(T0_RELOAD & 0xFF);
  TH0  = (uint8_t)(T0_RELOAD >> 8);
  ET0  = 1;
  TR0  = 1;
}

static uint16_t millis(void) {
  uint16_t v;
  ET0 = 0; v = ms_count; ET0 = 1;
  return v;
}

#define FW_VERSION       9
#define PROTO_VERSION    1

#define TICK_MS          5        // knob is polled every 1 ms within a tick
#define DEBOUNCE_MS      30
#define BOOT_HOLD_MS     5000

// ===================================================================================
// Actions
// ===================================================================================
enum {
  ACT_NONE = 0,
  ACT_PLAY,          // 0xB0, sets "playing"
  ACT_PAUSE,         // 0xB1, clears "playing"
  ACT_TOGGLE,        // Play or Pause depending on "playing"
  ACT_PLAYPAUSE,     // 0xCD, Android waits ~300 ms on it
  ACT_NEXT,
  ACT_PREV,
  ACT_STOP,          // clears "playing"
  ACT_MUTE,
  ACT_VOLUP,
  ACT_VOLDOWN,
  ACT_COUNT
};

// Input slots in each profile
enum {
  S_K1, S_K1_LONG, S_K2, S_K2_LONG, S_K3, S_K3_LONG,
  S_KNOB_PUSH, S_KNOB_RIGHT, S_KNOB_LEFT,
  S_COUNT
};

// ===================================================================================
// Settings (data flash bytes 0..sizeof-1)
// ===================================================================================
#define NUM_PROFILES     2
#define SETTINGS_MAGIC   0xA6

typedef struct {
  uint8_t magic;
  uint8_t version;
  uint8_t profile;       // active profile, 0..NUM_PROFILES-1
  uint8_t long_10ms;     // long press time in 10 ms
  uint8_t switch_100ms;  // knob hold to switch profile in 100 ms, 0 = off
  uint8_t led_glow;      // resting glow 0..127
  uint8_t led_flash;     // flash on press 0..127
  uint8_t flags;         // bit0: Next sets "playing"
  uint8_t map[NUM_PROFILES][S_COUNT];
  uint8_t color[3][3];   // LED colour per key {R, G, B}, scaled by the glow/flash level
  uint8_t host;          // HOST_AUTO, HOST_OFF or a fixed system
} settings_t;

// Systems. HOST_AUTO = detect; as a detection result it means "not known (yet)".
enum { HOST_AUTO = 0, HOST_OFF, HOST_ANDROID, HOST_APPLE, HOST_WINDOWS, HOST_LINUX, HOST_COUNT };

#define FLAG_NEXT_PLAYS  0x01
#define SETTINGS_VERSION 3   // 1 had no colours, 2 no host
#define SETTINGS_LEN     sizeof(settings_t)
#define OFF_COLOR        (8 + NUM_PROFILES * S_COUNT)
#define OFF_HOST         (OFF_COLOR + 9)
#define SETTINGS_LEN_V1  OFF_COLOR
#define SETTINGS_LEN_V2  OFF_HOST
#define FIRST_FREE_BYTE  2   // magic and version are read-only over USB

__xdata settings_t cfg;

static __code settings_t defaults = {
  SETTINGS_MAGIC, SETTINGS_VERSION, 0, 60, 0, 8, 127, FLAG_NEXT_PLAYS,   // knob-hold switch off
  {
    { ACT_PLAY, ACT_NONE, ACT_PAUSE, ACT_NONE, ACT_NEXT, ACT_PREV, ACT_MUTE, ACT_VOLUP, ACT_VOLDOWN },
    { ACT_PLAY, ACT_NONE, ACT_PAUSE, ACT_NONE, ACT_NEXT, ACT_PREV, ACT_MUTE, ACT_VOLUP, ACT_VOLDOWN },
  },
  {
    {   0, 255,   0 },   // KEY1 Play:  green
    { 255,  40,   0 },   // KEY2 Pause: red-orange
    {   0,  80, 255 },   // KEY3 Next:  blue
  },
  HOST_AUTO
};

static uint8_t ee_read(uint8_t addr) {
  ROM_ADDR_H = DATA_FLASH_ADDR >> 8;
  ROM_ADDR_L = addr << 1;
  ROM_CTRL   = ROM_CMD_READ;
  return ROM_DATA_L;
}

static void ee_write(uint8_t addr, uint8_t val) {
  EA = 0;
  SAFE_MOD    = 0x55;
  SAFE_MOD    = 0xAA;
  GLOBAL_CFG |= bDATA_WE;
  SAFE_MOD    = 0x00;
  ROM_ADDR_H  = DATA_FLASH_ADDR >> 8;
  ROM_ADDR_L  = addr << 1;
  ROM_DATA_L  = val;
  if(ROM_STATUS & bROM_ADDR_OK) ROM_CTRL = ROM_CMD_WRITE;
  SAFE_MOD    = 0x55;
  SAFE_MOD    = 0xAA;
  GLOBAL_CFG &= ~bDATA_WE;
  SAFE_MOD    = 0x00;
  EA = 1;
}

static void settings_defaults(void) {
  uint8_t i;
  __code uint8_t *src = (__code uint8_t *)&defaults;
  __xdata uint8_t *dst = (__xdata uint8_t *)&cfg;
  for(i = 0; i < SETTINGS_LEN; i++) dst[i] = src[i];
}

// Is a settings byte value allowed?
static __bit settings_valid(uint8_t addr, uint8_t val) {
  if(addr < FIRST_FREE_BYTE || addr >= SETTINGS_LEN) return 0;
  if(addr == 2) return val < NUM_PROFILES;                    // profile
  if(addr == 3) return val >= 10;                             // long press >= 100 ms
  if(addr == 5 || addr == 6) return val <= 127;               // LED levels
  if(addr >= 8 && addr < OFF_COLOR) return val < ACT_COUNT;  // map
  if(addr == OFF_HOST) return val < HOST_COUNT;               // system
  return 1;                                                   // flags, colours
}

static void settings_load(void) {
  uint8_t i, v, len;
  __xdata uint8_t *dst = (__xdata uint8_t *)&cfg;
  settings_defaults();
  if(ee_read(0) != SETTINGS_MAGIC) return;
  v = ee_read(1);
  if(v == 1) len = SETTINGS_LEN_V1;          // older blocks: keep them, the rest is default
  else if(v == 2) len = SETTINGS_LEN_V2;
  else if(v == SETTINGS_VERSION) len = SETTINGS_LEN;
  else return;
  for(i = FIRST_FREE_BYTE; i < len; i++) {
    v = ee_read(i);
    if(settings_valid(i, v)) dst[i] = v;
  }
}

static void settings_save(void) {
  uint8_t i;
  __xdata uint8_t *src = (__xdata uint8_t *)&cfg;
  for(i = 0; i < SETTINGS_LEN; i++) {
    if(ee_read(i) != src[i]) ee_write(i, src[i]);
  }
}

// ===================================================================================
// Remembered state and LEDs
// ===================================================================================
static __bit playing;
static uint8_t neo[3];   // brightness per key, 0..NEO_MAX

// Each key shows cfg.color[key] scaled by its brightness in neo[].
// The bootloader indication (all white) does not use the colours.
static void leds_show(void) {
  uint8_t i, c, out[9];
  for(i = 0; i < 3; i++)
    for(c = 0; c < 3; c++)
      out[i * 3 + c] = ((uint16_t)neo[i] * cfg.color[i][c]) >> 8;   // max = per-channel level of old white
  EA = 0;
  for(i = 0; i < 9; i += 3) NEO_writeColor(out[i], out[i + 1], out[i + 2]);
  EA = 1;
}

static void leds_blink(uint8_t n) {
  while(n--) {
    neo[0] = neo[1] = neo[2] = NEO_MAX; leds_show(); DLY_ms(150); WDT_reset();
    neo[0] = neo[1] = neo[2] = 0;       leds_show(); DLY_ms(150); WDT_reset();
  }
}

// All keys blink twice in a system's colour (at the flash level), without holding up
// the main loop: leds_host_tick() runs instead of leds_update() while it lasts.
static __code uint8_t host_color[4][3] = {
  {   0, 255,  40 },   // Android: green
  { 255, 255, 255 },   // Apple:   white
  {   0,  90, 255 },   // Windows: blue
  { 255, 170,   0 },   // Linux:   yellow
};

#define HOST_BLINK_MS    500      // one blink: 300 ms on, 200 ms off
static uint8_t  host_blink;       // system being shown, 0 = none
static uint16_t host_blink_since;

static __bit leds_host_tick(uint16_t t) {       // 1 while the blink is running
  uint8_t i, c[3];
  uint16_t ms = t - host_blink_since;
  if(!host_blink) return 0;
  if(ms >= 2 * HOST_BLINK_MS) { host_blink = 0; return 0; }
  neo[0] = neo[1] = neo[2] = 0;                  // the normal glow fades in afterwards
  if(ms % HOST_BLINK_MS < 300) {
    for(i = 0; i < 3; i++) c[i] = ((uint16_t)cfg.led_flash * host_color[host_blink - HOST_ANDROID][i]) >> 8;
    EA = 0;
    for(i = 3; i; i--) NEO_writeColor(c[0], c[1], c[2]);
    EA = 1;
  }
  else leds_show();
  return 1;
}

static void leds_update(void) {
  uint8_t i, rest;
  for(i = 0; i < 3; i++) {
    rest = 0;
    if(i == 0 &&  playing) rest = cfg.led_glow;
    if(i == 1 && !playing) rest = cfg.led_glow;
    if(neo[i] > rest) neo[i] -= (neo[i] - rest > 4) ? 4 : (neo[i] - rest);
    else neo[i] = rest;
  }
  leds_show();
}

// ===================================================================================
// Running actions
// ===================================================================================
static void media(uint16_t code) {
  CON_press(code);
  DLY_ms(10);
  CON_release(code);
}

static uint8_t host;      // system the codes are sent for (HOST_AUTO = as chosen)

// Pause: Linux treats 0xB1 as the Pause/Break key, so send the toggle there.
static void send_pause(void) {
  media(host == HOST_LINUX ? CON_MEDIA_PLAYPAUSE : CON_MEDIA_PAUSE);
  playing = 0;
}

static void run_action(uint8_t act) {
  // Android drops the toggle with this USB ID: use the remembered state instead.
  if(act == ACT_PLAYPAUSE && host == HOST_ANDROID) act = ACT_TOGGLE;
  switch(act) {
    case ACT_PLAY:      media(CON_MEDIA_PLAY);  playing = 1; break;
    case ACT_PAUSE:     send_pause(); break;
    case ACT_TOGGLE:
      if(playing) send_pause();
      else        { media(CON_MEDIA_PLAY);  playing = 1; }
      break;
    case ACT_PLAYPAUSE: media(CON_MEDIA_PLAYPAUSE); playing = !playing; break;
    case ACT_NEXT:      media(CON_MEDIA_NEXT); if(cfg.flags & FLAG_NEXT_PLAYS) playing = 1; break;
    case ACT_PREV:      media(CON_MEDIA_PREV);  break;
    case ACT_STOP:                                // iPadOS ignores Stop: pause instead
      media(host == HOST_APPLE ? CON_MEDIA_PAUSE : CON_MEDIA_STOP); playing = 0; break;
    case ACT_MUTE:      media(CON_VOL_MUTE);    break;
    case ACT_VOLUP:     media(CON_VOL_UP);      break;
    case ACT_VOLDOWN:   media(CON_VOL_DOWN);    break;
    default: break;
  }
}

#define ACTION(slot)  (cfg.map[cfg.profile][slot])

// ===================================================================================
// Knob: full-step quadrature decoder (state table after Ben Buxton). Contact bounce
// only moves back and forth inside the table; one step is reported per detent.
// On this pad the table's "CW" direction is a left turn.
// ===================================================================================
#define R_START     0x0
#define R_CW_FINAL  0x1
#define R_CW_BEGIN  0x2
#define R_CW_NEXT   0x3
#define R_CCW_BEGIN 0x4
#define R_CCW_FINAL 0x5
#define R_CCW_NEXT  0x6
#define DIR_CW      0x10
#define DIR_CCW     0x20
static __code uint8_t knob_table[7][4] = {
  {R_START,    R_CW_BEGIN,  R_CCW_BEGIN, R_START},           // R_START
  {R_CW_NEXT,  R_START,     R_CW_FINAL,  R_START | DIR_CW},  // R_CW_FINAL
  {R_CW_NEXT,  R_CW_BEGIN,  R_START,     R_START},           // R_CW_BEGIN
  {R_CW_NEXT,  R_CW_BEGIN,  R_CW_FINAL,  R_START},           // R_CW_NEXT
  {R_CCW_NEXT, R_START,     R_CCW_BEGIN, R_START},           // R_CCW_BEGIN
  {R_CCW_NEXT, R_CCW_FINAL, R_START,     R_START | DIR_CCW}, // R_CCW_FINAL
  {R_CCW_NEXT, R_CCW_FINAL, R_CCW_BEGIN, R_START},           // R_CCW_NEXT
};
static uint8_t knob_state = R_START;

static void knob_poll(void) {
  uint8_t pins = (PIN_read(PIN_ENC_B) ? 2 : 0) | (PIN_read(PIN_ENC_A) ? 1 : 0);
  knob_state = knob_table[knob_state & 0x0F][pins];
  if(knob_state & DIR_CW)  run_action(ACTION(S_KNOB_LEFT));
  if(knob_state & DIR_CCW) run_action(ACTION(S_KNOB_RIGHT));
}

// ===================================================================================
// Debug build: log of USB control requests (filled from the USB interrupt)
//
// Each entry is the 8-byte SETUP packet as the host sent it (bmRequestType,
// bRequest, wValue, wIndex, wLength; 16-bit fields little-endian), or an event:
// FF 00 = bus reset, FF 01 = suspend, FF 02 = resume. The settings page's own
// requests (vendor, interface 0) are left out. Only the first LOG_MAX are kept;
// log_total keeps counting (up to 255).
// ===================================================================================
#ifdef DEBUG_LOG
#define LOG_MAX          64
#define LOG_TYPE_MS      3000     // hold KEY2 + KEY3 this long to type the log
__xdata uint8_t usb_log[LOG_MAX * 8];
static volatile uint8_t log_total;

#pragma save
#pragma nooverlay
static void log_add(void) {
  if(log_total < 255) log_total++;
}

void LOG_setup(void) {
  uint8_t i, t = USB_setupBuf->bRequestType;
  __xdata uint8_t *d;
  if((t & USB_REQ_TYP_MASK) == USB_REQ_TYP_VENDOR
     && (t & USB_REQ_RECIP_MASK) == USB_REQ_RECIP_INTERF
     && USB_setupBuf->wIndexL == 0) return;      // the settings page's own requests
  if(log_total < LOG_MAX) {
    d = usb_log + (uint16_t)log_total * 8;
    for(i = 0; i < 8; i++) d[i] = EP0_buffer[i];
  }
  log_add();
}

void LOG_event(uint8_t e) {
  uint8_t i;
  __xdata uint8_t *d;
  if(log_total < LOG_MAX) {
    d = usb_log + (uint16_t)log_total * 8;
    d[0] = 0xFF; d[1] = e;
    for(i = 2; i < 8; i++) d[i] = 0;
  }
  log_add();
}
#pragma restore

// Type the log as lowercase hex: digits, a-f, space and Enter come out the same on
// most keyboard layouts. First line: firmware version and log_total. Then one line
// per entry: "rt rq vvvv iiii llll" (wValue, wIndex, wLength as 16-bit numbers).
static void type_char(char c) {
  KBD_type(c);
  WDT_reset();
}

static void type_hex(uint8_t v) {
  static __code char digits[] = "0123456789abcdef";
  type_char(digits[v >> 4]);
  type_char(digits[v & 15]);
}

static void log_type(void) {
  uint8_t i, n;
  __xdata uint8_t *d;
  neo[0] = neo[1] = neo[2] = cfg.led_flash; leds_show();
  n = log_total < LOG_MAX ? log_total : LOG_MAX;
  type_hex(FW_VERSION); type_char(' '); type_hex(log_total); type_char('\n');
  for(i = 0; i < n; i++) {
    d = usb_log + (uint16_t)i * 8;
    type_hex(d[0]); type_char(' ');
    type_hex(d[1]); type_char(' ');
    type_hex(d[3]); type_hex(d[2]); type_char(' ');
    type_hex(d[5]); type_hex(d[4]); type_char(' ');
    type_hex(d[7]); type_hex(d[6]); type_char('\n');
  }
}
#endif

// ===================================================================================
// Host detection (called from the USB interrupt for every SETUP packet and bus event)
//
// Signs, from logs of each system setting the pad up (README, "USB request log"):
//   Windows: asks for the Microsoft OS 2.0 descriptor set, or the configuration
//            descriptor with 255 bytes straight away.
//   Apple:   asks for the first 8 bytes of the device descriptor, or sends HID
//            SET_PROTOCOL (iPadOS and iOS, identical logs; macOS not logged yet).
//   Android: after the kernel, Android itself reads the strings, asking for the
//            language list with 254 bytes.
//   Linux:   reads 64 bytes of the device descriptor, then resets the bus before
//            giving the pad its address. Android's kernel does the same, so Linux
//            is only decided once the pad has been configured for LINUX_WAIT_MS
//            without an Android sign.
// A bus reset after the pad was configured means a new setup (another host through
// a switch, say): the signs start again.
// ===================================================================================
#define SIGN_WINDOWS     0x01
#define SIGN_APPLE       0x02
#define SIGN_ANDROID     0x04
#define SIGN_LINUX       0x08
#define SIGN_DEV64       0x10     // device descriptor asked with 64 bytes
#define SIGN_CONFIG      0x80     // SET_CONFIGURATION seen
#define LINUX_WAIT_MS    3000
static volatile uint8_t host_signs;
static uint8_t detected;          // HOST_AUTO until known

#pragma save
#pragma nooverlay
void USB_setup_seen(void) {
  uint8_t t = USB_setupBuf->bRequestType, r = USB_setupBuf->bRequest;
  uint8_t dt = USB_setupBuf->wValueH, len = USB_setupBuf->wLengthL;
  if(USB_setupBuf->wLengthH) len = 0;          // none of the signs is that long
  if(t == 0xC0 && r == MS_OS20_VENDOR_CODE) host_signs |= SIGN_WINDOWS;
  else if(t == 0x80 && r == USB_GET_DESCRIPTOR) {
    if(dt == USB_DESCR_TYP_DEVICE) {
      if(len == 8)    host_signs |= SIGN_APPLE;
      if(len == 0x40) host_signs |= SIGN_DEV64;
    }
    else if(dt == USB_DESCR_TYP_CONFIG && len == 0xFF) host_signs |= SIGN_WINDOWS;
    else if(dt == USB_DESCR_TYP_STRING && len == 0xFE) host_signs |= SIGN_ANDROID;
  }
  else if(t == 0x21 && r == 0x0B) host_signs |= SIGN_APPLE;     // HID SET_PROTOCOL
  else if(t == 0x00 && r == USB_SET_CONFIGURATION) host_signs |= SIGN_CONFIG;
  #ifdef DEBUG_LOG
  LOG_setup();
  #endif
}

void USB_event_seen(uint8_t e) {                // 0 bus reset, 1 suspend, 2 resume
  if(e == 0) {
    if(host_signs & SIGN_CONFIG) host_signs = 0;
    else if(host_signs & SIGN_DEV64) host_signs |= SIGN_LINUX;
  }
  #ifdef DEBUG_LOG
  LOG_event(e);
  #endif
}
#pragma restore

// Called from the main loop: update `detected` and `host`.
static void host_update(uint16_t t) {
  static uint16_t config_since;
  static __bit config_seen;
  uint8_t s = host_signs;
  if(!(s & SIGN_CONFIG)) { config_seen = 0; detected = HOST_AUTO; }
  else if(!config_seen) { config_seen = 1; config_since = t; }
  if(s & SIGN_WINDOWS)      detected = HOST_WINDOWS;
  else if(s & SIGN_APPLE)   detected = HOST_APPLE;
  else if(s & SIGN_ANDROID) detected = HOST_ANDROID;
  else if((s & SIGN_LINUX) && config_seen && (uint16_t)(t - config_since) >= LINUX_WAIT_MS)
    detected = HOST_LINUX;
  if(cfg.host == HOST_AUTO)     host = detected;
  else if(cfg.host == HOST_OFF) host = HOST_AUTO;
  else                          host = cfg.host;
}

// ===================================================================================
// WebUSB / vendor requests (called from the USB interrupt)
//
// bmRequestType vendor, recipient interface 0. Values travel in wValue, so OUT
// requests have no data stage.
//   0x01 IN  GET_INFO      -> proto, fw, playing, profile, settings_len,
//                             NUM_PROFILES, S_COUNT, ACT_COUNT, ms uptime (16 bit LE)
//   0x02 IN  GET_SETTINGS  -> settings block
//   0x03 OUT SET_BYTE      wValueH = offset, wValueL = value (RAM only)
//   0x04 OUT SAVE          write settings to data flash
//   0x05 OUT DEFAULTS      restore and save defaults
//   0x06 OUT RUN_ACTION    wValueL = action
//   0x07 OUT BOOTLOADER
//   0x08 OUT SET_PLAYING   wValueL = 0/1
//   0x09 IN  GET_LOG       debug build only; wValueL = first entry ->
//                          log_total, LOG_MAX, then up to 7 entries of 8 bytes
// GET_INFO byte 10: feature flags, bit 0 = request log (debug build). Byte 11: the
// detected system (HOST_*, HOST_AUTO = not known), byte 12: the detection signs.
// Slow work is handed to the main loop through `pending`.
// ===================================================================================
#define REQ_GET_INFO     0x01
#define REQ_GET_SETTINGS 0x02
#define REQ_SET_BYTE     0x03
#define REQ_SAVE         0x04
#define REQ_DEFAULTS     0x05
#define REQ_RUN_ACTION   0x06
#define REQ_BOOTLOADER   0x07
#define REQ_SET_PLAYING  0x08
#define REQ_GET_LOG      0x09

#define PEND_SAVE        0x01
#define PEND_DEFAULTS    0x02
#define PEND_BOOT        0x04
#define PEND_ACTION      0x08
static volatile uint8_t pending;
static volatile uint8_t pending_action;

uint8_t VENDOR_request(void) {
  uint8_t i, val, addr, maxlen;
  __xdata uint8_t *p;

  // The EP0 IN handler acts on SetupReq values 5 (SET_ADDRESS) and 6
  // (GET_DESCRIPTOR); keep our request numbers out of it.
  SetupReq = 0xFE;

  if((USB_setupBuf->bRequestType & USB_REQ_TYP_MASK) != USB_REQ_TYP_VENDOR) return 0xFF;
  if((USB_setupBuf->bRequestType & USB_REQ_RECIP_MASK) != USB_REQ_RECIP_INTERF) return 0xFF;
  if(USB_setupBuf->wIndexL != 0) return 0xFF;

  val    = USB_setupBuf->wValueL;
  addr   = USB_setupBuf->wValueH;
  maxlen = USB_setupBuf->wLengthH ? 0xFF : USB_setupBuf->wLengthL;

  switch(USB_setupBuf->bRequest) {
    case REQ_GET_INFO:
      EP0_buffer[0] = PROTO_VERSION;
      EP0_buffer[1] = FW_VERSION;
      EP0_buffer[2] = playing;
      EP0_buffer[3] = cfg.profile;
      EP0_buffer[4] = SETTINGS_LEN;
      EP0_buffer[5] = NUM_PROFILES;
      EP0_buffer[6] = S_COUNT;
      EP0_buffer[7] = ACT_COUNT;
      EP0_buffer[8] = (uint8_t)ms_count;          // uptime in ms (for checking timing)
      EP0_buffer[9] = (uint8_t)(ms_count >> 8);
      #ifdef DEBUG_LOG
      EP0_buffer[10] = 0x01;                      // flags: request log available
      #else
      EP0_buffer[10] = 0x00;
      #endif
      EP0_buffer[11] = detected;
      EP0_buffer[12] = host_signs;
      return maxlen < 13 ? maxlen : 13;
    case REQ_GET_SETTINGS:
      p = (__xdata uint8_t *)&cfg;
      for(i = 0; i < SETTINGS_LEN; i++) EP0_buffer[i] = p[i];
      return maxlen < SETTINGS_LEN ? maxlen : SETTINGS_LEN;
    case REQ_SET_BYTE:
      if(!settings_valid(addr, val)) return 0xFF;
      ((__xdata uint8_t *)&cfg)[addr] = val;
      if(addr >= OFF_COLOR && addr < OFF_HOST)
        neo[(uint8_t)(addr - OFF_COLOR) / 3] = cfg.led_flash;                // show the new colour
      return 0;
    case REQ_SAVE:        pending |= PEND_SAVE;     return 0;
    case REQ_DEFAULTS:    pending |= PEND_DEFAULTS; return 0;
    case REQ_RUN_ACTION:
      if(val >= ACT_COUNT) return 0xFF;
      pending_action = val; pending |= PEND_ACTION; return 0;
    case REQ_BOOTLOADER:  pending |= PEND_BOOT;     return 0;
    case REQ_SET_PLAYING: playing = val ? 1 : 0;    return 0;
    #ifdef DEBUG_LOG
    case REQ_GET_LOG: {
      uint8_t n = log_total < LOG_MAX ? log_total : LOG_MAX, len = 2;
      EP0_buffer[0] = log_total;
      EP0_buffer[1] = LOG_MAX;
      for(addr = val; addr < n && len <= 58 - 8; addr++, len += 8) {
        p = usb_log + (uint16_t)addr * 8;
        for(i = 0; i < 8; i++) EP0_buffer[len + i] = p[i];
      }
      return maxlen < len ? maxlen : len;
    }
    #endif
    default: return 0xFF;
  }
}

static void enter_bootloader(void) {
  uint8_t i;
  CON_releaseAll();
  EA = 0;
  ET0 = 0; TR0 = 0;                          // no timer interrupts into erased flash
  WDT_stop();                                // the bootloader does not feed it
  USB_INT_EN = 0;
  USB_CTRL   = 0;                            // drop the D+ pull-up: host sees a disconnect
  UDEV_CTRL  = 0;
  NEO_latch();
  for(i = 9; i; i--) NEO_sendByte(NEO_MAX);  // all LEDs white
  DLY_ms(200);
  BOOT_now();
}

// ===================================================================================
// Main
// ===================================================================================
void main(void) {
  uint8_t i, now, slot;
  uint8_t  down[4]  = {0, 0, 0, 0};
  uint16_t since[4] = {0, 0, 0, 0};   // ms time of the last edge
  uint8_t  done_long = 0;       // bit i: long action of input i already fired
  uint16_t boot_since = 0;
  __bit    boot_combo = 0;
  #ifdef DEBUG_LOG
  uint16_t type_since = 0;
  uint8_t  type_combo = 0;      // 0 idle, 1 counting, 2 typed (wait for release)
  #endif
  uint16_t t, held, long_ms, switch_ms;
  uint8_t  shown_host = HOST_AUTO;  // system last shown on the LEDs

  // Bootloader if KEY1 is held at power-on
  NEO_init();
  if(!PIN_read(PIN_KEY1)) {
    NEO_latch();
    for(i = 9; i; i--) NEO_sendByte(NEO_MAX);
    BOOT_now();
  }

  CLK_config();
  DLY_ms(5);
  settings_load();
  KBD_init();
  ms_init();
  WDT_start();

  playing = 0;
  leds_blink(cfg.profile + 1);

  while(1) {
    t         = millis();
    long_ms   = (uint16_t)cfg.long_10ms * 10;
    switch_ms = (uint16_t)cfg.switch_100ms * 100;

    // ---- keys (i = 0..2) and knob push (i = 3) ------------------------------
    for(i = 0; i < 4; i++) {
      switch(i) {
        case 0:  now = !PIN_read(PIN_KEY1);   break;
        case 1:  now = !PIN_read(PIN_KEY2);   break;
        case 2:  now = !PIN_read(PIN_KEY3);   break;
        default: now = !PIN_read(PIN_ENC_SW); break;
      }
      slot = (i < 3) ? i * 2 : S_KNOB_PUSH;    // short-press slot of this input

      held = t - since[i];
      if(held < DEBOUNCE_MS) continue;            // ignore bounce after an edge
      if(now == down[i]) {
        if(now) {
          if(!(done_long & (1 << i))) {
            if(i < 3 && ACTION(slot + 1) != ACT_NONE && held >= long_ms) {
              done_long |= 1 << i;
              neo[i] = cfg.led_flash;
              run_action(ACTION(slot + 1));
            }
            if(i == 3 && switch_ms && held >= switch_ms) {
              done_long |= 1 << i;
              cfg.profile = (cfg.profile + 1) % NUM_PROFILES;
              settings_save();
              leds_blink(cfg.profile + 1);
            }
          }
        }
        continue;
      }
      down[i]  = now;
      since[i] = t;

      if(now) {                                   // pressed
        done_long &= ~(1 << i);
        if(i < 3) neo[i] = cfg.led_flash;
        // no long action: fire at once
        if(i < 3 && ACTION(slot + 1) == ACT_NONE) run_action(ACTION(slot));
        if(i == 3 && !switch_ms) run_action(ACTION(slot));
      }
      else {                                      // released
        if(!(done_long & (1 << i))) {
          if(i < 3 && ACTION(slot + 1) != ACT_NONE) run_action(ACTION(slot));
          if(i == 3 && switch_ms) run_action(ACTION(slot));
        }
      }
    }

    // KEY1 + KEY3 held: bootloader
    if(down[0] && down[2]) {
      done_long |= 0x05;                          // no long/short actions from this
      if(!boot_combo) { boot_combo = 1; boot_since = t; }
      else if((uint16_t)(t - boot_since) >= BOOT_HOLD_MS) enter_bootloader();
    }
    else boot_combo = 0;

    #ifdef DEBUG_LOG
    // KEY2 + KEY3 held: type the USB request log
    if(down[1] && down[2] && !down[0]) {
      done_long |= 0x06;                          // no long/short actions from this
      if(!type_combo) { type_combo = 1; type_since = t; }
      else if(type_combo == 1 && (uint16_t)(t - type_since) >= LOG_TYPE_MS) {
        type_combo = 2;
        log_type();
      }
    }
    else type_combo = 0;
    #endif

    // ---- system: blink its colour when it becomes known or changes -----------
    host_update(t);
    if(host != shown_host) {
      shown_host = host;
      if(host >= HOST_ANDROID) { host_blink = host; host_blink_since = t; }
    }

    // ---- requests from the settings page ------------------------------------
    if(pending) {
      EA = 0; now = pending; pending = 0; EA = 1;
      if(now & PEND_DEFAULTS) { settings_defaults(); settings_save(); leds_blink(cfg.profile + 1); }
      if(now & PEND_SAVE)     settings_save();
      if(now & PEND_ACTION)   run_action(pending_action);
      if(now & PEND_BOOT)     enter_bootloader();
    }

    if(!leds_host_tick(t)) leds_update();
    for(i = TICK_MS; i; i--) {                     // poll the knob every 1 ms
      knob_poll();
      DLY_ms(1);
    }
    WDT_reset();
  }
}
