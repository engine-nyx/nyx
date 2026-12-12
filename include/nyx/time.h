// Copyright (c) 2026 Kilian Chung
// SPDX-License-Identifier: NLPL

#ifndef NYX_TIME_H
#define NYX_TIME_H

#include <nyx/position.h>
#include <nyx/types.h>
#include <stdatomic.h>

enum limit_type
{
	MOVETIME,
	NODES,
	DEPTH,
	INFINITE,
	MATE,

	CLOCK,
};

typedef struct
{
	enum limit_type type;

	union
	{
		millis movetime;
		node_count nodes;
		unsigned depth;
		unsigned mate;
		struct
		{
			unsigned time[NUM_COLORS];
			unsigned inc[NUM_COLORS];
		};
	};

	atomic_bool *stop;
} limit;

typedef struct
{
	millis start, soft, hard;
	millis remaining, inc;
	limit lim;
	bool has_expired;

	atomic_bool *step;
	void *next;
} time_manager;

struct search_state;
bool tm_hard_expired(time_manager *tm, const struct search_state *ss);
bool tm_soft_expired(time_manager *tm, const struct search_state *ss, int score);
void tm_start(time_manager *tm);
millis now(void);

#endif // NYX_TIME_H
