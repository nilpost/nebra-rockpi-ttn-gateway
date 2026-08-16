# Nebra Rock Pi → The Things Network Gateway

Repurposing an old **Nebra Indoor Helium Miner** (Radxa Rock Pi 4B + SX1301 LoRa
concentrator) into a standalone gateway on **The Things Network (TTN) Community Network**
— no Helium software, no private LoRaWAN network server, just a lightweight packet
forwarder talking straight to TTN.

**Status:** `v0.1.0` — hardware and software fully working on the bench (real TX/RX
loopback confirmed, live UDP link to TTN confirmed). **Not yet field-tested** — see
[Live Testing Still Needed](#live-testing-still-needed) before you trust this as a
finished build.

---

## Table of contents

- [Why this exists](#why-this-exists)
- [What's achieved](#whats-achieved)
- [Hardware](#hardware)
- [System architecture](#system-architecture)
- [Software stack](#software-stack)
- [Setup](#setup)
- [Configuration](#configuration)
- [Regional notes](#regional-notes)
- [Live testing still needed](#live-testing-still-needed)
- [Roadmap / TODO](#roadmap--todo)
- [Version history](#version-history)
- [Credits and sources](#credits-and-sources)
- [License](#license)

---

## Why this exists

Nebra sold Rock Pi–based indoor hotspots for the Helium Network. Helium's IoT/LoRaWAN
side has wound down for most hobbyist purposes, but the hardware underneath — a Rock Pi 4B
single-board computer plus a genuine Semtech SX1301 LoRa concentrator — is a perfectly
capable LoRaWAN gateway. This repo documents turning one of those miners back into general
-purpose LoRaWAN infrastructure, joining TTN's Community Network directly instead of
running a private network server.

If you have one of these sitting in a drawer, this is a full, working path to bring it
back to life as a real gateway — including the non-obvious bring-up problems that don't
show up until you actually try it on this exact hardware/kernel combination.

## What's achieved

- Original Helium eMMC image is **untouched** — the gateway boots from a microSD card;
  pulling the card reverts the board to a stock Helium miner at any time.
- SPI and GPIO reset/power sequencing both working reliably from a clean boot.
- The concentrator's SX1301 chip fully initializes, calibrates, and passes a genuine
  **TX → RX loopback test** (a locally transmitted packet is received back with strong
  RSSI/SNR) using the reference HAL's own test utility.
- `chirpstack-concentratord-sx1301` and `chirpstack-udp-forwarder` both built from source
  and running as `systemd` services, confirmed stable across a real reboot and over 24+
  hours of continuous uptime.
- Live UDP link to TTN's `eu1` cluster confirmed — the gateway sends `PULL_DATA` keepalives
  and TTN acknowledges every one.
- Registered on the TTN Console (EU868, legacy packet-forwarder mode).
- WiFi configured as a fallback network alongside Ethernet (config is correct; actual
  association is unverified — see [Live Testing Still Needed](#live-testing-still-needed)).

## Hardware

| Component | Detail |
|---|---|
| SBC | Radxa Rock Pi 4B (RK3399), as shipped in the Nebra Indoor miner |
| Concentrator | Maxiiot GL5712-UX mini-PCIe card — Semtech SX1301 + 2× SX1257 |
| HAT | Nebra Indoor LoRa HAT (Pi Supply design lineage) |
| Storage | microSD (boot/OS) — the original eMMC Helium image is left in place |
| Known quirk | These boards shipped with an onboard SPI NOR flash chip (`XT25F32BWIG`)
  that was **physically removed** in a Nebra product recall. The unterminated stub traces
  it left behind share the same SPI bus as the concentrator, and cause signal-integrity
  problems above ~2 MHz — see [Configuration](#configuration). |

No soldering or hardware modification required — everything here is OS/software level.

## System architecture

```mermaid
flowchart LR
    subgraph RF["RF side"]
        ED[LoRaWAN end devices]
    end

    subgraph Board["Rock Pi 4B"]
        SX1301["SX1301 concentrator\n(SPI, /dev/spidev1.0)"]
        GPIO["GPIO\nPOWER_EN + NRESET\n(gpiochip4)"]
        CD["chirpstack-concentratord-sx1301\n(HAL daemon)"]
        ZMQ[("ZeroMQ IPC\nipc:///tmp/concentratord_*")]
        UDP["chirpstack-udp-forwarder\n(Semtech UDP protocol)"]
    end

    subgraph TTN["The Things Network"]
        EU1["eu1.cloud.thethings.network:1700"]
        Console["TTN Console\n(gateway registration)"]
        App[Your TTN Application]
    end

    ED -- "LoRa RF" --> SX1301
    GPIO -. "power + reset sequencing" .-> SX1301
    SX1301 -- SPI --> CD
    CD -- publishes events / accepts commands --> ZMQ
    ZMQ --> UDP
    UDP -- "UDP 1700\n(Semtech packet-forwarder protocol)" --> EU1
    EU1 --- Console
    EU1 --> App
```

Three `systemd` services, started in dependency order:

1. **`lora-power-en.service`** — holds `POWER_EN` (GPIO4 line 3) high via `gpioset
   --daemonize`. Must be up before the next service starts.
2. **`chirpstack-concentratord.service`** — the HAL daemon. Owns the SPI device and
   manages `NRESET` (GPIO4 line 22) internally via the `pi_supply_lora_gateway_hat`
   vendor profile. Exposes a local ZeroMQ event/command API.
3. **`chirpstack-udp-forwarder.service`** — bridges the concentratord ZeroMQ API to the
   classic Semtech UDP packet-forwarder protocol, pointed at TTN.

No network server, database, or message broker on the box — this gateway is a dumb,
stateless relay by design. See [Software Stack](#software-stack) for why.

## Software stack

| Layer | What | Why |
|---|---|---|
| OS | Armbian (Debian 13 Trixie), community `Rockpi-4b` build, kernel 6.18.x | Boots this board's RK3399 cleanly; the `Rockpi-4b-plus` variant exists too but this hardware is a plain 4B |
| Concentrator HAL | [`chirpstack-concentratord-sx1301`](https://github.com/chirpstack/chirpstack-concentratord) | Modern `gpiocdev`-based GPIO handling — the classic Semtech reference driver's GPIO reset script depends on `/sys/class/gpio`, which no longer exists in current kernels |
| C driver backing the HAL | [`brocaar/lora_gateway`](https://github.com/brocaar/lora_gateway) (tag `v5.0.1r4`) | What `chirpstack-concentratord-sx1301`'s Rust `bindgen` layer links against |
| TTN bridge | [`chirpstack-udp-forwarder`](https://github.com/chirpstack/chirpstack-udp-forwarder) | Speaks plain Semtech UDP — exactly what TTN's legacy-packet-forwarder registration expects, no extra bridging needed |

**Deliberately not used:** the full ChirpStack Network Server stack (PostgreSQL, Redis,
Mosquitto, ChirpStack server + web UI). That solves a different problem — running a
private LoRaWAN network — than "join the TTN Community Network," and would be unnecessary
weight on a 2 GB board doing one job.

Build dependencies: `build-essential git curl pkg-config libzmq3-dev libssl-dev clang
cmake protobuf-compiler libprotobuf-dev`, plus a Rust toolchain via
[rustup](https://rustup.rs). No prebuilt ARM64 binaries existed for either ChirpStack
component at build time, so both are compiled on-device.

## Setup

Full step-by-step instructions: [`docs/SETUP.md`](docs/SETUP.md).

Short version:

1. Flash Armbian to a microSD card, boot the board from it (eMMC is left alone).
2. Enable SPI: add `overlays=rk3399-spi-spidev`, `param_spidev_spi_bus=1`, and
   `param_spidev_max_freq=2000000` to `/boot/armbianEnv.txt`, then reboot. The bare
   `overlays=` line alone leaves the device disabled — see
   [`docs/GOTCHAS.md`](docs/GOTCHAS.md#spi-overlay-doesnt-enable-with-just-overlays).
3. Install build dependencies and Rust, build `brocaar/lora_gateway` (the C driver) and
   install it to `/usr/local/{include,lib}` as `libloragw-sx1301`.
4. Build `chirpstack-concentratord-sx1301` and `chirpstack-udp-forwarder` from source.
5. Install the config files from [`config/`](config) and the service units from
   [`systemd/`](systemd), adjusted for your hardware's SPI bus / GPIO chip and your
   region's frequency plan.
6. Register the gateway on the [TTN Console](https://console.cloud.thethings.network) —
   pick the cluster matching your region (`eu1`, `nam1`, `au1`, …), check "I'm using the
   legacy packet forwarder," and use your gateway's EUI (derived from its Ethernet MAC —
   see [`docs/SETUP.md`](docs/SETUP.md#deriving-a-gateway-eui)).

## Configuration

Example configs are in [`config/`](config) — copy and adjust:

- [`config/concentratord.toml.example`](config/concentratord.toml.example) — region,
  channel plan, SPI device path, GPIO reset chip/pin.
- [`config/chirpstack-udp-forwarder.toml.example`](config/chirpstack-udp-forwarder.toml.example)
  — TTN server address and port.

The two settings most likely to need changing for *your* board:

- **`sx1301_reset_chip` / `sx1301_reset_pin`** — this build uses `/dev/gpiochip4` line
  `22`, matching the `pi_supply_lora_gateway_hat` vendor profile (the same physical HAT
  design Nebra used). Confirm with `gpioinfo` on your own board; GPIO bank numbering can
  differ across Rock Pi 4 revisions.
- **`param_spidev_max_freq`** — set to `2000000` (2 MHz) here specifically because of the
  recalled-flash signal-integrity issue described in [Hardware](#hardware). If your board
  never had that flash chip, a higher speed may work fine.

## Regional notes

- **EU868** — this build's actual configuration. Standard 8-channel TTN plan, no special
  regulatory hurdles for a hobbyist gateway.
- **Japan (AS923)** — investigated for this project before the target deployment location
  changed. Two separate hard blockers for legal transmit operation, documented in full in
  [`docs/GOTCHAS.md`](docs/GOTCHAS.md#lorawan-tx-in-japan-needs-an-fpga-and-giteki-certification):
  Japan's 920 MHz band mandates Listen-Before-Talk, which needs an FPGA this concentrator
  doesn't have; and transmitting equipment needs Giteki (技適) certification, which this
  hardware doesn't carry. **Receive-only operation sidesteps both** and needs neither —
  worth knowing if you're considering this hardware for a Japan deployment.
- **Other regions** — TTN's own [frequency-plans repo](https://github.com/TheThingsNetwork/lorawan-frequency-plans)
  is the source of truth for channel plans and any LBT/duty-cycle requirements.

## Live testing still needed

This build is verified **on the bench, at short range, via loopback and keepalives only.**
The following have **not** been done yet and should not be assumed to work until they are:

- [ ] **Real-world RF range** — actual reception of uplinks from an independent LoRaWAN end
  device, at realistic distance, has not been tested. Loopback confirms the radio works;
  it does not confirm usable range or antenna performance in the field.
- [ ] **Physical deployment** — this gateway is destined for Barcelona, Spain; it has not
  yet been physically installed there. Config is set for that destination but nothing has
  been verified in that location.
- [ ] **WiFi association** — the WiFi fallback config is syntactically correct and the
  interface comes up and scans, but it has never actually associated with its target
  access point (out of range during development). Confirm on first boot at the deployment
  site.
- [ ] **Cold boot from real power loss** — only a software `reboot` has been tested. Full
  power-cycle behavior (mains power actually removed and restored) is unverified.
- [ ] **TTN downlink path** — uplinks are confirmed reaching TTN; downlink scheduling
  through this gateway to a real device has not been exercised.

Treat this as a working prototype, not a field-proven deployment, until these are checked
off.

## Roadmap / TODO

- [ ] Verify real-device uplink reception once deployed
- [ ] Verify WiFi association at the deployment site; drop back to Ethernet-only config if
  it turns out not to be needed
- [ ] Test and document actual downlink behavior
- [ ] Confirm boot reliability across a genuine power loss, not just `reboot`
- [ ] Package the build steps as a single setup script rather than manual steps in
  `docs/SETUP.md`
- [ ] Second unit, same hardware family, planned for a separate deployment — fold back any
  new findings from that build into this repo
- [ ] Consider Basic Station support as an alternative to the legacy UDP forwarder, if TTN
  deprecates UDP for new gateways

## Version history

See [`CHANGELOG.md`](CHANGELOG.md).

## Credits and sources

This build stands entirely on other people's work:

- **[ChirpStack](https://www.chirpstack.io/)** (Orne Brocaar and contributors) —
  `chirpstack-concentratord` and `chirpstack-udp-forwarder`, the two components actually
  running this gateway.
- **[brocaar/lora_gateway](https://github.com/brocaar/lora_gateway)** — the maintained C
  HAL that `chirpstack-concentratord-sx1301` links against; itself a fork of Semtech's
  original [`Lora-net/lora_gateway`](https://github.com/Lora-net/lora_gateway).
- **[Armbian](https://www.armbian.com/)** — the OS this all runs on.
- **[The Things Network](https://www.thethingsnetwork.org/)** — the community network this
  gateway joins, and the source of the [LoRaWAN frequency plans](https://github.com/TheThingsNetwork/lorawan-frequency-plans)
  used here.
- A [TTN forum writeup](https://www.thethingsnetwork.org/forum/t/chirp-stack-gateway-rock-pi-4b-nebra-lora-hat-gl5712-ux-sx1301-sx1302-working-on-armbian-trixie-setup-script-full-writeup/73706)
  covering the same Nebra/Rock Pi/GL5712-UX hardware for a private ChirpStack deployment —
  useful pointers on the SPI overlay problem and GPIO pin mapping, even though this repo
  takes a different (TTN-direct) software path.
- A [TTN forum thread on RAK833 "not expected chip version"](https://www.thethingsnetwork.org/forum/t/rak833-not-expected-chip-version/19936)
  — independent confirmation that the same anomalous SX1301 version-register reading shows
  up on other SX1301-family hardware too, which was the key clue in this build's hardest
  debugging session (see [`docs/GOTCHAS.md`](docs/GOTCHAS.md)).
- **Nebra** and **Pi Supply** — original hardware design.
- **Maxiiot** — manufacturer of the GL5712-UX concentrator module.

## License

[MIT](LICENSE) for everything in this repository. The software this repo builds against
(ChirpStack, `brocaar/lora_gateway`, Armbian) carries its own upstream licenses — check
each project for details.
