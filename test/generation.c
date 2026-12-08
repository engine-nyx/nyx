// Copyright (c) 2026 Kilian Chung
// SPDX-License-Identifier: NLPL

#include <nyx/attacks.h>
#include <nyx/generation.h>
#include <nyx/position.h>
#include <nyx/types.h>
#include <nyx/utils.h>
#include <test/base.h>

BEFORE()
{
	attacks_init();
	generation_init();
	return TEST_SUCCESS;
}

static struct test_result
check_legal_count(const position *pos, usize expected)
{
	move ms[MAX_MOVES];
	usize n;
	char *msg;

	n = generate_legals(pos, ms);

	if (n == expected)
		return TEST_SUCCESS;

	msg = test_malloc(96);
	if (msg == nullptr) return TEST_FAILURE("test: test_malloc failed");
	snprintf(msg, 96, "expected %zu legal moves, got %zu", expected, n);
	return TEST_FAILURE(msg);
}

static struct test_result
check_legal_count_fen(const char *fen, usize expected)
{
	position pos;
	state_frame sf;

	parse_fen(fen, &pos, &sf);

	return check_legal_count(&pos, expected);
}

static bool
has_legal_move(const position *pos, square from, square to, mtype type)
{
	move ms[MAX_MOVES];
	usize i, n;

	n = generate_legals(pos, ms);

	for (i = 0; i < n; ++i)
		if (ms[i].from == from && ms[i].to == to && ms[i].type == type)
			return true;

	return false;
}

// Capturing en passant removes two pawns. Here b5 is the only white pawn
// between the black rook on h5 and the white king on a5, but the black pawn
// on c5 is a second blocker. b5xc6 removes both, so it exposes the king.
TEST(en_passant_illegal_when_removing_second_blocker_exposes_king)
{
	return check_legal_count_fen("7k/8/8/KPp4r/8/8/8/8 w - c6 0 1", 4);
}

// White is in check from the bishop on b2. The en passant capture d5xc6 does
// not answer the check, so it must not be generated as a legal evasion.
TEST(en_passant_illegal_when_king_is_in_check)
{
	return check_legal_count_fen("7k/8/8/2pP4/8/8/1b6/K7 w - c6 0 1", 3);
}

// The complementary case: a safe en passant capture must remain legal.
TEST(en_passant_legal_when_it_does_not_expose_king)
{
	position pos;
	state_frame sf;

	parse_fen("4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1", &pos, &sf);

	test_eq(has_legal_move(&pos, E5, D6, EN_PASSANT), 1,
		"safe en passant capture should be legal");

	return check_legal_count(&pos, 7);
}

TEST(mated_board_has_no_legal_moves_black)
{
	return check_legal_count_fen("7k/6Q1/6K1/8/8/8/8/8 b - - 0 1", 0);
}

TEST(mated_board_has_no_legal_moves_white)
{
	return check_legal_count_fen("7K/6q1/6k1/8/8/8/8/8 w - - 0 1", 0);
}

TEST(non_mated_board_has_legal_moves)
{
	return check_legal_count_fen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", 20);
}

TEST(pawn_check_evasion_check_detection)
{
	position pos;
	state_frame sf;
	move m;

	parse_fen("8/1p6/5k2/2K5/8/8/R7/8 b - - 0 1", &pos, &sf);
	m = (move) { .from=B7, .to=B6 };
	do_move(&pos, m, &sf);

	return check_legal_count(&pos, 8);
}
