# Gotchas

Real problems hit while building this, in the order you're likely to hit them. Each is
symptom → cause → fix, so this doubles as something to search when you're stuck.

## SPI overlay doesn't enable with just `overlays=`

**Symptom:** `overlays=rk3399-spi-spidev` in `/boot/armbianEnv.txt`, rebooted, still no
`/dev/spidev1.0`. Checking `/proc/device-tree/spi@ff1d0000/spidev/status` shows `disabled`
even though the overlay clearly loaded (the parent SPI controller node shows `okay`).

**Cause:** on this kernel/Armbian combination, the shipped `rk3399-spi-spidev.dtbo`
overlay's `spidev` child node needs two extra parameters to actually flip its own
`status` to `okay` — the bare `overlays=` line applies the overlay but leaves the device
itself disabled by default. There's also a second, independent issue on this exact board:
the base device tree already declares a `flash@0` node at the same chip-select (0) for an
onboard SPI NOR flash chip — a straight collision if the flash is still present.

**Fix:** add both parameters, not just the overlay name:

```
overlays=rk3399-spi-spidev
param_spidev_spi_bus=1
param_spidev_max_freq=2000000
```

## A chip-version register reads wrong and flaky values

**Symptom:** the SX1301 driver's chip-connect step fails with `NOT EXPECTED CHIP VERSION`
— but the reported value isn't a clean 0x00 (dead bus) or 0xFF (floating line). It's a
real, plausible-looking value like `2`, and it isn't even consistent between runs — one
attempt reads `2`, the next reads `9`, another reads the actually-correct `103` (`0x67`).

**Cause, ruled out one at a time:**

- **Not a wiring/chip-select problem.** A raw `ioctl`-level SPI probe (see [`tools/`](../tools))
  swept clock speed from 125 kHz to 8 MHz reading the same register address — byte-for-byte
  identical results at every speed. Genuine signal-integrity corruption would vary with
  speed; this didn't.
- **Not (necessarily) the wrong expected constant.** A different SX1301-family board (RAK833,
  unrelated project — see the credits in the main README) independently hit the exact same
  anomalous `v2` reading, which pointed toward "some batches genuinely return a different
  hardwired value" — but on this board, a clean reboot later produced the *correct* `103`
  reliably, which ruled that theory back out for this specific hardware.
- **The actual cause:** manual GPIO experimentation during debugging (holding the reset line
  at different values by hand via `gpioset`, power-cycling an enable line by stopping and
  restarting its holding service) left the chip in a state a real boot sequence never
  produces. A genuine `sudo reboot` — exercising the driver's own reset routine, once, in
  the right order — fixed it completely and reproducibly. Further manual toggling after
  that point did **not** reliably fix it again; only a clean reboot did.

**Fix:** if you're debugging this kind of flakiness by hand, the moment your manual
GPIO/register probing produces results that contradict what the real driver's own startup
path produces, stop probing and do a full reboot before drawing any conclusions from
further manual attempts. The manual attempts themselves become the confound.

## `pkill -f <pattern>` can kill the SSH session it was typed in

**Symptom:** run `pkill -f "some-label"` over SSH to clean up a background process; the
SSH connection itself drops (exit 255) before you can confirm the target died.

**Cause:** `pkill -f` matches against the **full command line** of every process — and the
pattern you just typed is, by construction, present in the command line of the `pkill`
invocation itself (or its parent shell, if run inside a larger `bash -c "..."` payload).
It ends up matching and killing its own session.

**Fix:** find the exact PID first (`pgrep -f "pattern"`), then kill by PID number — don't
re-match a pattern that could plausibly appear in the invoking command's own text.

## A remote install outlives its own timeout and races a retry

**Symptom:** a long-running remote command (a `rustup` install, a big `cargo build`) times
out or the SSH client disconnects. Re-running it produces confusing, inconsistent failures
— e.g. `rustup` reporting a corrupted "missing manifest" on a fresh install.

**Cause:** the client-side timeout doesn't necessarily stop the remote process. It can
keep running, orphaned, on the server. A retry now runs **concurrently** with the still-alive
original, and both processes touching the same install directory corrupt each other's
output.

**Fix:** before retrying, check the remote process list first (`ps aux | grep <tool>`).
If the original is still running, either wait for it or kill it by exact PID before
retrying — never assume a client-side timeout means the remote side stopped too. For
anything expected to run long, launch it detached from the start:

```bash
nohup long-command > out.log 2>&1 & echo "PID: $!"; disown
```

## macOS reformats a freshly-written SD card on reinsertion

**Symptom:** `dd` an Armbian image to a microSD card, verify it looks correct, eject,
physically reinsert the same card — now it shows as one giant `FAT32` partition named
`UNTITLED`, spanning the whole card. The write appears to have vanished.

**Cause:** macOS can't read ext4. On reinsertion it offers to "Initialize" the
"unreadable" disk — and if that gets clicked instead of "Ignore," it erases and reformats
the whole card. The original write was fine; something reformatted it afterward.

**Fix:** redo the write. This time, verify with `diskutil list` immediately after writing,
*before* ejecting — no need to reinsert to check. If macOS ever shows an "unreadable disk"
dialog for this card, click **Ignore**, never Initialize.

## LoRaWAN TX in Japan needs an FPGA and Giteki certification

**Symptom:** planning to run this gateway's transmit side in Japan, and every AS923
frequency plan TTN offers for Japan requires LBT (Listen-Before-Talk) — not obviously a
blocker on its own.

**Cause — two independent requirements:**

1. **Hardware.** LBT on classic SX1301 reference designs is implemented in the
   concentrator's FPGA. A board without one (confirmed via its own driver logs — `no FPGA
   detected`) simply cannot do LBT, regardless of software configuration.
2. **Regulatory.** Japan requires Giteki (技適) certification for *transmitting* radio
   equipment specifically — confirmed directly from Japan's MIC (総務省) radio-law portal.
   Receive-only equipment is outside that requirement entirely.

There is an official MIC exemption process for temporary experimental use of
non-certified equipment that explicitly covers 920 MHz LPWA (ARIB STD-T108), usable by
individuals via online notification — but it only waives the certification requirement.
The equipment still has to meet the actual technical standard (LBT) during operation, so
it doesn't help hardware that lacks the FPGA to do LBT at all.

**Fix:** for this hardware specifically, **receive-only operation** in Japan needs neither
LBT nor Giteki, and still contributes real coverage to the network. Full bidirectional
operation would need genuinely different, Giteki-certified, LBT-capable hardware.
