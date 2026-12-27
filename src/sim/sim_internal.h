/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AOW_SIM_INTERNAL_H
#define AOW_SIM_INTERNAL_H

#include "sim/aow_sim.h"

void aow_sim_sync_unit_vision_flags(const aow_sim_t *s, aow_sim_unit_t *u);
void aow_sim_calc_player_income(const aow_sim_t *s, const aow_sim_player_t *p,
                                int32_t *gold, int32_t *power, int32_t *mana);
void aow_sim_update_city_morale(aow_sim_t *s, aow_sim_city_t *c);
void aow_sim_hero_award_xp(aow_sim_t *s, int32_t owner, aow_sim_pos_t pos,
                           aow_sim_hero_t *h, int32_t xp);

#endif
