# Wiring — Logitech wheel → ESP32‑S3 USB host

<p align="center"><img src="wiring.svg" alt="Wiring diagram: Logitech wheel USB to ESP32-S3, 5V injected on VBUS, common ground" width="100%"></p>

An ESP32‑S3's native USB can act as a **host**, but it does **not** provide bus power. A Logitech wheel is a hungry USB device (motors, LEDs), so you must **inject 5V onto the wheel's VBUS yourself** and share a common ground. That's the whole trick.

```
   Logitech wheel (USB-A plug)                 ESP32-S3
   ┌───────────────────────────┐
   │  VBUS (5V, red)   ◄────────┼──────────────  5V from a supply that can
   │                            │                source ~1–2A  (NOT the S3's
   │                            │                3V3; the S3 can't power a wheel)
   │  D-   (white)     ◄────────┼──────────────►  S3 native-USB  D-  (GPIO19)
   │  D+   (green)     ◄────────┼──────────────►  S3 native-USB  D+  (GPIO20)
   │  GND  (black)     ◄────────┼──────┬───────►  S3 GND
   └───────────────────────────┘       └───────►  5V supply GND   (COMMON GROUND)
```

## The three rules

1. **Inject 5V on VBUS.** Feed the wheel's red/VBUS line from a 5V supply able to source ~1–2A (a USB power brick, a buck converter, a bench supply). The S3's own 5V/USB pin is usually only good for the S3 itself — a wheel can brown it out.
2. **Common ground.** The 5V supply ground, the wheel ground, and the S3 ground must all be tied together, or the USB data lines have no reference.
3. **D+/D‑ go to the S3's native‑USB pins** (on most S3 modules the native‑USB data pair is **GPIO19 (D‑) / GPIO20 (D+)**). Use the **native USB**, not the UART/CH34x programming port.

## Easiest way to make the connections

- Grab a cheap **USB‑A female breakout** (or cut a USB‑A extension cable). It exposes the four wires: **VBUS (red), D‑ (white), D+ (green), GND (black)**.
- Plug the wheel's USB‑A plug into it.
- Wire red→your 5V, black→common ground, green→S3 D+, white→S3 D‑.

Some S3 dev boards expose the native‑USB D+/D‑ on header pins; others only on the USB‑C connector. If yours only has the connector, a **USB‑C → USB‑A OTG adapter/cable** into the native port works, but you'll still need to inject VBUS (an OTG "Y" cable with a power input, or a powered hub, does this).

## Board settings (Arduino IDE)

- **Board:** your ESP32‑S3 module.
- **USB Mode:** the default **OTG** mode (so the native USB can host). Do **not** set it to "USB‑CDC only" if that disables OTG on your core.
- **Upload/console:** if the native USB is busy hosting the wheel, flash and watch Serial over the board's **second USB‑C (UART bridge)** instead.

## Sanity check

Build the `SerialMonitor` example with `-DLOGIWHEEL_DEBUG=1`, open Serial at 115200, and plug in the wheel. You should see a `[LogiWheel] USB vid=046D pid=…` line on connect, then `[LogiWheel] len=… : …` report dumps when you turn the wheel or press pedals. No dumps = check VBUS (is the wheel powered/centering on plug‑in?) and the common ground first.
