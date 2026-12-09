// Copyright (c) 2026 Kilian Chung
// SPDX-License-Identifier: NLPL

#include <string.h>
#include <nyx/attacks.h>
#include <nyx/generation.h>
#include <nyx/history.h>
#include <nyx/position.h>
#include <nyx/search.h>
#include <nyx/types.h>
#include <nyx/utils.h>
#include <test/base.h>

BEFORE()
{
	attacks_init();
	generation_init();
	position_init();
	return TEST_SUCCESS;
}

constexpr char STARTPOS[] = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";

// The history tables are large and only touched through these tests.
static struct histories hist;
static struct records rec[NUM_PLIES];

static void
reset_records(void)
{
	memset(&hist, 0, sizeof(hist));
	memset(rec, 0, sizeof(rec));
}

TEST(null_move_is_not_recorded_as_a_real_move)
{
	position p;
	state_frame sf;

	parse_fen(STARTPOS, &p, &sf);
	reset_records();

	record_move(rec, &p, NULL_MOVE, 0);

	test_eq(rec[0].num_quiets, 0, "null move must not enter the quiet list");
	test_eq(rec[0].num_captures, 0, "null move must not enter the capture list");

	return TEST_SUCCESS;
}

TEST(null_move_does_not_pollute_history)
{
	position p;
	state_frame sf;
	move m = { .from=G1, .to=F3 };

	parse_fen(STARTPOS, &p, &sf);
	reset_records();

	// A null move is searched at the same ply as the real moves that follow
	// it. It must not leak into the records (or into a1a1) as a quiet.
	record_move(rec, &p, NULL_MOVE, 0);
	record_move(rec, &p, m, 0);
	update_histories(&hist, &p, rec, m, LOWER, 1, 0);

	test_eq(hist.main[WHITE][A1][A1], 0,
		"null move must not update the a1a1 history slot");
	test_ne(hist.main[WHITE][G1][F3], 0,
		"the real move should still update its history slot");

	return TEST_SUCCESS;
}

TEST(en_passant_capture_uses_captured_pawn_history_bucket)
{
	position p;
	state_frame sf;
	move m = { .from=E5, .to=D6, .type=EN_PASSANT };

	parse_fen("4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1", &p, &sf);
	reset_records();

	record_move(rec, &p, m, 0);
	update_histories(&hist, &p, rec, m, LOWER, 1, 0);

	test_ne(hist.capture[WHITE_PAWN][D6][PAWN], 0,
		"en passant should update the captured pawn's bucket");
	test_eq(hist.capture[WHITE_PAWN][D6][NONE], 0,
		"en passant must not fall into the NONE bucket");

	return TEST_SUCCESS;
}

TEST(history_is_updated_on_exact_bound)
{
	position p;
	state_frame sf;
	move m = { .from=G1, .to=F3 };

	parse_fen(STARTPOS, &p, &sf);
	reset_records();

	record_move(rec, &p, m, 0);
	update_histories(&hist, &p, rec, m, EXACT, 1, 0);

	test_ne(hist.main[WHITE][G1][F3], 0,
		"exact-bound best move should update history");

	return TEST_SUCCESS;
}
