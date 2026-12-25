/*
 * test_chip.c - Checks, against a simulated chip, that no failed calibration
 * read or invalid gas measurement goes unnoticed
 *
 * Part of sensor-bme680; run with "make test".
 *
 * bme680.c is included rather than linked, so that its read() and write() can
 * be replaced by a simulated chip that fails on demand.
 */

#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static ssize_t fake_write(int fd, const void *buf, size_t len);
static ssize_t fake_read(int fd, void *buf, size_t len);
static int fake_usleep(useconds_t us);

#define read  fake_read
#define write fake_write
#define usleep fake_usleep
#include "../src/bme680.c"
#undef read
#undef write
#undef usleep

static uint8_t regs[256];   /* the chip's registers */
static uint8_t selected;    /* the register the last write named */
static int calls;           /* transfers so far */
static int fail_at;         /* the transfer that fails, from 1; 0 for none */
static int fail_short;      /* fail by coming up a byte short, not with -1 */

static ssize_t fake_write(int fd, const void *buf, size_t len) {
    (void)fd;
    if (++calls == fail_at) return fail_short ? (ssize_t)len - 1 : -1;
    selected = *(const uint8_t *)buf;
    return (ssize_t)len;
}

static ssize_t fake_read(int fd, void *buf, size_t len) {
    (void)fd;
    if (++calls == fail_at) return fail_short ? (ssize_t)len - 1 : -1;
    memcpy(buf, &regs[selected], len);
    return (ssize_t)len;
}

static int fake_usleep(useconds_t us) {
    (void)us;
    return 0;
}

static int run_init(int fail, int as_short, struct bme680_calib_data *calib) {
    memset(calib, 0, sizeof(*calib));
    calls = 0;
    fail_at = fail;
    fail_short = as_short;
    return bme680_init(0, calib);
}

static int check(const char *what, int ok) {
    printf("%s: %s\n", ok ? "PASS" : "FAIL", what);
    return ok ? 0 : 1;
}

/* Take a measurement whose gas_valid_r and heat_stab_r bits are as given */
static int run_read(int valid, int stable, struct bme680_data *data) {
    /* Invented but plausible, as in test_compensation.c */
    struct bme680_calib_data calib = {
        .par_t1 = 26123, .par_t2 = 26421, .par_t3 = 3,
        .par_p1 = 36477, .par_p2 = -10421, .par_p3 = 88, .par_p4 = 7310, .par_p5 = -120,
        .par_p6 = 30, .par_p7 = 45, .par_p8 = -1400, .par_p9 = -2200, .par_p10 = 30,
        .par_h1 = 780, .par_h2 = 1020, .par_h4 = 45, .par_h5 = 20, .par_h6 = 120,
        .par_h7 = -100, .par_gh1 = -30, .par_gh2 = -12000, .par_gh3 = 18,
        .res_heat_range = 1, .res_heat_val = 40
    };

    memset(regs, 0, sizeof(regs));
    memset(data, 0, sizeof(*data));
    calls = 0;
    fail_at = 0;
    regs[0x1D] = 0x80;                          /* new data */
    regs[0x1F] = 0x50; regs[0x20] = 0x91;       /* pressure: 330000 */
    regs[0x22] = 0x77; regs[0x23] = 0x00;       /* temperature */
    regs[0x25] = 0x50; regs[0x26] = 0x00;       /* humidity */
    regs[0x2A] = 0x80;                          /* gas: 512, */
    regs[0x2B] = (uint8_t)(0x05 | (valid ? 0x20 : 0) | (stable ? 0x10 : 0));   /* range 5 */
    return bme680_read_data(0, &calib, data);
}

int main(void) {
    struct bme680_data good, bad;
    struct bme680_calib_data calib;
    int failed = 0, total, unnoticed = 0;

    /* Each register holds its own address, so a value names its source */
    for (int i = 0; i < 256; i++) regs[i] = (uint8_t)i;
    regs[0xD0] = 0x61;

    failed += check("all reads succeed", run_init(0, 0, &calib) == 0);
    total = calls;
    failed += check("coefficients come from their registers",
                    calib.par_t1 == 0xEAE9 && calib.par_p1 == 0x8F8E &&
                    calib.par_p10 == 0xA0 && calib.par_h6 == 0xE7);

    /* Transfers 1 and 2 read the chip ID; the rest are the calibration */
    failed += check("there are calibration reads to fail", total > 2);
    for (int as_short = 0; as_short <= 1; as_short++) {
        for (int n = 3; n <= total; n++) {
            if (run_init(n, as_short, &calib) != BME680_ERR_CALIB) {
                printf("  transfer %d of %d failed unnoticed\n", n, total);
                unnoticed++;
            }
        }
    }
    failed += check("every failed calibration transfer is reported", unnoticed == 0);

    failed += check("a silent chip is not a calibration error",
                    run_init(1, 0, &calib) == -1 && run_init(2, 0, &calib) == -1);
    regs[0xD0] = 0x60;
    failed += check("another chip is not a calibration error", run_init(0, 0, &calib) == -2);

    failed += check("a valid gas measurement has a resistance",
                    run_read(1, 1, &good) == 0 && good.gas_valid && good.heater_stable && good.gas_resistance > 0.0f);
    failed += check("an invalid gas measurement is marked as such",
                    run_read(0, 1, &bad) == 0 && !bad.gas_valid);
    failed += check("and leaves the other measurements as they were",
                    bad.temperature == good.temperature && bad.humidity == good.humidity &&
                    bad.pressure == good.pressure && good.pressure > 90000.0f);

    failed += check("an unstable heater is marked, and the resistance kept",
                    run_read(1, 0, &bad) == 0 && bad.gas_valid && !bad.heater_stable &&
                    bad.gas_resistance == good.gas_resistance);

    printf("%d failed\n", failed);
    return failed ? 1 : 0;
}
