// Copyright (c) 2026 Kilian Chung
// SPDX-License-Identifier: NLPL

#ifndef NYX_HISTORY_H
#define NYX_HISTORY_H

#include <nyx/int.h>
#include <nyx/position.h>
#include <nyx/types.h>

constexpr usize MAX_CONTINUATION = 8;
struct histories
{
	i16 main[NUM_COLORS][NUM_SQUARES][NUM_SQUARES];
	i16 continuation[MAX_CONTINUATION + 1][NUM_PIECE_COLORED_TYPES][NUM_SQUARES][NUM_PIECE_TYPES][NUM_SQUARES];
	i16 capture[NUM_PIECE_COLORED_TYPES][NUM_SQUARES][NUM_PIECE_TYPES];
};

constexpr usize NUM_CAPTURE_RECORDS = 32;
constexpr usize NUM_QUIET_RECORDS = 32;

struct records
{
	move played_move;
	pctype moved_piece;

	move captures[NUM_CAPTURE_RECORDS], quiets[NUM_QUIET_RECORDS];
	usize num_captures, num_quiets;
};

void record_move(struct records *rec, const position *pos, move m, unsigned ply);
void update_histories(struct histories *hist, const position *pos, const struct records *rec, move best_move, enum bound_type bound, unsigned depth, unsigned ply);

#endif // NYX_HISTORY_H
