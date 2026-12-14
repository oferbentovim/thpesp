# THPESP - temperature, humidity and pressure monitor

ESP32-C3 SuperMini with built-in 0.42" OLED + an I2C sensor.
Shows temperature, humidity, pressure and IP on the OLED, and serves a
dashboard with up to 2 years of graphs and a CSV download. Remembers
several WiFi networks.

Built for the **AHT20+BMP280** module; a **BME280** or plain **BMP280** (no
humidity) also works. `H:--` on this module means the AHT20 is not answering.

## 1. Wiring

![Wiring](wiring.png)

| ESP32-C3 pad | Sensor pin |
|--------------|------------|
| 3V3          | VDD        |
| GND          | GND        |
| 6            | SCL        |
| 5            | SDA        |

Module: AHT20+BMP280, pins in order VDD, SDA, GND, SCL. Power it from 3V3 only.

## 2. Arduino IDE settings

Libraries (already installed on this PC): Adafruit BME280, U8g2, WiFiManager.

| Tools menu       | Value                             |
|------------------|-----------------------------------|
| Board            | ESP32C3 Dev Module                |
| USB CDC On Boot  | Enabled                           |
| Partition Scheme | **Huge APP (3MB No OTA/1MB SPIFFS)** |

The partition scheme is required: the program does not fit the default one.

Open `thpesp.ino` and click Upload. If it does not start: hold **BOOT**, tap
**RST**, release **BOOT**. Keep **Erase All Flash Before Sketch Upload**
disabled, or the history and saved WiFi networks are deleted.

## 3. WiFi

First boot:

1. The OLED shows `THPESP-Setup`. Join that network from your phone (no password).
2. Open `http://192.168.4.1` if the page does not open by itself.
3. **Configure WiFi**, choose your network, enter the password, save.

More networks (up to 5 remembered): open the dashboard, **WiFi networks**,
**Add network**. Or type 3 or more of them in `config.h` before uploading.

At power-on the device connects to the strongest network it knows. If it
loses WiFi it keeps trying all of them. If none is found at power-on, the setup
network opens for 3 minutes, then the device keeps measuring offline and keeps
trying. Only 2.4 GHz networks work.

The setup network is open and the dashboard has no password: anyone on your
WiFi can see the readings and change the settings.

## 4. Dashboard

Open the IP shown on the OLED, or `http://thpesp.local/`.
Building more than one? Give each its own `DEVICE_NAME` in `config.h`.

When the temperature leaves the limits, the OLED flashes and the dashboard
shows a warning.

**History:** one reading every 15 minutes (the average of that quarter hour),
kept for 2 years in the board's flash, so it survives power cuts. Choose
**Day / Week / Month / Year / 2 years** above the graphs. **Download CSV (all)**
saves everything, in your local time, for Excel. Times come from the internet:
until the device has been online once after power-on, nothing is recorded.
Gaps in the lines are times the device was off.

`/data` returns JSON (for Home Assistant and similar).

## Troubleshooting

- **"No sensor / check wires"**: check the 4 wires; SDA and SCL may be swapped.
- **Temperature reads high**: the board's heat reaches the sensor. Move the
  sensor further from the board (a few cm of wire), outside any box with it.
- **Pressure differs from the forecast**: set `ALTITUDE_M` in `config.h`.
