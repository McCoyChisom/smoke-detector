#include "scenarios.h"
#include <stddef.h>

static float ramp(uint32_t t, uint32_t t_start, uint32_t t_full, float max)
{
    if (t <= t_start) return 0.0f;
    if (t >= t_full) return max;
    return max * (float)(t - t_start) / (float)(t_full - t_start);
}

void sc_smoulder(sim_world_t *w, uint32_t t)
{   /* slow small-particle smoke, CO rising, little heat */
    w->smoke_small = ramp(t, 0, 600000u, 80.0f);
    w->co_ppm = ramp(t, 0, 600000u, 60.0f);
    w->temp_c = 21.0f + ramp(t, 0, 600000u, 2.0f);
}
void sc_flaming(sim_world_t *w, uint32_t t)
{   /* fast smoke and fast heat */
    w->smoke_small = ramp(t, 0, 60000u, 150.0f);
    w->temp_c = 21.0f + ramp(t, 0, 120000u, 30.0f);
    w->co_ppm = ramp(t, 0, 120000u, 40.0f);
}
void sc_steam(sim_world_t *w, uint32_t t)
{   /* shower steam: large droplets, fast RH rise, no CO, no heat */
    w->large = (t < 300000u) ? ramp(t, 0, 60000u, 70.0f) : ramp(600000u - t, 0, 300000u, 70.0f);
    w->rh_pct = 40.0f + ramp(t, 0, 90000u, 50.0f);
}
void sc_dense_steam(sim_world_t *w, uint32_t t)
{   /* steam so dense the optics are swamped: hard limit must still alarm */
    w->large = ramp(t, 0, 60000u, 200.0f);
    w->rh_pct = 40.0f + ramp(t, 0, 60000u, 55.0f);
}
void sc_dust(sim_world_t *w, uint32_t t)
{   /* dust puff: large particles, RH steady */
    w->large = (t < 120000u) ? ramp(t, 0, 20000u, 60.0f) : 0.0f;
}
void sc_co_leak(sim_world_t *w, uint32_t t) { (void)t; w->co_ppm = 150.0f; }
void sc_heat_only(sim_world_t *w, uint32_t t)
{   w->temp_c = 21.0f + ramp(t, 0, 180000u, 36.0f); /* 12 C/min */ }
void sc_light_smoke(sim_world_t *w, uint32_t t)
{   w->smoke_small = ramp(t, 0, 20000u, 50.0f); }
void sc_heavy_smoke(sim_world_t *w, uint32_t t)
{   w->smoke_small = ramp(t, 0, 20000u, 160.0f); }
void sc_dirt(sim_world_t *w, uint32_t t)
{   w->chamber_dirt = ramp(t, 0, 6u * 3600000u, 100.0f); /* time-compressed */ }


const scenario_t scenarios[] = {
    { "clean",        NULL,           3600u, "clean air, nothing happens" },
    { "smoulder",     sc_smoulder,     900u, "slow small-particle smoke with CO" },
    { "flaming",      sc_flaming,      180u, "fast smoke and fast heat" },
    { "steam",        sc_steam,        600u, "shower steam: large droplets, RH +50 %" },
    { "dense_steam",  sc_dense_steam,  120u, "steam dense enough to hit the hard limit" },
    { "dust",         sc_dust,         180u, "dust puff, large particles" },
    { "co_leak",      sc_co_leak,      720u, "150 ppm CO, no smoke" },
    { "heat_only",    sc_heat_only,    240u, "12 C/min temperature rise, no smoke" },
    { "light_smoke",  sc_light_smoke,  120u, "light small-particle smoke" },
    { "heavy_smoke",  sc_heavy_smoke,  120u, "heavy smoke above hard limit" },
    { "dirt",         sc_dirt,       21600u, "chamber dirt, time-compressed to 6 h (needs short baseline tau)" },
    { NULL, NULL, 0u, NULL }
};
