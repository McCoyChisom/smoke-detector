/* Room/fire scenarios for the simulator (time t in ms from scenario start). */
#ifndef SCENARIOS_H
#define SCENARIOS_H
#include <stdint.h>
#include "sim_world.h"

typedef void (*scenario_fn)(sim_world_t *w, uint32_t t_ms);
typedef struct { const char *name; scenario_fn fn; uint32_t default_s; const char *desc; } scenario_t;
extern const scenario_t scenarios[];

void sc_smoulder(sim_world_t *w, uint32_t t);
void sc_flaming(sim_world_t *w, uint32_t t);
void sc_steam(sim_world_t *w, uint32_t t);
void sc_dense_steam(sim_world_t *w, uint32_t t);
void sc_dust(sim_world_t *w, uint32_t t);
void sc_co_leak(sim_world_t *w, uint32_t t);
void sc_heat_only(sim_world_t *w, uint32_t t);
void sc_light_smoke(sim_world_t *w, uint32_t t);
void sc_heavy_smoke(sim_world_t *w, uint32_t t);
void sc_dirt(sim_world_t *w, uint32_t t);
#endif
