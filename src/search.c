// Copyright (c) 2026 Kilian Chung
// SPDX-License-Identifier: NLPL

#include <assert.h>
#include <inttypes.h>
#include <math.h>
#include <nyx/evaluation.h>
#include <nyx/generation.h>
#include <nyx/history.h>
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
constexpr int MATE_THRESHOLD = MATE_IN_ZERO - (NUM_PLIES - 1);
bool
is_mate_score(int score)
{
	return score <= -MATE_THRESHOLD || score >= MATE_THRESHOLD;
}
static int
adjust_mate_score(int score, signed ply)
{
	if (is_mate_score(score))
		score += score < 0 ? +ply : -ply;
	return score;
}

static inline bool
tt_skip(tt_entry ent, int alpha, int beta, unsigned ply)
{
	switch (ent.bound)
	{
	case EXACT   : return true;
	case LOWER   : return adjust_mate_score(ent.score, ply) >= beta;
	case UPPER   : return adjust_mate_score(ent.score, ply) <= alpha;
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

static bool
rdp_condition(const position *pos, int eval, int alpha)
{
	return
		!in_check(pos) &&
		eval < alpha - PARAMETER(delta_big);
}

static bool
dp_condition(const position *pos, int eval, int alpha, move m)
{
	int gain;

	gain = PIECE_VALUE[ptype_of(captured_piece(pos, m))];
	if (m.type == PROMOTION)
		gain += PIECE_VALUE[promtype_of(m)] - PIECE_VALUE[PAWN];

	return
		!in_check(pos) &&
		eval + gain + PARAMETER(delta_small) < alpha;
}

static bool
qseep_condition(const position *pos, move m)
{
	return
		!in_check(pos) &&
		!gives_check(pos, m) &&
		!see_ge(pos, m, PARAMETER(qseep_threshold));
}

static int
qsearch_rec(struct search_state *ss, int alpha, int beta)
{
	int orig_alpha, orig_beta;
	position *pos;
	selector s;
	move m, best_move;
	int score, best_score, stand_pat;
	state_frame sf;
	tt_entry ent;

	assert(alpha < beta);

	pos = ss->pos;

	// check for rule50 draw in positions with no captures
	if (pos->sf->rule50 > 100 && !in_check(pos))
		return DRAW;

	alpha = MAX(alpha, -MATE_IN(pos->root_ply));
	beta  = MIN(beta,  +MATE_IN(pos->root_ply + 1));
	if (alpha >= beta)
		return alpha;

	ent = probe(ss->tt, pos->key);

	if (ent.bound == LOWER) alpha = MAX(alpha, adjust_mate_score(ent.score, pos->root_ply));
	if (ent.bound == UPPER) beta  = MIN(beta, adjust_mate_score(ent.score, pos->root_ply));
	if (tt_skip(ent, alpha, beta, pos->root_ply) || alpha >= beta)
		return adjust_mate_score(ent.score, pos->root_ply);

	stand_pat = evaluate(pos);
	best_score = in_check(pos) ? -oo : stand_pat;
	best_move = NULL_MOVE;
	if (best_score >= beta)
		return best_score;

	if (rdp_condition(pos, best_score, alpha))
		return alpha;

	orig_alpha = alpha;
	orig_beta = beta;

	++ss->nodes;
	++ss->qnodes;
	ss->seldepth = MAX(ss->seldepth, pos->root_ply + 1);

	s = selector_of(ss, ent.bound == INVALID ? NULL_MOVE : ent.best_move, QUIESCENCE);

	while (!is_null(m = select(&s)))
	{
		if (pos->sf->rule50 > 100)
		{
			best_score = DRAW;
			break;
		}

		if (dp_condition(pos, stand_pat, alpha, m) || qseep_condition(pos, m))
			continue;

		do_move(pos, m, &sf);

		if (is_repetition(pos))
		{
			score = DRAW;
		}
		else
		{
			score = -qsearch_rec(ss, -beta, -alpha);
		}

		undo_move(pos, m);

		if (score > best_score)
		{
			best_score = score;
			best_move = m;

			if (score > alpha)
			{
				alpha = score;
				if (alpha >= beta)
					break;
			}
		}
	}

	if (!s.selected)
	{
		best_move = NULL_MOVE;
		if (in_check(pos))
			best_score = -MATE_IN(pos->root_ply);
	}

	store(ss->tt, pos->key, (tt_entry)
	{
		.depth=0,
		.best_move=best_move,
		.score=adjust_mate_score(best_score, -pos->root_ply),
		.bound=
		(
			best_score >= orig_beta  ? LOWER :
			best_score <= orig_alpha ? UPPER :
			EXACT
		)
	});

	return best_score;
}

static unsigned LMR_REDUCTION[NUM_PLIES][MAX_MOVES];

static bool
nmp_condition(const position *pos)
{
	return !in_check(pos);
}

static bool
lmr_condition(const position *pos, const selector *s, move m, unsigned depth)
{
	return
		depth >= PARAMETER(lmr_depth_threshold) &&
		s->selected >= PARAMETER(lmr_move_threshold) &&
		!in_check(pos) &&
		!gives_check(pos, m);
}

static bool
lmp_condition(const position *pos, const selector *s, move m, unsigned depth)
{
	unsigned threshold;

	threshold = PARAMETER(lmp_threshold_a) * (depth * depth) + PARAMETER(lmp_threshold_b);

	return
		depth <= PARAMETER(lmp_depth_threshold) &&
		!in_check(pos) &&
		s->selected >= threshold &&
		!is_capture(pos, m) &&
		!gives_check(pos, m);
}

static bool
rfp_condition(const position *pos, int eval, int beta, unsigned depth)
{
	int margin;

	margin = PARAMETER(rfp_margin_a) * depth + PARAMETER(rfp_margin_b);

	return
		depth <= PARAMETER(rfp_depth_threshold) &&
		!in_check(pos) &&
		eval - margin >= beta;
}

static bool
fp_condition(const position *pos, int eval, int alpha, move m, unsigned depth)
{
	int margin;

	margin = PARAMETER(fp_margin_a) * depth + PARAMETER(fp_margin_b);

	return
		depth <= PARAMETER(fp_depth_threshold) &&
		!in_check(pos) &&
		eval + margin <= alpha &&
		!is_capture(pos, m) &&
		!gives_check(pos, m);
}

static bool
seep_condition(const position *pos, move m, unsigned depth)
{
	int threshold;

	threshold = PARAMETER(seep_threshold_a) * depth + PARAMETER(seep_threshold_b);

	return
		depth <= PARAMETER(seep_depth_threshold) &&
		!in_check(pos) &&
		!gives_check(pos, m) &&
		!see_ge(pos, m, threshold);
}

static bool
hp_condition(const position *pos, move m, unsigned depth, struct histories *hist, struct records *rec, unsigned max_ply)
{
	int margin, score;
	ptype pt;
	unsigned ply;
	pctype moved_piece;
	move played_move;

	margin = PARAMETER(histp_margin_a) * (depth * depth) + PARAMETER(histp_margin_b);
	pt = ptype_of(pos->by_square[m.from]);

	score = hist->main[pos->stm][m.from][m.to];
	for (ply = 1; ply <= MIN(MAX_CONTINUATION, PARAMETER(hp_continuations)) && ply <= max_ply; ++ply)
	{
		moved_piece = rec[max_ply - ply].moved_piece;
		played_move = rec[max_ply - ply].played_move;
		if (is_null(played_move))
			break;

		score += hist->continuation[ply][moved_piece][played_move.to][pt][m.to];
	}

	return
		depth <= PARAMETER(hp_depth_threshold) &&
		!is_capture(pos, m) &&
		!in_check(pos) &&
		score < margin &&
		!gives_check(pos, m);
}

static int
zwsearch_rec(struct search_state *ss, int alpha, int beta, unsigned depth)
{
	int orig_alpha, orig_beta;
	position *pos;
	selector s;
	move m, best_move;
	int score, best_score, stand_pat;
	state_frame sf;
	tt_entry ent;
	bool first_move, skip_move;
	unsigned reduction;

	assert(alpha + 1 == beta);
	assert(depth < NUM_PLIES);

	pos = ss->pos;

	alpha = MAX(alpha, -MATE_IN(pos->root_ply));
	beta  = MIN(beta,  +MATE_IN(pos->root_ply + 1));
	if (alpha >= beta)
		return alpha;

	ent = probe(ss->tt, pos->key);

	if (ent.depth >= depth)
	{
		if (ent.bound == LOWER) alpha = MAX(alpha, adjust_mate_score(ent.score, pos->root_ply));
		if (ent.bound == UPPER) beta  = MIN(beta, adjust_mate_score(ent.score, pos->root_ply));
		if (tt_skip(ent, alpha, beta, pos->root_ply) || alpha >= beta)
			return adjust_mate_score(ent.score, pos->root_ply);
	}

	if (!depth)
		return qsearch_rec(ss, alpha, beta);

	stand_pat = evaluate(pos);
	if (rfp_condition(pos, stand_pat, beta, depth))
		return stand_pat;

	assert(alpha + 1 == beta);
	orig_alpha = alpha;
	orig_beta = beta;

	++ss->nodes;

	if (nmp_condition(pos))
	{
		reduction = MIN(depth, PARAMETER(nmp_reduction));
		record_move(ss->rec, pos, NULL_MOVE, pos->root_ply);
		do_move(pos, NULL_MOVE, &sf);
		score = -zwsearch_rec(ss, -beta, -(beta - 1), depth - reduction);
		undo_move(pos, NULL_MOVE);
		if (score >= beta)
			return score;
	}

	s = selector_of(ss, ent.bound == INVALID ? NULL_MOVE : ent.best_move, MAIN);
	best_score = -oo;
	first_move = true;

	while (!tm_hard_expired(ss->tm, ss) && !is_null(m = select(&s)))
	{
		if (pos->sf->rule50 > 100)
		{
			best_score = DRAW;
			best_move = NULL_MOVE;
			break;
		}

		reduction = 1 + (lmr_condition(pos, &s, m, depth) ? LMR_REDUCTION[depth][s.selected] : 0);
		reduction = MIN(reduction, depth);
		assert(reduction);

		skip_move =
			fp_condition(pos, stand_pat, alpha, m, depth - reduction) ||
			lmp_condition(pos, &s, m, depth) ||
			hp_condition(pos, m, depth, ss->hist, ss->rec, pos->root_ply) ||
			seep_condition(pos, m, depth);
		if (!first_move && skip_move) continue;

		record_move(ss->rec, pos, m, pos->root_ply);
		do_move(pos, m, &sf);

		if (is_repetition(pos))
		{
			score = DRAW;
		}
		else if (first_move)
		{
			score = -zwsearch_rec(ss, -beta, -alpha, depth - 1);

			first_move = false;
		}
		else
		{
			score = -zwsearch_rec(ss, -alpha - 1, -alpha, depth - reduction);

			if (score > alpha && reduction != 1)
				score = -zwsearch_rec(ss, -alpha - 1, -alpha, depth - 1);
		}

		undo_move(pos, m);

		if (score > best_score)
		{
			best_score = score;
			best_move = m;

			if (score > alpha)
			{
				assert(score >= beta);
				break;
			}
		}
	}

	if (!s.selected)
	{
		best_move = NULL_MOVE;
		best_score = in_check(pos) ? -MATE_IN(pos->root_ply) : DRAW;
	}
	else if (!tm_hard_expired(ss->tm, ss))
	{
		update_histories(ss->hist, pos, ss->rec, best_move,
			best_score >= orig_beta  ? LOWER :
			best_score <= orig_alpha ? UPPER :
			EXACT, depth, pos->root_ply);
	}

	if (!tm_hard_expired(ss->tm, ss)) store(ss->tt, pos->key, (tt_entry)
	{
		.depth=(u8)depth,
		.best_move=best_move,
		.score=adjust_mate_score(best_score, -pos->root_ply),
		.bound=
		(
			best_score >= orig_beta  ? LOWER :
			best_score <= orig_alpha ? UPPER :
			EXACT
		),
		.pv=false
	});

	assert(!(best_score > orig_alpha && best_score < orig_beta));
	return best_score;
}

static int
pvsearch_rec(struct search_state *ss, int alpha, int beta, unsigned depth)
{
	int orig_alpha, orig_beta;
	position *pos;
	selector s;
	move m, best_move;
	int score, best_score;
	state_frame sf;
	tt_entry ent;
	bool first_move;
	unsigned reduction;

	assert(alpha < beta);
	assert(depth < NUM_PLIES);

	pos = ss->pos;

	alpha = MAX(alpha, -MATE_IN(pos->root_ply));
	beta  = MIN(beta,  +MATE_IN(pos->root_ply + 1));
	if (alpha >= beta)
		return alpha;

	if (!depth)
		return qsearch_rec(ss, alpha, beta);

	orig_alpha = alpha;
	orig_beta = beta;

	++ss->nodes;

	ss->pv[pos->root_ply][0] = NULL_MOVE;
	ent = probe(ss->tt, pos->key);
	s = selector_of(ss, ent.bound == INVALID ? NULL_MOVE : ent.best_move, MAIN);
	best_score = -oo;
	first_move = true;

	while (!tm_hard_expired(ss->tm, ss) && !is_null(m = select(&s)))
	{
		if (pos->sf->rule50 > 100)
		{
			best_score = DRAW;
			best_move = NULL_MOVE;
			break;
		}

		reduction = 1 + (lmr_condition(pos, &s, m, depth) ? LMR_REDUCTION[depth][s.selected] : 0);
		reduction = MIN(reduction, depth);
		assert(reduction);

		record_move(ss->rec, pos, m, pos->root_ply);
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
			score = -zwsearch_rec(ss, -alpha - 1, -alpha, depth - reduction);

			if (score > alpha && reduction != 1)
				score = -zwsearch_rec(ss, -alpha - 1, -alpha, depth - 1);

			// re-search fail-high nodes
			if (score > alpha)
				score = -pvsearch_rec(ss, -beta, -alpha, depth - 1);
		}

		undo_move(pos, m);

		if (score > best_score)
		{
			best_score = score;
			best_move = m;

			if (score > alpha)
			{
				ss->pv[pos->root_ply][0] = m;
				*movecpy(ss->pv[pos->root_ply] + 1, ss->pv[pos->root_ply + 1], depth) = NULL_MOVE;

				alpha = score;
				if (alpha >= beta)
					break;
			}
		}
	}

	if (!s.selected)
	{
		best_move = NULL_MOVE;
		best_score = in_check(pos) ? -MATE_IN(pos->root_ply) : DRAW;
	}
	else if (!tm_hard_expired(ss->tm, ss))
	{
		update_histories(ss->hist, pos, ss->rec, best_move,
			best_score >= orig_beta  ? LOWER :
			best_score <= orig_alpha ? UPPER :
			EXACT, depth, pos->root_ply);
	}

	if (!tm_hard_expired(ss->tm, ss)) store(ss->tt, pos->key, (tt_entry)
	{
		.depth=(u8)depth,
		.best_move=best_move,
		.score=adjust_mate_score(best_score, -pos->root_ply),
		.bound=
		(
			best_score >= orig_beta  ? LOWER :
			best_score <= orig_alpha ? UPPER :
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
		score < 0 ? -(score + MATE_IN_ZERO + 1) / 2 : -(score - MATE_IN_ZERO - 1) / 2 :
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
		ss->seldepth,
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
search_internal(position *pos, time_manager *tm, transposition_table *tt, unsigned initial_depth, bool info_print)
{
	struct search_state *ss;
	struct search_result res;
	int score;

	ss = &(struct search_state) { .tt=tt, .pos=pos };
	ss->hist = calloc(1, sizeof(struct histories));

	pos->root_ply = 0;
	ss->tm = tm;
	res = (struct search_result) {};

	score = 0;
	for (ss->depth = initial_depth; !tm_soft_expired(tm, ss, score); ++ss->depth)
	{
		// clear first records
		ss->rec[0].num_captures = ss->rec[0].num_quiets = 0;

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
	res.time = now() - tm->start;

	return res;
}

struct search_result
search(position *pos, limit lim, transposition_table *tt)
{
	time_manager tm;

	tm = (time_manager) { .lim=lim };
	tm_start(&tm);
	tt_new_search(tt);

	return search_internal(pos, &tm, tt, 0, false);
}

struct search_result
search_uci(position *pos, time_manager *tm, transposition_table *tt, unsigned initial_depth)
{
	return search_internal(pos, tm, tt, initial_depth, true);
}

struct search_result
search_uci_quiet(position *pos, time_manager *tm, transposition_table *tt, unsigned initial_depth)
{
	return search_internal(pos, tm, tt, initial_depth, false);
}

void
search_init(void)
{
	usize depth, move_idx;
	double reduction;

	for (depth = 1; depth < NUM_PLIES; ++depth)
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
