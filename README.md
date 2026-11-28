# LED Light Box — ESP32-S3-Zero firmware

Firmware for a 3D-printed LED light box: a **Waveshare ESP32-S3-Zero** drives a **WS2812B** LED strip, and you control it from your phone over Wi-Fi. No app or cloud account is needed; it serves its own web page.

**Features**
- 8 effects: Rainbow, Rainbow Glitter, Confetti, Sinelon, Juggle, BPM, Fire, Solid Color
- Phone control page: on/off, brightness, speed, color picker, effect buttons
- Wi-Fi setup from your phone (no passwords in the code)
- Remembers your settings after power loss
- Works without Wi-Fi too: the BOOT button changes effects and brightness
- Built-in current limit so it can run safely from a USB charger

## Parts

| Part | Notes |
|---|---|
| Waveshare ESP32-S3-Zero | Any ESP32-S3 board works if you change `DATA_PIN` |
| WS2812B LED strip, 5 V, 60 LEDs/m | The box uses 39 LEDs. Cut only on the copper pads |
| 330 Ω resistor | In line with the data wire |
| 1000 µF capacitor (6.3 V or higher) | Optional but recommended, across 5V/GND at the strip |
| USB-C cable + 5 V USB charger, 2 A or more | Powers everything |
| 3-pin JST connector / hookup wire | Strip to controller |

## Wiring

```
ESP32-S3-Zero          LED strip (start end, where the arrows begin)
-------------          ---------------------------------------------
5V   ----------------  +5V  (red)
GND  ----------------  GND  (white)
GPIO 4 --[330 Ω]-----  DIN  (green)

1000 µF capacitor across +5V and GND at the strip (stripe = GND side)
```

Power the board from a USB charger. The firmware limits total current to 1500 mA (`PSU_MILLIAMPS`) so the USB port and the board aren't overloaded.

> When uploading from a PC, unplug the strip's red 5V wire, or temporarily set `PSU_MILLIAMPS` to 400. A PC USB port usually supplies only about 500 mA.

## Flashing

1. Install the [Arduino IDE](https://www.arduino.cc/en/software).
2. Under **Boards Manager**, install **esp32 by Espressif Systems** (version 3.x).
3. Under **Library Manager**, install **FastLED** (version 3.9 or newer).
4. Open `LightBox/LightBox.ino`.
5. Check the **Settings** section at the top (`NUM_LEDS`, `DATA_PIN`, `PSU_MILLIAMPS`).
6. Choose **Tools → Board → ESP32S3 Dev Module** and set **USB CDC On Boot → Enabled**.
7. Choose the board's COM port and click **Upload**.
   If the upload won't start, hold **BOOT**, tap **RESET**, then let go of BOOT, and try again.

## Wi-Fi setup (one time)

1. Power the light box. On your phone, join the Wi-Fi network **LightBox-Setup**.
2. A setup page opens. If it doesn't, browse to `http://192.168.4.1`.
3. Pick your home Wi-Fi and enter its password. The ESP32 needs a **2.4 GHz** network.
4. The page shows the light box's IP address. Write it down.
5. Switch your phone back to your home Wi-Fi and open **http://lightbox.local** or that IP address.

Tip: add the page to your phone's home screen so it works like an app.

## Controls

**BOOT button**
| Action | Result |
|---|---|
| Tap | Next effect |
| Hold 0.6–5 s | Step brightness |
| Hold > 5 s | Flash red, forget Wi-Fi, restart in setup mode |

**LED status**
- Breathing blue at power-up: connecting to Wi-Fi
- If it can't connect, it opens the `LightBox-Setup` network again

## Troubleshooting

| Problem | Fix |
|---|---|
| Colors are wrong (red shows as green) | Change `COLOR_ORDER` to `RGB` |
| Only the first LED lights, or none do | The data wire must go to the **start** of the strip (the end the arrows point away from) |
| `lightbox.local` doesn't open | Some Android phones don't support `.local` addresses. Use the IP address instead |
| The IP address changed | Look for "lightbox" in your router's device list, or reserve an IP for it in the router |
| Flickering | Add the capacitor, keep the data wire short, and make sure GND is shared |

## Credits

- [FastLED](https://github.com/FastLED/FastLED) library
- The Fire effect is based on Fire2012 by Mark Kriegsman (FastLED examples)

## License

MIT. See [LICENSE](LICENSE).
