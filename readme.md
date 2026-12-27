# SwitchBot BLE / Network Hub

This code is written for ESP32 Arduino compatible boards and provides a network interface to the SwitchBot BLE devices, e.g. it is a hub.

It is primarily targetted to work with the **Athom Homey** and the **SwitchBot** app, but the interface is based on REST so could be used with any network controller that has code adapted for it.

When used with the Homey SwitchBot app (available in the Athom Homey store), the discovery is completely automatic via UDP Multicast messages.
the Homey app can supptort multiple hubs on a LAN so they can be place within range of the BLE device.
If two hubs are within range of one BLE device then Homey choses the on that has the best signal strength to send commands.

When adding devices to Homey, the hub provides a list of BLE devices that it has detected so that you can add devices that are not normally within range of Homey.

Curtain 4 and Lock, Lock Pro, Lock Ultra, Lock Ultra Max and Lock Vision Pro advertisements are supported by the updated Homey app. The encrypted relay keeps the BLE connection open while Homey creates encrypted commands and verifies GCM responses. SwitchBot account tokens and communication keys remain on Homey; they are not sent to or stored on the ESP32. The relay uses the existing unauthenticated HTTP interface, so use it only on a trusted LAN: other LAN devices can observe or interfere with relay traffic. Update both the ESP32 firmware and Homey app. Hardware testing is required for each device model.

Lock Ultra Max discovery also recognizes FD3D product IDs at the end of service data, with or without one trailing byte. These additional layouts have been tested with synthetic advertisements and still require hardware verification.

The hub constantly scans the BLE frequencies to provide continuous status updates of the BLE devicess and posts any changes back to Homey.

The 2 boards that I have tested are from Amazon:

* MakerHawk ESP32 Module OLED Display WiFi Development Board WIFI Kit 32 Low Power Consumption 240 MHZ Dual Core with CP2012 Chip 0.96inch Display for Arduino Nodemcu
by seamuing
Learn more: <https://www.amazon.co.uk/dp/B076P8GRWV/ref=cm_sw_em_r_mt_dp_EHPV76ACPSF8JHC9J1VA?_encoding=UTF8&psc=1>

* 3 pack ESP32 ESP-32S Development Board 2.4 GHz Dual Core WLAN WiFi + Bluetooth 2-In-1 Microcontroller ESP-WROOM-32 Chip CP2102 for Arduino
by AiTrip Eu
Learn more: <https://www.amazon.co.uk/dp/B08DR5T897/ref=cm_sw_em_r_mt_dp_1JMZDAYK05AJWEYVM1HS?_encoding=UTF8&psc=1>

### Other candidates (not tested)

These board types match a firmware build target, but have not been hardware-tested with this project. Check the exact listing variant before buying:

* ESP32 DevKit board with an ESP-WROOM-32 module and at least 4 MB flash. Use the standard ESP32 firmware.
  Amazon search: <https://www.amazon.co.uk/s?k=ESP32+DevKit+V1+ESP-WROOM-32+4MB>
* ESP32-S3 development board with at least 4 MB flash. Use the ESP32-S3 firmware.
  Amazon search: <https://www.amazon.co.uk/s?k=ESP32-S3+development+board+4MB+flash>

The firmware needs 2.4 GHz Wi-Fi and Bluetooth LE. PSRAM is not required. Avoid ESP32-S2 boards because the S2 does not include Bluetooth.

## Installation Method 1 via the Arduino IDE

1. Download the code from this repository and unzip it to a local folder on your computer.
2. In the Arduino IDE you need to set the following links in Fie - Preferences - Additional Boards Maneger URLs:

    ```html
    https://dl.espressif.com/dl/package_esp32_index.json
    http://arduino.esp8266.com/stable/package_esp8266com_index.json
    https://raw.githubusercontent.com/espressif/arduino-esp32/gh-pages/package_esp32_index.json
    https://raw.githubusercontent.com/espressif/arduino-esp32/gh-pages/package_esp32_dev_index.json

    ```

3. In the Tools - Boards manager select the esp32 by Espressif Systems v 1.0.4
4. Then select the board type as ESP32 Arduino - ESP32 Dev Module.
5. Next, change the Tools - Partion Scheme to Minimal SPIFFS (1.9MB App with OTA/190KB SPIFFS ). This allows the programs size to fit on the board plus leave room for the bootloader.
6. You will need to install the following libraries into your system from the Sketch - Include Library menu:

    ```html
    ArduinoJson by Benoit Blanchon version 7.4.2
    NimBLE-Arduino by h2zero version 2.3.7
    ESPAsyncHTTPUpdateServer 2.0.0
    ESP Async WebServer 3.9.4
    AsyncTCP version 3.4.10
    ```

7. Install the follwing packages from the internet:

   ```html
    ESPAsyncWiFiManager from https://github.com/alanswx/ESPAsyncWiFiManager
   ```

8. Connect the board to you computer via USB and select the Port on the Tools menu.

9. Build and download the code to the board.

## Installation Method 2 via the Flash downloader

**Note:** there are now two binaries, one for the ESP32 and the other is for the ESP32-S3

1. Download the SwitchBotBLEHub.ino.merged.bin file from the build/esp32.esp32.esp32 folder or the esp32.esp32.esp32s3 folder

2. Download the Flash Downloads Tool from <https://www.espressif.com/en/support/download/other-tools>

3. Connect the board to  you computer via USB

4. Unpack the zip file and run the flash_download_tool_3.9.7.exe

5. Add the SwitchBotBLEHub.ino.merged.bin to the first line of the top section

6. Set the value of the right hand field to 0x0

7. Make sure the check box to the left of the filename in ticked.

8. Set the SPI SPEED to 80MHz

9. Set the SPI MODE to QIO

10. Select the COM port of the ESP32 device

11. Set the BAUD to 921600

12. Click on start

13. When the status shows FINISH cycle the power on the ESP32.

## Connecting the ESP32 to your WiFi

1. If the device hasn't ben connected to your WiFi already then connect to the SwitchBot_ESP32 Access Point.
   Note: it might take a minute for the ESP bootloader to start up for the first time and appear as a WiFi hotspot.

2. If you don't get a join network pop-up then use a browser to open any web page (it should redirect) or connect to 192.168.4.1.

3. Choose one of the detected access points and enter the password, then click save.

4. The hub will try to connect to your WiFi and then start working. If the connection fails, reconnect to the AP and reconfigure.

Once the board is up and running, take it to a location that is withing range of the SwitchBot device(s) and connect it to a USB PSU. It should detect the BLE devices within a few seconds.

BLE commands and outbound callbacks run sequentially in the Arduino loop to avoid
an additional task stack and overlapping maintenance/network allocations. BLE
connection retries can delay loop maintenance. Device callbacks are deferred when
network heap headroom is low; pending device changes are retained.

## Updating the firmware OTA

The board also supports Over The Air updates so future updates can be sent directly to the board.

On Windows, the VS Code firmware export tasks store intermediate build files under `%LOCALAPPDATA%\SwitchBotBLEHub\build` to avoid OneDrive sync errors. The exported firmware remains in the `build` folders.

Download the SwitchBotBLEHub.ino.bin file from <https://github.com/AdyRock/SwitchBotBLEHub/tree/master/build/esp32.esp32.esp32> or <https://github.com/AdyRock/SwitchBotBLEHub/tree/master/build/esp32.esp32.esp32s3>

Open a browser on a computer connected to the same network as the board. Navigate to http://board_ip_address/update

Select the Firmware option and then choose the SwitchBotBLEHub.ino.bin file you downloaded.
The file download should start straight away.

## Host-side unit tests

With a C++17 compiler installed, run these commands from the sketch directory:

```powershell
g++ -std=c++17 -I tests BLE_Device.cpp tests\ble_device_test.cpp -o ble_device_test.exe
.\ble_device_test.exe
```

These tests cover BLE parsing, changed-device reporting, callback expiry, and the command queue. They do not require an ESP32.

## Changelog

### 2.20

* Protected shared BLE device state and command queues with recursive mutexes, replacing the unsafe JSON serialization spin guard.
* Rejected API POST bodies larger than 4096 bytes before allocating their buffers.
* Replaced deprecated string copies with bounded copies and rejected oversized device MAC addresses.
* Served embedded web pages directly from flash and limited Homey page transfers to 1024-byte chunks to reduce heap pressure.
* Added Homey monitor request timeouts and error reporting, and paused sequence polling while loading monitor data or when the page is hidden.
* Deferred outbound device callbacks when network heap headroom is low, preserving pending device changes.
* Added focused host tests for string truncation and oversized MAC addresses. Both ESP32 and ESP32-S3 firmware builds passed; hardware testing showed improved stability while switching web pages and controlling an encrypted lock.

### 2.19

* Improved Lock Ultra Max discovery for additional FD3D advertisement layouts. Hardware verification is still required.
