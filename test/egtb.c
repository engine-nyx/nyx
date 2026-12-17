// Copyright (c) 2026 Kilian Chung
// SPDX-License-Identifier: NLPL

#include <string.h>
#include <nyx/attacks.h>
#include <nyx/egtb.h>
#include <nyx/generation.h>
#include <nyx/position.h>
#include <nyx/types.h>
#include <nyx/utils.h>
#include <test/base.h>

// `decode' is part of the EGTB API but is not declared in the public header
// yet.
void decode(position *pos, state_frame *sf, u64 index, const char *men);

BEFORE()
{
	attacks_init();
	generation_init();
	position_init();
	egtb_init();
	return TEST_SUCCESS;
}

static struct test_result
check_round_trip(const char *fen, const char *men)
{
	position original, decoded;
	state_frame original_sf, decoded_sf;
	u64 index;

	original = (position) {};
	decoded = (position) {};
	original_sf = (state_frame) {};
	decoded_sf = (state_frame) {};

	parse_fen(fen, &original, &original_sf);
	index = encode(&original);
	decode(&decoded, &decoded_sf, index, men);

	if (memcmp(original.by_square, decoded.by_square, sizeof original.by_square))
		return TEST_FAILURE("board contents differ after encode/decode");
	if (memcmp(original.by_color, decoded.by_color, sizeof original.by_color))
		return TEST_FAILURE("piece colors differ after encode/decode");
	if (memcmp(original.by_ptype, decoded.by_ptype, sizeof original.by_ptype))
		return TEST_FAILURE("piece types differ after encode/decode");
	if (original.stm != decoded.stm)
		return TEST_FAILURE("side to move differs after encode/decode");

	return TEST_SUCCESS;
}

// White king on b1: lower-left quadrant, bottom-right triangle.
TEST(round_trip_king_vs_king)
{
	return check_round_trip("8/8/8/8/8/8/8/1K5k w - - 0 1", "KvK");
}

// White king on c1.
TEST(round_trip_king_queen_vs_king)
{
	return check_round_trip("7k/8/8/8/4Q3/8/8/2K5 w - - 0 1", "KQvK");
}

// White king on d1.
TEST(round_trip_king_rook_vs_king_rook)
{
	return check_round_trip("7k/8/8/8/8/8/7r/R2K4 w - - 0 1", "KRvKR");
}

// Two identical white pieces.
TEST(round_trip_king_two_rooks_vs_king)
{
	return check_round_trip("7k/8/8/8/8/8/8/R1K3R1 w - - 0 1", "KRRvK");
}

// White king on c2 and pawns on both sides.
TEST(round_trip_king_pawn_vs_king_pawn)
{
	return check_round_trip("7k/8/8/3p4/4P3/8/2K5/8 w - - 0 1", "KPvKP");
}

// Two identical white pawns.
TEST(round_trip_king_two_pawns_vs_king)
{
	return check_round_trip("7k/8/8/8/8/8/PP6/2K5 w - - 0 1", "KPPvK");
}

// Two identical black pawns.
TEST(round_trip_king_vs_king_two_pawns)
{
	return check_round_trip("7k/8/8/4pp2/8/8/8/1K6 w - - 0 1", "KvKPP");
}

// Knight and bishop on the board.
TEST(round_trip_knight_vs_bishop)
{
	return check_round_trip("7k/6b1/8/8/8/8/8/1N1K4 w - - 0 1", "KNvKB");
}

// White king on the a1-h8 diagonal.  The position is invariant under the
// diagonal transpose used by the symmetry tiebreak, so a round trip must
// reproduce it exactly.
TEST(round_trip_tiebreak_a1_h8)
{
	return check_round_trip("7k/8/8/8/8/8/8/K7 w - - 0 1", "KvK");
}

// White king on b2, again on the symmetry diagonal.
TEST(round_trip_tiebreak_b2_g7)
{
	return check_round_trip("8/6k1/8/8/8/8/1K6/8 w - - 0 1", "KvK");
}
