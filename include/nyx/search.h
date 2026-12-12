// Copyright (c) 2026 Kilian Chung
// SPDX-License-Identifier: NLPL

#ifndef NYX_SEARCH_H
#define NYX_SEARCH_H

#include <nyx/history.h>
#include <nyx/position.h>
#include <nyx/transposition.h>
#include <nyx/time.h>
#include <nyx/types.h>

constexpr usize NUM_PLIES = 128;

struct search_result
{
	move best, pv[NUM_PLIES];
	unsigned depth;
	node_count nodes, qnodes;
	int score;
	millis time;
};

struct search_state
{
	node_count nodes, qnodes;
	unsigned depth, seldepth;
	time_manager *tm;

	transposition_table *tt;
	position *pos;

	struct histories *hist;
	move pv[NUM_PLIES + 1][NUM_PLIES + 1];
	struct records rec[NUM_PLIES];
};

constexpr int MATE_IN_ZERO = oo - 1;

struct search_result search(position *pos, limit lim, transposition_table *tt);
struct search_result search_uci(position *pos, time_manager *tm, transposition_table *tt, unsigned initial_depth);
struct search_result search_uci_quiet(position *pos, time_manager *tm, transposition_table *tt, unsigned initial_depth);
bool is_mate_score(int score);

void search_init(void);

#endif // NYX_SEARCH_H
