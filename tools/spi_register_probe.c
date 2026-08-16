/*
 * spi_register_probe.c — minimal raw SPI register probe for SX1301-style concentrators.
 *
 * Bypasses the whole HAL/driver stack and talks straight to /dev/spidevX.Y via the Linux
 * spidev ioctl interface. Useful when a higher-level driver reports a wrong/flaky register
 * value and you need to rule out (or confirm) signal integrity, wrong chip-select, or a
 * genuinely wrong constant — see docs/GOTCHAS.md for the debugging session this came out
 * of.
 *
 * SX1301 register read protocol: send {address (bit 7 = 0 for read), dummy byte}, the
 * second returned byte is the register's content. This matches loragw_reg.c's struct
 * lgw_reg_s { page, addr, offs, sign, leng, rdon, dflt } — `addr` is the value to pass here.
 *
 * Build:  gcc -O2 -o spi_register_probe spi_register_probe.c
 * Usage:  spi_register_probe <device> <speed_hz> <reg_addr> [reg_addr ...]
 * Example: sweep a register across every speed from 125kHz to 8MHz:
 *   for s in 125000 250000 500000 1000000 2000000 4000000 8000000; do
 *     ./spi_register_probe /dev/spidev1.0 $s 1   # 1 = SX1301 VERSION register address
 *   done
 */

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <linux/spi/spidev.h>

static int read_register(int fd, uint32_t speed_hz, uint8_t addr, uint8_t *out) {
    uint8_t tx[2] = {(uint8_t)(addr & 0x7F), 0x00};
    uint8_t rx[2] = {0};
    struct spi_ioc_transfer tr = {
        .tx_buf = (unsigned long)tx,
        .rx_buf = (unsigned long)rx,
        .len = 2,
        .speed_hz = speed_hz,
        .bits_per_word = 8,
    };
    if (ioctl(fd, SPI_IOC_MESSAGE(1), &tr) < 0) return -1;
    *out = rx[1];
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 4) {
        fprintf(stderr, "usage: %s <device> <speed_hz> <reg_addr> [reg_addr ...]\n", argv[0]);
        return 1;
    }

    const char *dev = argv[1];
    uint32_t speed = (uint32_t)strtoul(argv[2], NULL, 0);

    int fd = open(dev, O_RDWR);
    if (fd < 0) { perror("open"); return 1; }

    uint8_t mode = SPI_MODE_0; /* SX1301 requires SPI mode 0 (CPOL=0, CPHA=0) */
    uint8_t bits = 8;
    ioctl(fd, SPI_IOC_WR_MODE, &mode);
    ioctl(fd, SPI_IOC_WR_BITS_PER_WORD, &bits);
    ioctl(fd, SPI_IOC_WR_MAX_SPEED_HZ, &speed);

    for (int i = 3; i < argc; i++) {
        uint8_t addr = (uint8_t)strtoul(argv[i], NULL, 0);
        uint8_t val = 0;
        if (read_register(fd, speed, addr, &val) < 0) {
            fprintf(stderr, "%s speed=%u addr=0x%02x -> read failed\n", dev, speed, addr);
            continue;
        }
        printf("%s speed=%u addr=0x%02x -> 0x%02x (%u)\n", dev, speed, addr, val, val);
    }

    close(fd);
    return 0;
}
