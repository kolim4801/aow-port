/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AOW_SIM_INTERNAL_H
#define AOW_SIM_INTERNAL_H

#include "sim/aow_sim.h"

void aow_sim_calc_player_income(const aow_sim_t *s, const aow_sim_player_t *p,
                                int32_t *gold, int32_t *power, int32_t *mana);
void aow_sim_update_city_morale(aow_sim_t *s, aow_sim_city_t *c);

#endif
