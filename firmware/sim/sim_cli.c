/* smoke_sim_cli <scenario> [seconds] [--log]
 * Runs the real firmware core against simulated hardware and prints one
 * CSV row per second. SIMULATION ONLY. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "app.h"
#include "scenarios.h"
#include "sim_world.h"

int main(int argc, char **argv)
{
    const scenario_t *sc = NULL;
    sim_world_t w;
    app_t app;
    app_config_t ac;
    det_config_t dc;
    uint32_t now = 1000u, t0, dur_ms, horn_ms = 0;
    int i;

    if (argc < 2) {
        fprintf(stderr, "usage: %s <scenario> [seconds] [--log]\n", argv[0]);
        for (i = 0; scenarios[i].name; i++)
            fprintf(stderr, "  %-12s %s\n", scenarios[i].name, scenarios[i].desc);
        return 2;
    }
    for (i = 0; scenarios[i].name; i++)
        if (strcmp(scenarios[i].name, argv[1]) == 0) sc = &scenarios[i];
    if (!sc) { fprintf(stderr, "unknown scenario %s\n", argv[1]); return 2; }
    dur_ms = (argc > 2 && argv[2][0] != '-') ? (uint32_t)atoi(argv[2]) * 1000u : sc->default_s * 1000u;
    for (i = 2; i < argc; i++) if (strcmp(argv[i], "--log") == 0) sim_log_enabled = true;

    sim_world_init(&w);
    app_default_config(&ac);
    det_default_config(&dc);
    app_init(&app, &ac, &dc, sim_board_io(&w), now);
    /* 40 s warm-up in clean air (baseline learning), not printed */
    for (; now < 41000u; now += 10u) app_poll(&app, now);

    printf("t_s,smoke_small,large,co_ppm,temp_c,rh_pct,delta_ir_mv,delta_blue_mv,ratio,ror_c_min,state,horn_ms_this_s\n");
    t0 = now;
    while (now - t0 < dur_ms) {
        if (sc->fn) sc->fn(&w, now - t0);
        app_poll(&app, now);
        if (w.hben && (w.reg[TPS_ENABLE2] & TPS_EN2_HORN_EN)) horn_ms += 10u;
        if ((now - t0) % 1000u == 990u) {
            printf("%lu,%.1f,%.1f,%.1f,%.2f,%.1f,%.1f,%.1f,%.2f,%.2f,%s,%lu\n",
                   (unsigned long)((now - t0) / 1000u), (double)w.smoke_small, (double)w.large,
                   (double)w.co_ppm, (double)w.temp_c, (double)w.rh_pct,
                   (double)app.det.delta_ir, (double)app.det.delta_blue, (double)app.det.ratio,
                   (double)app.det.ror_c_min, det_state_name(app.det.state), (unsigned long)horn_ms);
            horn_ms = 0;
        }
        now += 10u;
    }
    return 0;
}
