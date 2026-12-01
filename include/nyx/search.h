// Copyright (c) 2026 Kilian Chung
// SPDX-License-Identifier: NLPL

#ifndef NYX_SEARCH_H
#define NYX_SEARCH_H

#include <nyx/history.h>
#include <nyx/position.h>
#include <nyx/transposition.h>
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

constexpr usize MAX_PLY = 100;

struct search_result
{
	move best, pv[MAX_PLY];
	unsigned depth;
	node_count nodes, qnodes;
	int score;
};

struct search_state
{
	node_count nodes, qnodes;
	unsigned depth, qsearch_max, ply;
	void *tm;

	transposition_table *tt;
	position *pos;

	struct histories *hist;
	move pv[MAX_PLY][MAX_PLY + 1];
	move played_moves[MAX_PLY];
	pctype moved_pieces[MAX_PLY];
	struct records rec[MAX_PLY];
};

constexpr int MATE_IN_ZERO = oo - 1;

struct search_result search(position *pos, limit lim, transposition_table *tt);
struct search_result search_uci(position *pos, limit lim, transposition_table *tt);

void search_init(void);

#endif // NYX_SEARCH_H
