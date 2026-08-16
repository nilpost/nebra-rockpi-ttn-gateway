# Changelog

Format loosely follows [Keep a Changelog](https://keepachangelog.com/); versioning is
[SemVer](https://semver.org/)-ish, with `0.x` meaning "not yet field-verified" — see
[Live Testing Still Needed](README.md#live-testing-still-needed).

## [0.1.0] — 2026-08-16

Initial working bring-up. Bench-verified, not yet field-tested.

### Added

- Armbian boots from microSD; original Helium eMMC image left untouched.
- SPI1 enabled (`/dev/spidev1.0`) via overlay + params workaround.
- GPIO power/reset sequencing working: `POWER_EN` held externally via a dedicated
  systemd service, `NRESET` managed internally by `chirpstack-concentratord`.
- `brocaar/lora_gateway` (C driver), `chirpstack-concentratord-sx1301`, and
  `chirpstack-udp-forwarder` all built from source and installed.
- Full TX/RX loopback test passing on real hardware.
- Live connection to TTN's `eu1` cluster confirmed via acknowledged `PULL_DATA` keepalives.
- Registered on the TTN Console, EU868, legacy packet-forwarder mode.
- WiFi fallback configured (WPA3, alongside Ethernet) — not yet verified against a real
  access point.
- Documentation, example configs, systemd units, and diagnostic tooling published.

### Known limitations

- No real-device uplink reception tested yet — only loopback and keepalives.
- Not yet physically deployed at its target location.
- Downlink path not exercised.
- Only a software `reboot` tested; a genuine power-loss cold boot is unverified.

See [Roadmap / TODO](README.md#roadmap--todo) for what's next.
