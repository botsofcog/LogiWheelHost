#pragma once
// ============================================================================
//  LogiWheelHost — read a Logitech "Driving Force" racing wheel on an ESP32-S3
//  over USB HOST and get clean, normalized inputs: steering (-1..+1), pedals
//  (0..1), buttons, D-pad, and (optionally) the H-shifter gear.
//
//  MIT licensed. Built on TANAKA Masayuki's EspUsbHost library
//  (arduino-cli lib install "EspUsbHost").
//
//  WHY THIS EXISTS — the native-mode switch. Logitech wheels boot in a
//  RESTRICTED mode that only streams neutral / combined-axis reports until the
//  host sends one HID output report to unlock separate pedals, full 16-bit
//  steering, all the buttons and the shifter. The G923 goes further and streams
//  ONLY neutral reports in its default PlayStation mode until switched to PC
//  ("Classic") mode. Figuring those commands out is the hard part; this library
//  ships them per-wheel so a G29/G923 just works.
//
//  SUPPORTED (Logitech VID 0x046D): G29, G920, G923 (PS/Xbox/PC), G25, G27,
//  Driving Force / DFGT / DFP. Others in the family are likely fine — turn on
//  the debug dump and check.
//
//  HARDWARE: an ESP32-S3 (native USB, OTG-capable). Wire the wheel's USB to the
//  S3's OTG D+/D-, inject 5V onto the wheel's VBUS (the S3 can't power a wheel),
//  and share ground. See WIRING.md.
//
//  CALIBRATION (the one hardware step): the report byte offsets can differ
//  between wheels/firmwares. The defaults below are the common G29/G923 native
//  layout. If an axis reads wrong, build once with -DLOGIWHEEL_DEBUG=1, press
//  each control, watch the raw report dump on Serial, and correct the offset
//  with e.g. -DLOGIWHEEL_OFF_THROTTLE=n.
// ============================================================================
#include <Arduino.h>
#include "EspUsbHost.h"

// --- Steering normalization -------------------------------------------------
// The wheel reports steering as a 16-bit value centred at ~32768. USABLE counts
// each side of centre map to full lock (±1.0): the default uses the wheel's full
// physical travel; LOWER it to make a small turn reach full lock (twitchier).
#ifndef LOGIWHEEL_STEER_CENTER
#define LOGIWHEEL_STEER_CENTER    32768
#endif
#ifndef LOGIWHEEL_STEER_USABLE
#define LOGIWHEEL_STEER_USABLE    32767
#endif
#ifndef LOGIWHEEL_STEER_DEADZONE
#define LOGIWHEEL_STEER_DEADZONE  300      // raw counts around centre ignored
#endif
#ifndef LOGIWHEEL_STEER_INVERT
#define LOGIWHEEL_STEER_INVERT    0        // 1 if left/right come out reversed
#endif

// --- Pedal normalization ----------------------------------------------------
// Logitech pedals idle HIGH (255) and fall toward 0 as pressed, so invert by
// default. Each pedal returns 0.0 (released) .. 1.0 (floored).
#ifndef LOGIWHEEL_PEDAL_IDLE_HIGH
#define LOGIWHEEL_PEDAL_IDLE_HIGH 1
#endif
#ifndef LOGIWHEEL_PEDAL_DEADZONE
#define LOGIWHEEL_PEDAL_DEADZONE  10       // slack at the top of pedal travel (0..255)
#endif

// --- Report byte offsets (G29/G923 native: 12-byte report, no report id) -----
// Steering is 16-bit little-endian across STEER_LO/STEER_HI.
#ifndef LOGIWHEEL_OFF_STEER_LO
#define LOGIWHEEL_OFF_STEER_LO    4
#endif
#ifndef LOGIWHEEL_OFF_STEER_HI
#define LOGIWHEEL_OFF_STEER_HI    5
#endif
#ifndef LOGIWHEEL_OFF_THROTTLE
#define LOGIWHEEL_OFF_THROTTLE    6
#endif
#ifndef LOGIWHEEL_OFF_BRAKE
#define LOGIWHEEL_OFF_BRAKE       7
#endif
#ifndef LOGIWHEEL_OFF_CLUTCH
#define LOGIWHEEL_OFF_CLUTCH      8
#endif
#ifndef LOGIWHEEL_BTN_BYTES
#define LOGIWHEEL_BTN_BYTES       4        // pack report[0..3] into `buttons`
#endif

// --- Native-mode command (HID OUTPUT report) --------------------------------
// The Logitech family pattern (GIMX / new-lg4ff): G27 {f8 09 04 01},
// DFGT {f8 09 03 01}; the G29's is {f8 09 05 01 01}. Sent to the G29 while it
// enumerates as the restricted PS3 PID; the wheel then re-enumerates native.
#ifndef LOGIWHEEL_G29_NATIVE_CMD
#define LOGIWHEEL_G29_NATIVE_CMD  { 0xF8, 0x09, 0x05, 0x01, 0x01 }
#endif
#define LOGIWHEEL_HID_REPORT_OUTPUT 2

// --- G923 PlayStation -> PC ("Classic") switch ------------------------------
// In its default PS4 mode the G923 (046d:c267) streams only NEUTRAL reports (it
// waits for a PlayStation auth a generic host can't do), so no live input
// appears until switched. From the Linux usb_modeswitch entry
// (046d:c267 -M 30f8090701010000): OUTPUT report id 0x30, payload
// F8 09 07 01 01 00 00 — the same family pattern as the G29 (07 = the G923). It
// must go to the HID interrupt OUT endpoint, which isn't ready the instant the
// device connects, so it is retried from tick() until it lands.
#ifndef LOGIWHEEL_G923_PID
#define LOGIWHEEL_G923_PID              0xC267
#endif
#ifndef LOGIWHEEL_G923_SWITCH_REPORT_ID
#define LOGIWHEEL_G923_SWITCH_REPORT_ID 0x30
#endif

// --- H-shifter decode (optional) --------------------------------------------
// OFF by default (gear = UNKNOWN). ON (-DLOGIWHEEL_SHIFTER=1) decodes the
// separate Driving Force Shifter accessory's X/Y bytes into a gear. The H-gate
// thresholds are a real on-hardware tuning step — watch the debug dump.
#ifndef LOGIWHEEL_SHIFTER
#define LOGIWHEEL_SHIFTER         0
#endif
#ifndef LOGIWHEEL_OFF_SHIFT_X
#define LOGIWHEEL_OFF_SHIFT_X     9
#endif
#ifndef LOGIWHEEL_OFF_SHIFT_Y
#define LOGIWHEEL_OFF_SHIFT_Y     10
#endif
#define LOGIWHEEL_GEAR_UNKNOWN    (-128)

// --- LED bar framing (G923 6-LED RPM bar) -----------------------------------
// 0:0x30-prefix 1:no-prefix(bare F8) 2:0x00-prefix 3:0x30+1byte. Framing 1 is
// confirmed working on a G923 (046d:c266); other wheels with the bar are likely
// the same. Wheels without the bar simply ignore it.
#ifndef LOGIWHEEL_LED_FRAMING
#define LOGIWHEEL_LED_FRAMING     1
#endif

// --- Debug dump -------------------------------------------------------------
#ifndef LOGIWHEEL_DEBUG
#define LOGIWHEEL_DEBUG           0
#endif

// ---------------------------------------------------------------------------
//  Example button masks — CONFIRMED on a G923 in PC mode (046d:c266).
//  buttons = report[0] | report[1]<<8 | report[2]<<16 | report[3]<<24, and the
//  low nibble of report[0] is the D-pad hat (exposed separately as `.hat`).
//  These are a starting point; VERIFY on your wheel with LOGIWHEEL_DEBUG=1.
// ---------------------------------------------------------------------------
#define LOGIWHEEL_BTN_X            0x00000010UL
#define LOGIWHEEL_BTN_SQUARE       0x00000020UL
#define LOGIWHEEL_BTN_CIRCLE       0x00000040UL
#define LOGIWHEEL_BTN_TRIANGLE     0x00000080UL
#define LOGIWHEEL_BTN_R_PADDLE     0x00000100UL
#define LOGIWHEEL_BTN_L_PADDLE     0x00000200UL
#define LOGIWHEEL_BTN_R2           0x00000400UL
#define LOGIWHEEL_BTN_L2           0x00000800UL
#define LOGIWHEEL_BTN_SHARE        0x00001000UL
#define LOGIWHEEL_BTN_OPTIONS      0x00002000UL
#define LOGIWHEEL_BTN_R3           0x00004000UL
#define LOGIWHEEL_BTN_L3           0x00008000UL
#define LOGIWHEEL_BTN_PLUS         0x00800000UL   // "+"
#define LOGIWHEEL_BTN_DIAL_CW      0x02000000UL
#define LOGIWHEEL_BTN_DIAL_CCW     0x04000000UL
#define LOGIWHEEL_BTN_MINUS        0x01000000UL   // "-"
#define LOGIWHEEL_BTN_BACK         0x08000000UL   // back-arrow
#define LOGIWHEEL_BTN_PS           0x10000000UL   // PlayStation button
#define LOGIWHEEL_HAT_MASK         0x0000000FUL   // D-pad hat: 0=N 2=E 4=S 6=W 8=centre

// ---------------------------------------------------------------------------
//  LogiWheelInput — one clean reading. Normalized floats are the easy path;
//  the raw fields are there for anything the normalized form doesn't cover.
// ---------------------------------------------------------------------------
struct LogiWheelInput {
  float    steer     = 0.0f;   // -1.0 full left .. +1.0 full right (deadzone/invert applied)
  float    throttle  = 0.0f;   // 0..1 gas pedal
  float    brake     = 0.0f;   // 0..1 brake pedal
  float    clutch    = 0.0f;   // 0..1 clutch pedal
  uint16_t steerRaw  = LOGIWHEEL_STEER_CENTER;
  uint8_t  throttleRaw = 255, brakeRaw = 255, clutchRaw = 255;
  uint32_t buttons   = 0;      // raw button bitfield (report[0..3])
  uint8_t  hat       = 8;      // D-pad hat (0=N 2=E 4=S 6=W 8=centre)
  int8_t   gear      = LOGIWHEEL_GEAR_UNKNOWN;  // H-shifter, if LOGIWHEEL_SHIFTER=1
  uint32_t stampMs   = 0;      // millis() when this reading arrived
};

// ===========================================================================
//  Internals (file-static; this is a header-only library, include it once).
// ===========================================================================
namespace _lw {

static EspUsbHost     usb;
static uint8_t        addr = 0;                          // wheel USB address, 0 = none
static LogiWheelInput state;
static portMUX_TYPE   mux  = portMUX_INITIALIZER_UNLOCKED;
static void (*cb)(const LogiWheelInput&) = nullptr;
static uint8_t        ledFraming = LOGIWHEEL_LED_FRAMING;
// Deferred G923 PS->PC switch (endpoint not ready at connect time).
static bool     g923Pending = false;
static uint32_t g923At = 0;
static uint8_t  g923Tries = 0;

// Logitech Driving Force wheel family (restricted + native PIDs).
static inline bool isWheelPid(uint16_t pid) {
  switch (pid) {
    case 0xC24F:  // G29 PS3 / restricted
    case 0xC260:  // G29 native
    case 0xC262:  // G920
    case 0xC266:  // G923 (PS "standard" mode)
    case 0xC267:  // G923 PlayStation/PC
    case 0xC26D:  // G923 Xbox/PC
    case 0xC26E:  // G923 Xbox/PC (alt)
    case 0xC298:  // Driving Force Pro
    case 0xC299:  // G25
    case 0xC29A:  // Driving Force GT
    case 0xC29B:  // G27
      return true;
    default: return false;
  }
}
// PIDs already in native/extended mode — don't re-send the switch command.
static inline bool alreadyNative(uint16_t pid) {
  return pid == 0xC260 || pid == 0xC262;  // G29 native, G920
}

static inline float steerNorm(uint16_t raw) {
  long s = (long)raw - LOGIWHEEL_STEER_CENTER;
  if (labs(s) < LOGIWHEEL_STEER_DEADZONE) return 0.0f;
  s -= (s > 0 ? 1 : -1) * (long)LOGIWHEEL_STEER_DEADZONE;   // remove the deadzone step
  long span = LOGIWHEEL_STEER_USABLE > 0 ? LOGIWHEEL_STEER_USABLE : 1;
  float out = (float)s / (float)span;
  if (out >  1.0f) out =  1.0f;
  if (out < -1.0f) out = -1.0f;
#if LOGIWHEEL_STEER_INVERT
  out = -out;
#endif
  return out;
}
static inline float pedalNorm(uint8_t raw) {
#if LOGIWHEEL_PEDAL_IDLE_HIGH
  int v = 255 - (int)raw;
#else
  int v = (int)raw;
#endif
  if (v <= LOGIWHEEL_PEDAL_DEADZONE) return 0.0f;
  v -= LOGIWHEEL_PEDAL_DEADZONE;
  int span = 255 - LOGIWHEEL_PEDAL_DEADZONE;
  float f = (float)v / (float)(span > 0 ? span : 1);
  return f > 1.0f ? 1.0f : f;
}

static inline int8_t decodeGear(const uint8_t* d, size_t len) {
#if LOGIWHEEL_SHIFTER
  if (len <= (size_t)LOGIWHEEL_OFF_SHIFT_Y) return LOGIWHEEL_GEAR_UNKNOWN;
  uint8_t x = d[LOGIWHEEL_OFF_SHIFT_X], y = d[LOGIWHEEL_OFF_SHIFT_Y];
  int col = (x < 85) ? 0 : (x > 170) ? 2 : 1;      // three columns by X
  bool up = (y > 128);                             // two rows by Y
  if (col == 1 && !up) return 0;                   // centre-down = neutral
  int gear = col * 2 + (up ? 1 : 2);               // 1..6 across the gate
  if (col == 2 && !up) return -1;                  // right-down = reverse
  return (int8_t)constrain(gear, -1, 6);
#else
  (void)d; (void)len; return LOGIWHEEL_GEAR_UNKNOWN;
#endif
}

static inline bool connected() { return addr != 0; }

// Publish a fresh reading: store it (thread-safe) and fire the callback. NOTE:
// this runs in EspUsbHost's background task, so a callback runs there too — keep
// it short, or just poll latest() from loop() instead.
static inline void publish(LogiWheelInput in) {
  in.stampMs = millis();
  portENTER_CRITICAL(&mux);
  state = in;
  portEXIT_CRITICAL(&mux);
  if (cb) cb(in);
}

static void onHidInput(const EspUsbHostHIDInput& in) {
  const uint8_t* d = in.data;
  size_t n = in.length;
  if (in.vid != 0x046D || !d || n == 0) return;         // only our Logitech wheel

#if LOGIWHEEL_DEBUG
  // Prints ONLY when the report changes, so working one control at a time shows
  // exactly which byte(s) it moves. Turn off with -DLOGIWHEEL_DEBUG=0.
  static uint8_t prev[24];
  static size_t  prevN = 0;
  static bool    have = false;
  size_t m = n < 24 ? n : 24;
  if (!have || m != prevN || memcmp(prev, d, m) != 0) {
    have = true; prevN = m; memcpy(prev, d, m);
    Serial.printf("[LogiWheel] len=%u:", (unsigned)n);
    for (size_t i = 0; i < m; i++) Serial.printf(" %02X", d[i]);
    Serial.println();
  }
#endif

  LogiWheelInput s;
  s.steerRaw = (n > (size_t)LOGIWHEEL_OFF_STEER_HI)
             ? (uint16_t)(d[LOGIWHEEL_OFF_STEER_LO] | (d[LOGIWHEEL_OFF_STEER_HI] << 8))
             : LOGIWHEEL_STEER_CENTER;
  s.throttleRaw = (n > (size_t)LOGIWHEEL_OFF_THROTTLE) ? d[LOGIWHEEL_OFF_THROTTLE] : 255;
  s.brakeRaw    = (n > (size_t)LOGIWHEEL_OFF_BRAKE)    ? d[LOGIWHEEL_OFF_BRAKE]    : 255;
  s.clutchRaw   = (n > (size_t)LOGIWHEEL_OFF_CLUTCH)   ? d[LOGIWHEEL_OFF_CLUTCH]   : 255;
  uint32_t btn = 0;
  for (int i = 0; i < LOGIWHEEL_BTN_BYTES && (size_t)i < n; i++) btn |= (uint32_t)d[i] << (8 * i);
  s.buttons = btn;
  s.hat     = (uint8_t)(btn & LOGIWHEEL_HAT_MASK);
  s.gear    = decodeGear(d, n);
  s.steer    = steerNorm(s.steerRaw);
  s.throttle = pedalNorm(s.throttleRaw);
  s.brake    = pedalNorm(s.brakeRaw);
  s.clutch   = pedalNorm(s.clutchRaw);
  publish(s);
}

static void onConnected(const EspUsbHostDeviceInfo& dev) {
  Serial.printf("[LogiWheel] USB vid=%04X pid=%04X ver=%04X addr=%u \"%s\"\n",
                dev.vid, dev.pid, dev.deviceVersion, dev.address, dev.product);
  if (dev.vid != 0x046D || !isWheelPid(dev.pid)) {
    Serial.println("[LogiWheel] not a recognised Logitech Driving Force wheel — ignoring");
    return;
  }
  addr = dev.address;
  if (alreadyNative(dev.pid)) {
    Serial.println("[LogiWheel] already native — reading reports");
    return;
  }
  if (dev.pid == 0xC24F) {                      // G29 restricted -> native
    static const uint8_t nativeCmd[] = LOGIWHEEL_G29_NATIVE_CMD;
    bool ok = usb.sendHIDReport(0, LOGIWHEEL_HID_REPORT_OUTPUT, 0,
                                nativeCmd, sizeof(nativeCmd), dev.address);
    Serial.printf("[LogiWheel] G29 native switch: %s (it re-enumerates native)\n",
                  ok ? "sent" : "FAILED");
  } else if (dev.pid == LOGIWHEEL_G923_PID) {   // G923 PS4 -> PC, deferred to tick()
    Serial.println("[LogiWheel] G923 PS mode — scheduling PS->PC switch on the HID OUT endpoint");
    g923Pending = true; g923At = millis() + 600; g923Tries = 0;
  } else {
    Serial.printf("[LogiWheel] recognised wheel pid=%04X — reading its default report\n", dev.pid);
  }
}

static void onDisconnected(const EspUsbHostDeviceInfo& dev) {
  if (dev.address == addr) {
    addr = 0;
    Serial.println("[LogiWheel] wheel disconnected");
  }
}

// LED bar (G923: 6 LEDs = green1 green2 red1 red2 blue1 blue2), classic Logitech
// extended command F8 12 <mask1> <mask2>. Framing per LOGIWHEEL_LED_FRAMING.
static void ledSendMask(uint8_t m1, uint8_t m2) {
  if (addr == 0) return;
  uint8_t buf[8]; size_t n = 0;
  switch (ledFraming) {
    case 1:  buf[n++]=0xF8; buf[n++]=0x12; buf[n++]=m1; buf[n++]=m2; buf[n++]=0; buf[n++]=0; buf[n++]=0; break;
    case 2:  buf[n++]=0x00; buf[n++]=0xF8; buf[n++]=0x12; buf[n++]=m1; buf[n++]=m2; buf[n++]=0; buf[n++]=0; buf[n++]=0; break;
    case 3:  buf[n++]=0x30; buf[n++]=0xF8; buf[n++]=0x12; buf[n++]=(uint8_t)(m1|(m2?0x20:0)); buf[n++]=0; buf[n++]=0; buf[n++]=0; buf[n++]=0; break;
    default: buf[n++]=0x30; buf[n++]=0xF8; buf[n++]=0x12; buf[n++]=m1; buf[n++]=m2; buf[n++]=0; buf[n++]=0; buf[n++]=0; break;
  }
  usb.sendHIDVendorOutput(buf, n, addr);
}
static inline uint8_t barBits(int lit) {
  if (lit < 0) lit = 0; if (lit > 6) lit = 6;
  return (lit >= 6) ? 0x3F : (uint8_t)((1u << lit) - 1u);
}

static inline void tick(uint32_t now) {
  if (g923Pending && (int32_t)(now - g923At) >= 0) {
    static const uint8_t sw8[] = {
      LOGIWHEEL_G923_SWITCH_REPORT_ID, 0xF8, 0x09, 0x07, 0x01, 0x01, 0x00, 0x00 };
    bool ok = usb.sendHIDVendorOutput(sw8, sizeof(sw8), addr);
    Serial.printf("[LogiWheel] G923 PS->PC switch try=%u: %s\n", g923Tries, ok ? "sent" : "not ready");
    if (ok)                         g923Pending = false;
    else if (++g923Tries >= 10)   { g923Pending = false; Serial.println("[LogiWheel] G923 switch gave up"); }
    else                            g923At = now + 400;
  }
}

} // namespace _lw

// ===========================================================================
//  LogiWheelHost — the public API.
// ===========================================================================
class LogiWheelHost {
public:
  typedef void (*Callback)(const LogiWheelInput&);

  // Start the USB host. Pass a callback to be notified on every new reading
  // (runs in the USB background task — keep it short), or leave it null and
  // poll latest() from loop().
  void begin(Callback cb = nullptr) {
    _lw::cb = cb;
    _lw::usb.onDeviceConnected(_lw::onConnected);
    _lw::usb.onDeviceDisconnected(_lw::onDisconnected);
    _lw::usb.onHIDInput(_lw::onHidInput);
    _lw::usb.begin();
    Serial.println(F("[LogiWheel] USB host started. Plug the wheel into the OTG port "
                     "(inject 5V on VBUS, common ground)."));
  }

  // Call every loop() — services the deferred G923 mode switch.
  void tick() { _lw::tick(millis()); }

  // Is a recognised wheel currently connected?
  bool connected() const { return _lw::connected(); }

  // Thread-safe snapshot of the most recent reading.
  LogiWheelInput latest() const {
    LogiWheelInput s;
    portENTER_CRITICAL(&_lw::mux);
    s = _lw::state;
    portEXIT_CRITICAL(&_lw::mux);
    return s;
  }

  // Light `litCount` (0..6) LEDs on the G923 RPM bar, cumulatively from the
  // left. No-op / ignored on wheels without the bar.
  void setRpmLeds(uint8_t litCount) {
    uint8_t bits = _lw::barBits(litCount);
    _lw::ledSendMask(bits & 0x1F, (bits & 0x20) ? 0x01 : 0x00);
  }

  // Convenience: is a button (LOGIWHEEL_BTN_*) pressed in this reading?
  static bool pressed(const LogiWheelInput& in, uint32_t mask) { return (in.buttons & mask) != 0; }
};
