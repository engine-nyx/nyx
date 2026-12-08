// Copyright (c) 2026 Kilian Chung
// SPDX-License-Identifier: NLPL

#include <assert.h>
#include <compat/time.h>
#include <nyx/time.h>
#include <nyx/search.h>
#include <stdatomic.h>

millis
now(void)
{
	struct timespec ts;

	timespec_get(&ts, TIME_MONOTONIC);

	return (millis) ((ts.tv_sec * 1000) + (ts.tv_nsec / 1000000));
}

void
tm_start(time_manager *tm)
{
	tm->has_expired = false;
	tm->start = now();
}

static bool
tm_hard_expired_internal(const time_manager *tm, const struct search_state *ss)
{
	millis ms;

	if (atomic_load_explicit(tm->lim.stop, memory_order_relaxed))
		return true;

	ms = ss->nodes & 1024 ? now() : tm->start;

	if (tm->lim.type == MOVETIME) assert(ms >= tm->start);

	switch (tm->lim.type)
	{
	case MOVETIME : return ms - tm->start > tm->lim.movetime;
	case DEPTH    : return false;
	case NODES    : return ss->nodes > tm->lim.nodes;
	case CLOCK    : return ms - tm->start > tm->hard;
	case INFINITE : return false;
	case MATE     : return false;
	}

	return true;
}

bool
tm_hard_expired(time_manager *tm, const struct search_state *ss)
{
	if (tm_hard_expired_internal(tm, ss))
	{
		tm->has_expired = true;
		return true;
	}

	return false;
}

static unsigned
mate_score_distance(int score)
{
	if (!is_mate_score(score))
		return oo;

	return score < 0 ?
		MATE_IN_ZERO + score :
		MATE_IN_ZERO - score ;
}

bool
tm_soft_expired(time_manager *tm, const struct search_state *ss, int score)
{
	if (ss->depth >= MAX_PLY) return true;

	switch (tm->lim.type)
	{
	case DEPTH:
		if (ss->depth > tm->lim.depth)
			return true;
		break;
	case MATE:
		if (ss->depth > mate_score_distance(score) && (tm->lim.mate * 2) >= mate_score_distance(score))
			return true;
		break;
	case CLOCK:
		millis time_left, inc;
		unsigned moves_left;

		time_left = tm->lim.time[ss->pos->stm];
		inc = tm->lim.inc[ss->pos->stm];
		moves_left = MAX(40 - (int) ss->pos->root_fullmove, 10);

		tm->soft = (time_left / moves_left) + (3 * inc / 4);
		tm->hard = MIN(3 * tm->soft, time_left);

		return now() - tm->start > tm->soft;
	default:
		break;
	}

	return tm_hard_expired(tm, ss);
}
