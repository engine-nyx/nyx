// Copyright (c) 2026 Kilian Chung
// SPDX-License-Identifier: NLPL

#include <assert.h>
#include <inttypes.h>
#include <math.h>
#include <nyx/evaluation.h>
#include <nyx/generation.h>
#include <nyx/position.h>
#include <nyx/search.h>
#include <nyx/selection.h>
#include <nyx/time.h>
#include <nyx/transposition.h>
#include <nyx/types.h>
#include <nyx/utils.h>
#include <stdlib.h>

constexpr int DRAW = 0;
static int
MATE_IN(unsigned ply)
{
	return MATE_IN_ZERO - ply;
}
constexpr int MATE_THRESHOLD = MATE_IN_ZERO - MAX_PLY;
static bool
is_mate_score(int score)
{
	return score <= -MATE_THRESHOLD || score >= MATE_THRESHOLD;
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
static int
adjust_mate_score(int score, signed ply)
{
	if (is_mate_score(score))
		score += score < 0 ? +ply : -ply;
	return score;
}

static inline bool
tt_skip(tt_entry ent, int alpha, int beta)
{
	switch (ent.bound)
	{
	case EXACT   : return true;
	case LOWER   : return ent.score >= beta;
	case UPPER   : return ent.score <= alpha;
	case INVALID : return false;
	}

	assert(false);
	return false;
}

static const int PIECE_VALUE[NUM_PIECE_TYPES] =
{
	[NONE]   = PARAMETER(delta_none),
	[PAWN]   = PARAMETER(delta_pawn),
	[KNIGHT] = PARAMETER(delta_knight),
	[BISHOP] = PARAMETER(delta_bishop),
	[ROOK]   = PARAMETER(delta_rook),
	[QUEEN]  = PARAMETER(delta_queen),
};

static int
qsearch_rec(struct search_state *ss, int alpha, int beta, unsigned depth)
{
	position *pos;
	selector s;
	move m, best_move;
	int score, best_score, stand_pat;
	state_frame sf;
	tt_entry ent;

	assert(alpha < beta);

	alpha = MAX(alpha, -MATE_IN(ss->ply));
	beta  = MIN(beta,  +MATE_IN(ss->ply + 1));
	if (alpha >= beta)
		return alpha;

	pos = ss->pos;
	ent = probe(ss->tt, pos->key);

	if (ent.bound == LOWER) alpha = MAX(alpha, adjust_mate_score(ent.score, ss->ply));
	if (ent.bound == UPPER) beta  = MIN(beta, adjust_mate_score(ent.score, ss->ply));
	if (tt_skip(ent, alpha, beta) || alpha >= beta)
		return adjust_mate_score(ent.score, ss->ply);

	stand_pat = evaluate(pos);
	best_score = in_check(pos) ? -oo : stand_pat;
	best_move = NULL_MOVE;
	if (best_score >= beta)
		return best_score;

	if (!in_check(pos) && best_score < alpha - PARAMETER(delta_big))
		return alpha;

	++ss->ply;
	++ss->nodes;
	++ss->qnodes;
	ss->qsearch_max = MAX(ss->qsearch_max, depth);

	s = selector_of(ss, ent.bound == INVALID ? NULL_MOVE : ent.best_move, QUIESCENCE);

	while (!is_null(m = select(&s)))
	{
		if (pos->sf->rule50 > 100)
		{
			best_score = DRAW;
			break;
		}

		if (!in_check(pos) && stand_pat + PIECE_VALUE[ptype_of(pos->by_square[m.to])] + PARAMETER(delta_small) < alpha)
			continue;

		do_move(pos, m, &sf);

		if (is_repetition(pos))
		{
			score = DRAW;
		}
		else
		{
			score = -qsearch_rec(ss, -beta, -MAX(best_score, alpha), depth + 1);
		}

		undo_move(pos, m);

		if (score > best_score)
		{
			best_score = score;
			best_move = m;

			if (score >= beta) break;
		}
	}

	--ss->ply;

	if (!s.selected)
	{
		best_move = NULL_MOVE;
		if (in_check(pos))
			best_score = -MATE_IN(ss->ply);
	}

	if (!((time_manager *) ss->tm)->has_expired) store(ss->tt, pos->key, (tt_entry)
	{
		.best_move=best_move,
		.score=adjust_mate_score(best_score, -ss->ply),
		.bound=
		(
			best_score >= beta ? LOWER :
			best_score <= alpha ? UPPER :
			EXACT
		)
	});

	return best_score;
}

static void record_move(struct search_state *ss, move m);
static void update_histories(struct search_state *ss, selector *s, move best_move, enum bound_type bound, unsigned depth);

static unsigned LMR_REDUCTION[MAX_PLY][MAX_MOVES];

static bool
nmp_condition(const struct search_state *ss)
{
	return !in_check(ss->pos);
}

static bool
lmr_condition(const struct search_state *ss, const selector *s, move m, unsigned depth)
{
	return
		depth >= 3 &&
		s->selected >= 3 &&
		!in_check(ss->pos) &&
		// TODO: try !is_capture(ss->pos, m) &&
		!gives_check(ss->pos, m);
}

static bool
lmp_condition(const struct search_state *ss, const selector *s, move m, unsigned depth)
{
	unsigned threshold;

	threshold = PARAMETER(lmp_threshold_a) * (depth * depth) + PARAMETER(lmp_threshold_b);

	return
		ss->ply > 1 &&  // no root node
		!in_check(ss->pos) &&
		s->selected >= threshold &&
		!is_capture(ss->pos, m) &&
		!gives_check(ss->pos, m);
}

static bool
rfp_condition(const struct search_state *ss, int eval, int beta, unsigned depth)
{
	int margin;

	margin = PARAMETER(rfp_margin_a) * depth + PARAMETER(rfp_margin_b);

	return
		depth <= 7 &&
		!in_check(ss->pos) &&
		eval - margin >= beta;
}

static bool
fp_condition(const struct search_state *ss, int eval, int alpha, move m, unsigned depth)
{
	int margin;

	margin = PARAMETER(fp_margin_a) * depth + PARAMETER(fp_margin_b);

	return
		depth <= 3 &&
		!in_check(ss->pos) &&
		eval + margin <= alpha &&
		!is_capture(ss->pos, m) &&
		!gives_check(ss->pos, m);
}

static int
search_rec(struct search_state *ss, int alpha, int beta, unsigned depth)
{
	position *pos;
	selector s;
	move m, best_move;
	int score, best_score, stand_pat;
	state_frame sf;
	tt_entry ent;
	bool first_move, search_move;
	unsigned reduction;

	assert(alpha < beta);
	assert(depth < MAX_PLY);

	alpha = MAX(alpha, -MATE_IN(ss->ply));
	beta  = MIN(beta,  +MATE_IN(ss->ply + 1));
	if (alpha >= beta)
		return alpha;

	pos = ss->pos;
	ent = probe(ss->tt, pos->key);

	if (ent.depth >= depth)
	{
		if (ent.bound == LOWER) alpha = MAX(alpha, adjust_mate_score(ent.score, ss->ply));
		if (ent.bound == UPPER) beta  = MIN(beta, adjust_mate_score(ent.score, ss->ply));
		if (tt_skip(ent, alpha, beta) || alpha >= beta)
			return adjust_mate_score(ent.score, ss->ply);
	}

	if (!depth)
		return qsearch_rec(ss, alpha, beta, depth + 1);

	stand_pat = evaluate(pos);
	if (rfp_condition(ss, stand_pat, beta, depth))
		return stand_pat;

	++ss->ply;
	++ss->nodes;

	if (nmp_condition(ss))
	{
		reduction = MIN(depth, PARAMETER(nmp_reduction));
		record_move(ss, NULL_MOVE);
		do_move(pos, NULL_MOVE, &sf);
		score = -search_rec(ss, -beta, -(beta - 1), depth - reduction);
		undo_move(pos, NULL_MOVE);
		if (score >= beta)
		{
			--ss->ply;
			return beta;
		}
	}

	s = selector_of(ss, ent.bound == INVALID ? NULL_MOVE : ent.best_move, MAIN);
	best_score = -oo;
	first_move = true;

	while (!tm_hard_expired((time_manager *) ss->tm, ss) && !is_null(m = select(&s)))
	{
		if (pos->sf->rule50 > 100)
		{
			best_score = DRAW;
			best_move = NULL_MOVE;
			break;
		}

		reduction = 1 + (lmr_condition(ss, &s, m, depth) ? LMR_REDUCTION[depth][s.selected] : 0);
		reduction = MIN(reduction, depth);
		assert(reduction);

		search_move = first_move;
		search_move |= !fp_condition(ss, stand_pat, MAX(best_score, alpha), m, depth - reduction);
		search_move |= !lmp_condition(ss, &s, m, depth);
		if (!search_move) continue;

		record_move(ss, m);
		do_move(pos, m, &sf);

		if (is_repetition(pos))
		{
			score = DRAW;
		}
		else if (first_move)
		{
			score = -search_rec(ss, -beta, -alpha, depth - 1);

			first_move = false;
		}
		else
		{
			score = -search_rec(ss, -(MAX(best_score, alpha) + 1), -MAX(best_score, alpha), depth - reduction);

			if (reduction != 1 && score > best_score)
				score = -search_rec(ss, -(MAX(best_score, alpha) + 1), -MAX(best_score, alpha), depth - 1);
		}

		undo_move(pos, m);

		if (score > best_score)
		{
			best_score = score;
			best_move = m;

			if (score >= beta) break;
		}
	}

	--ss->ply;

	if (!s.selected)
	{
		best_move = NULL_MOVE;
		best_score = in_check(pos) ? -MATE_IN(ss->ply) : DRAW;
	}
	else
	{
		update_histories(ss, &s, best_move,
			best_score >= beta  ? LOWER :
			best_score <= alpha ? UPPER :
			EXACT, depth);
	}

	if (!((time_manager *) ss->tm)->has_expired) store(ss->tt, pos->key, (tt_entry)
	{
		.depth=(u8)depth,
		.best_move=best_move,
		.score=adjust_mate_score(best_score, -ss->ply),
		.bound=
		(
			best_score >= beta  ? LOWER :
			best_score <= alpha ? UPPER :
			EXACT
		),
		.pv=false
	});

	return best_score;
}

static int
pvsearch_rec(struct search_state *ss, int alpha, int beta, unsigned depth)
{
	position *pos;
	selector s;
	move m, best_move;
	int score, best_score;
	state_frame sf;
	tt_entry ent;
	bool first_move;
	unsigned reduction;

	assert(alpha < beta);
	assert(depth < MAX_PLY);

	alpha = MAX(alpha, -MATE_IN(ss->ply));
	beta  = MIN(beta,  +MATE_IN(ss->ply + 1));
	if (alpha >= beta)
		return alpha;

	pos = ss->pos;
	ent = probe(ss->tt, pos->key);

	if (!depth)
		return qsearch_rec(ss, alpha, beta, depth + 1);

	++ss->ply;
	++ss->nodes;

	ss->pv[ss->ply][0] = NULL_MOVE;

	s = selector_of(ss, ent.bound == INVALID ? NULL_MOVE : ent.best_move, MAIN);
	best_score = -oo;
	first_move = true;

	while (!tm_hard_expired((time_manager *) ss->tm, ss) && !is_null(m = select(&s)))
	{
		if (pos->sf->rule50 > 100)
		{
			best_score = DRAW;
			best_move = NULL_MOVE;
			break;
		}

		reduction = 1 + (lmr_condition(ss, &s, m, depth) ? LMR_REDUCTION[depth][s.selected] : 0);
		reduction = MIN(reduction, depth);
		assert(reduction);

		record_move(ss, m);
		do_move(pos, m, &sf);

		if (is_repetition(pos))
		{
			score = DRAW;
		}
		else if (first_move)
		{
			score = -pvsearch_rec(ss, -beta, -alpha, depth - 1);

			first_move = false;
		}
		else
		{
			score = -search_rec(ss, -(MAX(best_score, alpha) + 1), -MAX(best_score, alpha), depth - reduction);

			if (reduction != 1 && score > best_score)
				score = -search_rec(ss, -(MAX(best_score, alpha) + 1), -MAX(best_score, alpha), depth - 1);

			// re-search fail-high nodes
			if (score > best_score)
				score = -pvsearch_rec(ss, -beta, -MAX(alpha, best_score), depth - 1);
		}

		undo_move(pos, m);

		if (score > best_score)
		{
			best_score = score;
			best_move = m;

			ss->pv[ss->ply - 1][0] = m;
			*movecpy(ss->pv[ss->ply - 1] + 1, ss->pv[ss->ply], depth) = NULL_MOVE;

			if (score >= beta) break;
		}
	}

	--ss->ply;

	if (!s.selected)
	{
		best_move = NULL_MOVE;
		best_score = in_check(pos) ? -MATE_IN(ss->ply) : DRAW;
	}
	else
	{
		update_histories(ss, &s, best_move,
			best_score >= beta  ? LOWER :
			best_score <= alpha ? UPPER :
			EXACT, depth);
	}

	if (!((time_manager *) ss->tm)->has_expired) store(ss->tt, pos->key, (tt_entry)
	{
		.depth=(u8)depth,
		.best_move=best_move,
		.score=adjust_mate_score(best_score, -ss->ply),
		.bound=
		(
			best_score >= beta  ? LOWER :
			best_score <= alpha ? UPPER :
			EXACT
		),
		.pv=true
	});

	return best_score;
}

static void
uci_info(struct search_state *ss, int score, time_manager *tm)
{
	millis spent;
	const char *score_metric;
	int score_value;
	usize i;

	spent = now() - tm->start;
	score_metric = is_mate_score(score) ? "mate" : "cp";
	score_value  = is_mate_score(score) ?
		score < 0 ? -(score + MATE_IN_ZERO) / 2 : -(score - MATE_IN_ZERO - 1) / 2 :
		score;

	FOUT
	(
		"info "
		"depth %u "
		"seldepth %u "
		"score %s %d "
		"nodes %" PRIuFAST64 " "
		"nps %" PRIuFAST64 " "
		"hashfull %u "
		"time %" PRIuFAST64 " "
		"pv",
		ss->depth,
		ss->depth + ss->qsearch_max,
		score_metric,
		score_value,
		ss->nodes,
		spent ? (ss->nodes * 1000) / spent : 0,
		tt_hashfull(ss->tt),
		spent
	);

	for (i = 0; i < ss->depth; ++i)
	{
		if (is_null(ss->pv[0][i])) break;

		FOUT(" ");
		print_move(ss->pv[0][i]);
	}
	FOUT("\n");
}

static struct search_result
search_internal(position *pos, limit lim, transposition_table *tt, bool info_print)
{
	time_manager *tm;
	struct search_state *ss;
	struct search_result res;
	int score;

	ss = &(struct search_state) { .tt=tt, .pos=pos };
	ss->hist = calloc(1, sizeof(struct histories));

	tm = &(time_manager) { .l=lim };
	ss->tm = tm;
	res = (struct search_result) {};
	tm_start(tm);
	tt_new_search(tt);

	score = 0;
	for (ss->depth = 0; !tm_soft_expired(tm, ss) && ss->depth <= mate_score_distance(score) + 1; ++ss->depth)
	{
		score = pvsearch_rec(ss, -oo, oo, ss->depth);

		// do not use partial search results
		if (tm_hard_expired(tm, ss)) break;

		res = (struct search_result)
		{
			.best=ss->pv[0][0],
			.score=score,
			.depth=ss->depth,
		};
		movecpy(res.pv, ss->pv[0], ss->depth);

		if (info_print && ss->depth) uci_info(ss, score, tm);
	}

	free(ss->hist);
	res.nodes = ss->nodes;
	res.qnodes = ss->qnodes;

	return res;
}

struct search_result
search(position *pos, limit lim, transposition_table *tt)
{
	return search_internal(pos, lim, tt, false);
}

struct search_result
search_uci(position *pos, limit lim, transposition_table *tt)
{
	return search_internal(pos, lim, tt, true);
}

static void
record_move(struct search_state *ss, move m)
{
	ss->played_moves[ss->ply - 1] = m;
	ss->moved_pieces[ss->ply - 1] = is_null(m) ? EMPTY : ss->pos->by_square[m.from];
}

constexpr int MAX_HISTORY = 10'000;

static void
gravity_update(i16 *value, int bonus)
{
	*value += bonus - (((*value) * abs(bonus)) / MAX_HISTORY);
}

static void
update_continuations(struct search_state *ss, move m, int bonus)
{
	usize ply;
	ptype pt;
	pctype moved_piece;
	move played_move;

	pt = ptype_of(ss->pos->by_square[m.from]);

	for (ply = 1; ply <= MAX_CONTINUATION && ply <= ss->ply; ++ply)
	{
		moved_piece = ss->moved_pieces[ss->ply - ply];
		played_move = ss->played_moves[ss->ply - ply];
		gravity_update(&ss->hist->continuation[ply][moved_piece][played_move.to][pt][m.to], bonus);
	}
}

static void
update_histories(struct search_state *ss, selector *s, move best_move, enum bound_type bound, unsigned depth)
{
	move m;
	int bonus_abs, bonus;
	usize i;
	pctype pc, capture;

	bonus_abs = MIN(MAX(((int) (depth * depth)), -MAX_HISTORY), +MAX_HISTORY);

	if (bound == LOWER)
	{
		if (is_capture(ss->pos, best_move))
		{
			for (i = 0; i < s->current; ++i)
			{
				m = s->sms[i].m;
				pc = ss->pos->by_square[m.from];
				capture = ss->pos->by_square[m.to];
				bonus = m.raw == best_move.raw ? +bonus_abs : -bonus_abs;
				gravity_update(&ss->hist->capture[pc][m.to][ptype_of(capture)], bonus);
			}
		}
		else // quiet
		{
			for (i = s->num_captures; i < s->current; ++i)
			{
				m = s->sms[i].m;
				bonus = m.raw == best_move.raw ? +bonus_abs : -bonus_abs;
				gravity_update(&ss->hist->main[ss->pos->stm][m.from][m.to], bonus);
				update_continuations(ss, m, bonus);
			}
		}
	}
}

void
search_init(void)
{
	usize depth, move_idx;
	double reduction;

	for (depth = 1; depth < MAX_PLY; ++depth)
	{
		for (move_idx = 1; move_idx < MAX_MOVES; ++move_idx)
		{
			reduction = log(depth) * log(move_idx);
			reduction /= PARAMETER(lmr_b);
			reduction += PARAMETER(lmr_a);
			LMR_REDUCTION[depth][move_idx] = MAX((signed) reduction, 0);
		}
	}
}
