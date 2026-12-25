/*
 * test_compensation.c - Checks the pressure compensation without a sensor
 *
 * Part of sensor-bme680; run with "make test".
 *
 * The expected pressures come from Bosch's BME68x API formula, worked out in
 * double precision outside this driver. The calibration values are invented
 * but plausible, with the two sets differing in the sign of most terms. The
 * BME280 formula this driver once used misses every vector by over 100 Pa.
 */

#include <stdio.h>
#include "../src/bme680.h"

/* Room for single-precision rounding, far below any error in the formula */
#define TOLERANCE_PA 1.0f

static const struct bme680_calib_data SENSOR_A = {
    .par_p1 = 36477, .par_p2 = -10421, .par_p3 = 88, .par_p4 = 7310, .par_p5 = -120,
    .par_p6 = 30, .par_p7 = 45, .par_p8 = -1400, .par_p9 = -2200, .par_p10 = 30
};
static const struct bme680_calib_data SENSOR_B = {
    .par_p1 = 35210, .par_p2 = -10102, .par_p3 = -60, .par_p4 = 6120, .par_p5 = 85,
    .par_p6 = -25, .par_p7 = -38, .par_p8 = 1150, .par_p9 = 2050, .par_p10 = 18
};

static const struct {
    const struct bme680_calib_data *calib;
    int32_t t_fine;      /* 5120 per degree Celsius */
    int32_t adc_press;
    float expected_pa;
} VECTORS[] = {
    { &SENSOR_A, -51200, 340000,  95948.59f },   /* -10 C */
    { &SENSOR_A,      0, 330000,  99238.03f },
    { &SENSOR_A, 102400, 330000, 102578.79f },   /* 20 C */
    { &SENSOR_A, 128000, 420000,  87868.98f },   /* 25 C, low pressure */
    { &SENSOR_A, 204800, 300000, 111283.82f },   /* 40 C, high pressure */
    { &SENSOR_B, -51200, 340000, 104434.22f },
    { &SENSOR_B,      0, 330000, 107606.63f },
    { &SENSOR_B, 102400, 330000, 110693.95f },
    { &SENSOR_B, 128000, 420000,  95054.38f },
    { &SENSOR_B, 204800, 300000, 119763.57f },
};

/* Written so that NaN fails too */
static int check(const char *what, float got, float expected) {
    float diff = got - expected;
    int ok = diff >= -TOLERANCE_PA && diff <= TOLERANCE_PA;

    printf("%s: %s: got %.2f Pa, expected %.2f Pa\n", ok ? "PASS" : "FAIL",
           what, (double)got, (double)expected);
    return ok ? 0 : 1;
}

int main(void) {
    static const struct bme680_calib_data blank = {0};
    int failed = 0;

    for (size_t i = 0; i < sizeof(VECTORS) / sizeof(VECTORS[0]); i++) {
        struct bme680_calib_data calib = *VECTORS[i].calib;
        char what[32];

        calib.t_fine = VECTORS[i].t_fine;
        snprintf(what, sizeof(what), "vector %d", (int)i + 1);
        failed += check(what, bme680_compensate_pressure(&calib, VECTORS[i].adc_press),
                        VECTORS[i].expected_pa);
    }

    /* Calibration that was never read must not divide by zero */
    failed += check("blank calibration", bme680_compensate_pressure(&blank, 330000), 0.0f);

    printf("%d failed\n", failed);
    return failed ? 1 : 0;
}
