// ============================================================================
//  LogiWheelHost — SerialMonitor example
//
//  Plug a Logitech Driving Force wheel (G29 / G923 / G27 / ...) into an
//  ESP32-S3's USB-OTG port and watch the normalized inputs stream to the Serial
//  Monitor at 115200 baud.
//
//  WIRING: wheel USB D+/D- -> the S3's native-USB D+/D-, inject 5V on the
//  wheel's VBUS (the S3 can't power a wheel), common ground. In the Arduino IDE
//  set the S3's "USB Mode" to the OTG/default mode so the native USB can host.
//  See WIRING.md.
//
//  CALIBRATION: if an axis reads wrong, rebuild with -DLOGIWHEEL_DEBUG=1, press
//  each control, and watch the raw report dump to find the right byte offset.
// ============================================================================
#include <LogiWheelHost.h>

LogiWheelHost wheel;

void setup() {
  Serial.begin(115200);
  delay(300);
  wheel.begin();     // pass a callback here for push instead of polling (see below)
}

void loop() {
  wheel.tick();      // services the deferred G923 PlayStation->PC mode switch

  static uint32_t last = 0;
  if (millis() - last < 100) return;   // print at ~10 Hz
  last = millis();

  if (!wheel.connected()) { Serial.println("(no wheel connected)"); return; }

  LogiWheelInput in = wheel.latest();
  Serial.printf("steer=%+.2f  gas=%.2f  brake=%.2f  clutch=%.2f  hat=%u  buttons=0x%08lX%s%s\n",
                in.steer, in.throttle, in.brake, in.clutch, in.hat,
                (unsigned long)in.buttons,
                LogiWheelHost::pressed(in, LOGIWHEEL_BTN_X)     ? "  [X]"    : "",
                LogiWheelHost::pressed(in, LOGIWHEEL_BTN_BACK)  ? "  [BACK]" : "");

  // Fun demo: mirror the gas pedal onto the G923's RPM LED bar (0..6 LEDs).
  wheel.setRpmLeds((uint8_t)(in.throttle * 6.0f + 0.5f));
}

// --- Callback style (optional) ---------------------------------------------
// Instead of polling latest() in loop(), you can be notified on every new
// reading. The callback runs in the USB background task, so keep it short.
//
//   void onInput(const LogiWheelInput& in) {
//     myServo.write(90 + (int)(in.steer * 90));      // steering -> servo
//     myMotor.setDuty(in.throttle - in.brake);       // pedals   -> motor
//   }
//   void setup() { Serial.begin(115200); wheel.begin(onInput); }
