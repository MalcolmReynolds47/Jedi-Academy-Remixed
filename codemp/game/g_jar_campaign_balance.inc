// SPDX-License-Identifier: GPL-2.0-only
// Shared by the campaign server and its checkpoint tests.
static int CampaignExtraPlayers(int players)
{
	return players < 2 ? 0 : players > 4 ? 3 : players - 1;
}

static qboolean CampaignWantsPartner(int pair, int players)
{
	return pair && (abs(pair) - 1) % 3 < CampaignExtraPlayers(players);
}

static int CampaignBossDamage(int damage, int players)
{
	return damage < 1 || damage >= 1000 ? damage :
		(damage * (10 + CampaignExtraPlayers(players)) + 5) / 10;
}

static int CampaignBossHealth(int fraction, int maximum)
{
	int hp = (int)(((int64_t)fraction * maximum + 500000) / 1000000);
	// Duel scripts reserve the last point for a phase transition.
	return hp < 2 ? 2 : hp;
}

static int CampaignBossMaximum(jarEncounter_t *state, int players, int maximum, int *hp)
{
	int desired;
	if (maximum < 2 || maximum > 1000000 || *hp <= 0)
		return maximum;
	if (!state->baseHealth)
		state->baseHealth = maximum;
	desired = (state->baseHealth * (100 + CampaignExtraPlayers(players) * 35) + 50) / 100;
	if (desired == maximum || *hp == 1)
		return desired;
	// Keep the original fraction across repeated joins and leaves. Rebase
	// only after actual damage, healing or a health change by the script.
	if (!state->fraction || CampaignBossHealth(state->fraction, maximum) != *hp)
		state->fraction = *hp >= maximum ? 1000000 :
			(int)(((int64_t)*hp * 1000000 + maximum / 2) / maximum);
	*hp = CampaignBossHealth(state->fraction, desired);
	return desired;
}
