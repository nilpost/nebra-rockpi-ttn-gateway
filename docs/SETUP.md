# Setup

Full walkthrough for bringing a Nebra Rock Pi (or similar Rock Pi 4B + SX1301 mini-PCIe
concentrator) up as a TTN gateway. Assumes a Mac or Linux host for flashing the SD card
and SSH access to the board afterward; all board-side commands run directly on the Rock
Pi.

## 1. Flash Armbian

Download the **Rockpi-4b** (plain 4B — check your board's silkscreen) minimal image from
[armbian.com/rockpi4](https://www.armbian.com/rockpi4/), Debian 13 (Trixie), then write it
to a microSD card:

```bash
xz -dc Armbian_*_Rockpi-4b_trixie_*_minimal.img.xz | sudo dd of=/dev/rdiskN bs=4m
```

Use the **raw** disk device (`/dev/rdiskN` on macOS, not `/dev/diskN`) for speed. Verify
`diskutil list` / `lsblk` shows a `Linux`-type partition before ejecting — see
[`docs/GOTCHAS.md`](GOTCHAS.md#macos-reformats-a-freshly-written-sd-card-on-reinsertion)
for a real failure mode here.

Insert the card, connect Ethernet, power on. First boot forces a root password change and
new-user creation over SSH (default root password `1234` on Armbian images).

## 2. Enable SPI

The Nebra HAT's concentrator talks over SPI1. On this kernel, the bare overlay line is not
enough — add all three of these to `/boot/armbianEnv.txt`:

```
overlays=rk3399-spi-spidev
param_spidev_spi_bus=1
param_spidev_max_freq=2000000
```

Reboot, then confirm:

```bash
ls -la /dev/spidev1.0
```

If it's missing, see [`docs/GOTCHAS.md`](GOTCHAS.md#spi-overlay-doesnt-enable-with-just-overlays).

The `2000000` (2 MHz) speed cap is specific to Nebra's hardware — see
[Hardware](../README.md#hardware) for why. If your board doesn't have the recalled onboard
flash chip, a higher speed may work; test empirically rather than assuming.

## 3. Install build dependencies

```bash
sudo apt update && sudo apt install -y \
  build-essential git curl pkg-config \
  libzmq3-dev libssl-dev clang cmake \
  protobuf-compiler libprotobuf-dev
```

`protobuf-compiler` alone is not sufficient — `libprotobuf-dev` provides the well-known
`.proto` includes (`google/protobuf/timestamp.proto` etc.) that `chirpstack_api`'s build
script needs. Missing it produces a `File not found` error deep in the Rust build; install
both up front.

Install Rust via [rustup](https://rustup.rs):

```bash
curl --proto '=https' --tlsv1.2 -sSf https://sh.rustup.rs | sh -s -- -y --default-toolchain stable
```

On a small board, if this seems to hang or the shell disconnects mid-install, do **not**
immediately re-run it — check whether the original process is still alive first. See
[`docs/GOTCHAS.md`](GOTCHAS.md#a-remote-install-outlives-its-own-timeout-and-races-a-retry).

A 2 GB board may need a swapfile for later build steps (one dependency's release profile
uses full LTO, which is memory-hungry to link):

```bash
sudo fallocate -l 2G /swapfile
sudo chmod 600 /swapfile
sudo mkswap /swapfile
sudo swapon /swapfile
echo '/swapfile none swap sw 0 0' | sudo tee -a /etc/fstab
```

## 4. Build the C concentrator driver

`chirpstack-concentratord-sx1301`'s Rust layer links against a native C library it expects
to find already installed as `libloragw-sx1301`. Build it from
[`brocaar/lora_gateway`](https://github.com/brocaar/lora_gateway):

```bash
git clone --depth 1 --branch v5.0.1r4 https://github.com/brocaar/lora_gateway.git
cd lora_gateway
make
```

Install it (symlinks, not copies — keeps it easy to rebuild in place):

```bash
sudo mkdir -p /usr/local/include /usr/local/lib
sudo ln -sfn "$(pwd)/libloragw/inc" /usr/local/include/libloragw-sx1301
sudo ln -sf "$(pwd)/libloragw/libloragw.a" /usr/local/lib/libloragw-sx1301.a
```

If you need to debug SPI/register communication with this hardware directly (see
[`docs/GOTCHAS.md`](GOTCHAS.md#a-chip-version-register-reads-wrong-and-flaky-values) for
why you might), the [`tools/`](../tools) directory in this repo has minimal raw-`ioctl` SPI
probes that bypass the whole driver stack.

## 5. Build the two ChirpStack components

No prebuilt ARM64 binaries existed for either at the time of this build — build both from
source:

```bash
git clone --depth 1 --branch v4.7.1 https://github.com/chirpstack/chirpstack-concentratord.git
cd chirpstack-concentratord
cargo build --release -p chirpstack-concentratord-sx1301
sudo cp target/release/chirpstack-concentratord-sx1301 /usr/local/bin/
cd ..

git clone --depth 1 --branch v4.3.0 https://github.com/chirpstack/chirpstack-udp-forwarder.git
cd chirpstack-udp-forwarder
cargo build --release
sudo cp target/release/chirpstack-udp-forwarder /usr/local/bin/
```

## 6. Configure

Copy the example configs from [`config/`](../config) into place and edit them:

```bash
sudo mkdir -p /etc/chirpstack-concentratord /etc/chirpstack-udp-forwarder
sudo cp config/concentratord.toml.example /etc/chirpstack-concentratord/concentratord.toml
sudo cp config/chirpstack-udp-forwarder.toml.example /etc/chirpstack-udp-forwarder/chirpstack-udp-forwarder.toml
```

Fields you must change — see inline comments in the example files:

- `gateway_id` in `concentratord.toml` — see [Deriving a Gateway EUI](#deriving-a-gateway-eui) below.
- `region` and the `[gateway.concentrator]` channel block — match your deployment region's
  frequency plan.
- `sx1301_reset_chip` / `sx1301_reset_pin` — confirm against your own board with
  `sudo gpioinfo -c gpiochip4` (or whichever chip your GPIO bank turns out to be — verify,
  don't assume it matches this build).
- `server` in `chirpstack-udp-forwarder.toml` — the TTN cluster matching your region
  (`eu1.cloud.thethings.network`, `nam1.cloud.thethings.network`, `au1.cloud.thethings.network`, …).

### Deriving a Gateway EUI

This hardware has no factory-assigned LoRaWAN EUI. The common convention is to derive one
from the board's Ethernet MAC address by inserting `FFFE` in the middle:

```
MAC:  aa:bb:cc:dd:ee:ff
EUI:  aabbccFFFEddeeff
```

Get the MAC with `ip link show end0` (or whatever your primary interface is named), then
write the 16-hex-character result (no separators, lowercase in the config file) as
`gateway_id`.

## 7. Install the systemd services

```bash
sudo cp systemd/*.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now lora-power-en.service
sudo systemctl enable --now chirpstack-concentratord.service
sudo systemctl enable --now chirpstack-udp-forwarder.service
```

Check status and logs:

```bash
sudo systemctl status lora-power-en chirpstack-concentratord chirpstack-udp-forwarder
sudo journalctl -u chirpstack-concentratord -u chirpstack-udp-forwarder -f
```

You should see `PULL_DATA acknowledged` lines in the udp-forwarder log within seconds of
startup — that's the gateway successfully talking to TTN.

## 8. Register on TTN

Go to the [TTN Console](https://console.cloud.thethings.network), pick the cluster
matching your `server` setting above, and register a gateway with:

- **Gateway EUI**: from step 6
- **"I'm using the legacy packet forwarder"**: checked
- **Frequency plan**: matching your region and `concentratord.toml` channel config
- **Require authenticated connection**: unchecked (that's for Basic Station; this build
  uses the legacy UDP forwarder)

If the gateway was already sending keepalives before registration, it should show as
connected almost immediately after saving.
