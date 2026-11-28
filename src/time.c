// Copyright (c) 2026 Kilian Chung
// SPDX-License-Identifier: NLPL

#include <assert.h>
#include <compat/time.h>
#include <nyx/time.h>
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

	if (atomic_load_explicit(tm->l.stop, memory_order_relaxed))
		return true;

	ms = ss->nodes & 1024 ? now() : tm->start;

	if (tm->l.type == MOVETIME) assert(ms >= tm->start);

	switch (tm->l.type)
	{
	case MOVETIME : return ms - tm->start > tm->l.movetime;
	case DEPTH    : return false;
	case NODES    : return ss->nodes > tm->l.nodes;
	case CLOCK    : return ms - tm->start > tm->l.time[ss->pos->root_stm] / (40 - ss->pos->root_fullmove); /* TODO really bad approximator */
	case INFINITE : return false;
	case MATE     : return true;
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

bool
tm_soft_expired(time_manager *tm, const struct search_state *ss)
{
	if (ss->depth >= MAX_PLY || (tm->l.type == DEPTH && ss->depth > tm->l.depth))
		return true;

	return tm_hard_expired(tm, ss);
}
