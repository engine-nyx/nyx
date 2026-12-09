// Copyright (c) 2026 Kilian Chung
// SPDX-License-Identifier: NLPL

#include <nyx/history.h>
#include <nyx/position.h>
#include <nyx/search.h>
#include <nyx/types.h>
#include <stdlib.h>

void
record_move(struct records *rec, const position *pos, move m, unsigned ply)
{
	rec[ply].played_move = m;
	rec[ply].moved_piece = is_null(m) ? EMPTY : pos->by_square[m.from];

	if (!is_null(m))
	{
		if (is_capture(pos, m))
		{
			if (rec[ply].num_captures < NUM_CAPTURE_RECORDS)
				rec[ply].captures[rec[ply].num_captures++] = m;
		}
		else
		{
			if (rec[ply].num_quiets < NUM_QUIET_RECORDS)
				rec[ply].quiets[rec[ply].num_quiets++] = m;
		}
	}

	if (ply + 1 < NUM_PLIES)
	{
		rec[ply + 1].num_captures = 0;
		rec[ply + 1].num_quiets = 0;
	}
}

constexpr int MAX_HISTORY = 10'000;

static void
gravity_update(i16 *value, int bonus)
{
	*value += bonus - (((*value) * abs(bonus)) / MAX_HISTORY);
}

static void
update_continuations(struct histories *hist, const position *pos, const struct records *rec, move m, int bonus, unsigned max_ply)
{
	usize ply;
	ptype pt;
	pctype moved_piece;
	move played_move;

	pt = ptype_of(pos->by_square[m.from]);

	for (ply = 1; ply <= MAX_CONTINUATION && ply <= max_ply; ++ply)
	{
		moved_piece = rec[max_ply - ply].moved_piece;
		played_move = rec[max_ply - ply].played_move;
		if (is_null(played_move))
			break;

		gravity_update(&hist->continuation[ply][moved_piece][played_move.to][pt][m.to], bonus);
	}
}

void
update_histories(struct histories *hist, const position *pos, const struct records *rec, move best_move, enum bound_type bound, unsigned depth, unsigned ply)
{
	move m;
	int bonus_abs, bonus;
	usize i;
	pctype pc, capture;

	if (is_null(best_move)) return;

	bonus_abs = MIN(MAX(((int) (depth * depth)), -MAX_HISTORY), +MAX_HISTORY);

	if (bound == LOWER /* TODO: test || bound == EXACT */)
	{
		if (is_capture(pos, best_move))
		{
			for (i = 0; i < rec[ply].num_captures; ++i)
			{
				m = rec[ply].captures[i];
				pc = pos->by_square[m.from];
				capture = captured_piece(pos, m);
				bonus = m.raw == best_move.raw ? +bonus_abs : -bonus_abs;
				gravity_update(&hist->capture[pc][m.to][ptype_of(capture)], bonus);
			}
		}
		else // quiet
		{
			for (i = 0; i < rec[ply].num_quiets; ++i)
			{
				m = rec[ply].quiets[i];
				bonus = m.raw == best_move.raw ? +bonus_abs : -bonus_abs;
				gravity_update(&hist->main[pos->stm][m.from][m.to], bonus);
				update_continuations(hist, pos, rec, m, bonus, ply);
			}
		}
	}
}
