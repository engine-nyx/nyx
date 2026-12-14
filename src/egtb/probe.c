#include <nyx/egtb/probe.h>
#include <nyx/position.h>
#include <nyx/types.h>
#include <nyx/utils.h>

constexpr usize NUM_SYMMETRIES = 8;
static square SYMMETRY_MAP[NUM_SYMMETRIES][NUM_SQUARES];
static unsigned SYMMETRY[NUM_SQUARES];

static bitboard
next_biggest_piece_bb(const position *pos, bitboard mask)
{
	color c;
	ptype pt;
	bitboard bb;

	for (c = 0; c < NUM_COLORS; ++c)
	{
		for (pt = KING; pt >= PAWN; --pt)
		{
			bb = pos->by_color[c] & pos->by_ptype[pt] & mask;

			if (bb) return bbsq(lsb(bb));
		}
	}

	return EMPTYBB;
}

static usize
num_pawns(const position *pos)
{
	return popcnt(pos->by_ptype[PAWN]);
}

static const square *
symmetry_of(const position *pos)
{
	square sq;
	unsigned file, rank;
	usize sym;
	bitboard bb, mask;

	sq = king_square(pos, WHITE);
	file = file_of(sq);
	rank = rank_of(sq);
	sym = 0;
	mask = ~bbsq(sq);

	if (file >= 4) sym += 1;
	if (rank >= 4) sym += 2;
	if (file == rank)
	{
		while ((bb = next_biggest_piece_bb(pos, mask)))
		{
			mask ^= bb;
			sq = lsb(bb);

			if (file_of(sq) == rank_of(sq))
				continue;

			if (file_of(sq) > rank_of(sq))
				sym += 4;

			break;
		}
	}
	else if (file > rank) sym += 4;

	if (num_pawns(pos))
		sym &= 1;

	return SYMMETRY_MAP[sym];
}

u64
encode(const position *pos)
{
	u64 index;
	bitboard bb, mask;
	square sq;
	const square *symmetry;

	index = 0;
	mask = FULLBB;
	symmetry = symmetry_of(pos);

	while ((bb = next_biggest_piece_bb(pos, mask)))
	{
		mask ^= bb;
		sq = lsb(bb);

		if (ptype_of(pos->by_square[sq]) == PAWN)
			index = (index * 48) + symmetry[sq - 8];
		else
			index = (index * 64) + symmetry[sq];
	}

	return index;
}

position decode(u64 index);

void
egtb_init(void)
{
	unsigned file, rank;

	for (file = 0; file < 8; ++file)
	{
		for (rank = 0; rank < 8; ++rank)
		{
			SYMMETRY_MAP[0][square_of(file, rank)] = square_of(file, rank);
			SYMMETRY_MAP[1][square_of(file, rank)] = square_of(7 - file, rank);
			SYMMETRY_MAP[2][square_of(file, rank)] = square_of(file, 7 - rank);
			SYMMETRY_MAP[3][square_of(file, rank)] = square_of(7 - file, 7 - rank);
			SYMMETRY_MAP[4][square_of(file, rank)] = square_of(rank, file);
			SYMMETRY_MAP[5][square_of(file, rank)] = square_of(7 - rank, file);
			SYMMETRY_MAP[6][square_of(file, rank)] = square_of(rank, 7 - file);
			SYMMETRY_MAP[7][square_of(file, rank)] = square_of(7 - rank, 7 - file);
		}
	}
}
