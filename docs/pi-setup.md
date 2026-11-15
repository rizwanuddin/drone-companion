# Pi mavlink-router setup

Raspberry Pi Zero 2 W as companion computer for an ArduPilot quad (MicoAir405v2, Copter 4.7.2).
Xbox -> QGroundControl (Mac) --UDP/Wi-Fi--> Pi: mavlink-router --USB--> FC.
Local apps connect to udp://127.0.0.1:14540.

## Layout
- `pi/etc/mavlink-router/main.conf`: router config (copy to `/etc/mavlink-router/`). Set the qgc `Address` to your laptop IP.
- `pi/etc/systemd/system/`: service plus restart override.
- `pi/pi_streamer.py` and `pi/etc/systemd/system/pi-streamer.service`: live camera stream (MJPEG over HTTP, port 8000).
- `tools/`: pymavlink-free MAVLink2 test scripts (sensor health, param read). Run on the Pi with the router up.

## Pi setup notes
Tested on Raspberry Pi OS Lite **64-bit** (Debian 13 trixie, `aarch64`). The Zero 2 W only joins 2.4 GHz Wi-Fi.

Build mavlink-router from source on the Pi (about 10 minutes, `-j2` keeps it inside 512 MB of RAM):
```
sudo apt install -y --no-install-recommends git meson ninja-build pkg-config g++ gcc
git clone --depth 1 --recursive https://github.com/mavlink-router/mavlink-router
cd mavlink-router
meson setup build . --prefix=/usr --buildtype=release -Dsystemdsystemunitdir=/etc/systemd/system
ninja -j2 -C build && sudo ninja -C build install
```
Then install the files under `pi/etc/` (the router config to `/etc/mavlink-router/`, the service and its `override.conf` to `/etc/systemd/system/`) and run `sudo systemctl daemon-reload && sudo systemctl enable --now mavlink-router`.

- `/boot/firmware/config.txt`, under `[all]`: `dtoverlay=dwc2,dr_mode=host`. Without it the legacy dwc_otg driver hung the Pi when the FC enumerated.
- Camera (OV5647): `camera_auto_detect=1` and `dtoverlay=ov5647`. Check with `rpicam-hello --list-cameras`. A glitchy or frozen picture, or "Camera frontend has timed out", points to a loose ribbon cable.
- The router service retries every 3 s until the FC's USB device appears, so it can start with the FC unplugged.

## Camera stream
`pi_streamer.py` runs `rpicam-vid` (MJPEG), splits the byte stream into JPEG frames and serves them with the Python standard library only. Routes: `/` (page), `/stream` (live video), `/frame.jpg` (latest still, for a detector on the Mac).
- Settings via `Environment=` in the service file: `STREAM_W`, `STREAM_H`, `STREAM_FPS`, `STREAM_QUALITY`, `STREAM_PORT`. Default 1280x720 at 30 fps.
- The camera is mounted upside down, so the script passes `--hflip --vflip`.
- The stream has no password; use it on a trusted network only. It holds the camera, so stop the service before running `rpicam-still` by hand.
- Measured on the Zero 2 W: 720p30 holds 30 fps; 1080p30 reached about 19.5 fps over Wi-Fi.

## FC notes
- Copter 4.7.2 needed: QMC5883P compass (I2C 0x2C) is excluded on 1MB boards in 4.5.7/4.6.0.
- GPS connector: GND, 5V, TX3, RX3, SCL, SDA. UART TX/RX crossed, I2C SDA/SCL straight.

## Safety
Props off for every bench test. Nothing here arms the vehicle.
