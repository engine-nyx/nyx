#include <assert.h>
#include <nyx/attacks.h>
#include <nyx/egtb.h>
#include <nyx/generation.h>
#include <nyx/position.h>
#include <nyx/types.h>
#include <nyx/utils.h>
#include <stdlib.h>
#include <string.h>

static unsigned C[NUM_SQUARES + 1][MAX_MEN + 1];

typedef struct
{
	usize bytes, pad;
	bool empty;
	char *data;
} bitmap;

static bitmap
bitmap_of(usize bits)
{
	bitmap bm;

	bm.empty = true;
	bm.pad = 7 - ((bits + 7) % 8);
	bm.bytes = (bits + 7) / 8;
	bm.data = calloc(bm.bytes, 1);
	assert(bm.data);

	return bm;
}

static void
bm_set(bitmap bm, usize index)
{
	usize byte, bit;

	bm.empty = false;
	byte = index / 8;
	bit  = index % 8;
	assert(byte < bm.bytes);

	bm.data[byte] |= 1 << bit;
}

static bool
bm_get(bitmap bm, usize index)
{
	usize byte, bit;

	byte = index / 8;
	bit  = index % 8;

	assert(byte < bm.bytes);
	return bm.data[byte] & (1 << bit);
}

static void
bm_clear(bitmap bm)
{
	bm.empty = true;
	memset(bm.data, 0, bm.bytes);
}

enum symmetry_axis
{
	IDENTICAL = 0,
	VERTICAL = 1,
	HORIZONTAL = 2,
	DIAGONAL = 4,
	TIEBREAK = 8,
};
constexpr usize NUM_SYMMETRIES = 8;
static square SYMMETRY_MAP[NUM_SYMMETRIES][NUM_SQUARES];
static const unsigned SYMMETRY[NUM_SQUARES] =
{
	 8,  0,  0,  0,  1,  1,  1,  9,
	 4,  8,  0,  0,  1,  1,  9,  5,
	 4,  4,  8,  0,  1,  9,  5,  5,
	 4,  4,  4,  8,  9,  5,  5,  5,
	 6,  6,  6, 10, 11,  7,  7,  7,
	 6,  6, 10,  2,  3, 11,  7,  7,
	 6, 10,  2,  2,  3,  3, 11,  7,
	10,  2,  2,  2,  3,  3,  3, 11,
};
static const unsigned WHITE_KING_INDEX[NUM_SQUARES] =
{
	                              [D4] = 9,
	                    [C3] = 7, [D3] = 8,
	          [B2] = 4, [C2] = 5, [D2] = 6,
	[A1] = 0, [B1] = 1, [C1] = 2, [D1] = 3,
};
static const square WHITE_KING_INDEX_INVERSE[10] = { A1, B1, C1, D1, B2, C2, D2, C3, D3, D4 };

static pctype
next_pctype(const position *pos, bitboard mask)
{
	color c;
	ptype pt;

	for (c = 0; c < NUM_COLORS; ++c)
	{
		for (pt = KING; pt >= PAWN; --pt)
		{
			if (pos->by_color[c] & pos->by_ptype[pt] & mask)
				return pctype_of(pt, c);
		}
	}

	return EMPTY;
}

static void
bubble_sort(square *sqs, usize num_men)
{
	usize i;
	square swap;

	for (i = num_men - 1; i; --i)
	{
		if (sqs[i] >= sqs[i - 1])
			break;

		swap = sqs[i];
		sqs[i] = sqs[i - 1];
		sqs[i - 1] = swap;
	}
}

static u64
index_of(const position *pos, unsigned symmetry)
{
	u64 index;
	bitboard mask, bb;
	pctype pc;
	unsigned man;
	square sqs[MAX_MEN + 1];

	index = 0;
	mask = FULLBB;

	while ((pc = next_pctype(pos, mask)))
	{
		bb = pos->by_color[color_of(pc)] & pos->by_ptype[ptype_of(pc)];
		mask &= ~bb;

		assert(bb);
		assert(popcnt(bb) <= MAX_MEN);

		for (man = 0; bb; ++man)
		{
			sqs[man] = SYMMETRY_MAP[symmetry][pop_lsb(&bb)];
			bubble_sort(sqs, man + 1);
		}

		if (pc == WHITE_KING)
		{
			assert(man == 1);
			assert(index == 0);

			// white king's index is always on left side (with pawns)
			// or in lower left triangle (no pawns)
			index = pos->by_ptype[PAWN] ?
				(rank_of(sqs[0]) << 2) | (sqs[0] & 3) :
				WHITE_KING_INDEX[sqs[0]];
		}
		else
		{
			// domain expansion
			index *= C[ptype_of(pc) == PAWN ? 48 : 64][man];

			while (man--)
				index += C[sqs[man] - (ptype_of(pc) == PAWN ? 8 : 0)][man + 1];
		}
	}

	return index;
}

u64
encode(const position *pos)
{
	unsigned sym;
	u64 index, tie[2];

	sym = SYMMETRY[king_square(pos, WHITE)];

	if (pos->by_ptype[PAWN])
	{
		index = index_of(pos, sym & VERTICAL);
	}
	else if (!(sym & TIEBREAK))
	{
		index = index_of(pos, sym);
	}
	else
	{
		tie[0] = index_of(pos, (sym & ~TIEBREAK) & ~DIAGONAL);
		tie[1] = index_of(pos, (sym & ~TIEBREAK) | DIAGONAL);
		index = MIN(tie[0], tie[1]);
	}

	return (index << 1) + white_black(0, 1, pos->stm);
}

static unsigned
binomial_coefficient_binary_search(unsigned le, unsigned men)
{
	unsigned step;
	unsigned guess;

	guess = NUM_SQUARES / 2;
	for (step = guess / 2; step; step /= 2)
	{
		if (C[guess][men] <= le)
			guess += step;
		else
			guess -= step;

		assert(guess < NUM_SQUARES);
	}

	if (C[guess][men] > le)
		--guess;

	assert(C[guess][men] <= le && (guess == NUM_SQUARES - 1 || C[guess + 1][men] > le));

	return guess;
}

void
decode(position *pos, state_frame *sf, u64 index, const char *men)
{
	usize i, num_men, group_size;
	color c;
	ptype pt;
	pctype pc;
	square sq;
	u64 group;
	bool has_pawns;

	*pos = (position) { .sf=sf };
	pos->stm = index & 1;
	index >>= 1;

	has_pawns = false;
	c = BLACK;
	num_men = strlen(men);

	for (i = strlen(men) - 1; i < num_men; --i)
	{
		switch (men[i])
		{
		case 'K': pt = KING; break;
		case 'Q': pt = QUEEN; break;
		case 'R': pt = ROOK; break;
		case 'B': pt = BISHOP; break;
		case 'N': pt = KNIGHT; break;
		case 'P': pt = PAWN; has_pawns = true; break;
		case 'v': c = WHITE; continue;
		default: assert(false); break;
		}

		pc = pctype_of(pt, c);

		for (group_size = 1; i >= group_size && men[i] == men[i - group_size]; ++group_size);
		i -= group_size - 1;

		if (pc == WHITE_KING)
		{
			assert(group_size == 1);
			assert(index < (has_pawns ? 32 : 10));

			if (has_pawns)
				sq = square_of(index & BITMASK(2), index >> 2);
			else
				sq = WHITE_KING_INDEX_INVERSE[index];
			index = 0;

			put_piece(pos, pc, sq);
			continue;
		}

		group = index % C[pt == PAWN ? 48 : 64][group_size];
		index = index / C[pt == PAWN ? 48 : 64][group_size];

		for (; group_size; --group_size)
		{
			sq = binomial_coefficient_binary_search(group, group_size);
			group -= C[sq][group_size];
			sq += ptype_of(pc) == PAWN ? 8 : 0;

			put_piece(pos, pc, sq);
		}
	}
}

static bitmap
terminals_rec(position *pos, pctype *pc, usize *group_size, bitmap bm)
{
	square sqs[MAX_MEN + 1], sq_limit;
	usize man;
	color c;

	if (!*pc || !*group_size)
	{
		for (c = 0; c < NUM_COLORS; ++c)
		{
			pos->stm = c;
			pos->sf->checkers = attackers_to(pos, king_square(pos, c)) & pos->by_color[other_color(c)];
			finalize_position(pos);
			if (is_mated(pos))
				bm_set(bm, encode(pos));
		}

		return bm;
	}

	man = 0;
	sqs[man] = ptype_of(*pc) == PAWN ? 8 : 0;
	sq_limit = ptype_of(*pc) == PAWN ? NUM_SQUARES - 8 : NUM_SQUARES;

	while (true)
	{
		if (man == *group_size || sqs[man] == sq_limit)
		{
			if (!man--)
				break;

			remove_piece(pos, sqs[man]);
			++sqs[man];
			continue;
		}

		if (pos->by_square[sqs[man]] != EMPTY)
		{
			++sqs[man];
			continue;
		}

		put_piece(pos, *pc, sqs[man]);
		++man;

		if (man == *group_size)
		{
			terminals_rec(pos, pc + 1, group_size + 1, bm);
		}
		else
		{
			sqs[man] = sqs[man - 1] + 1;
		}
	}

	return bm;
}

static bitmap
terminals(const char *men)
{
	usize group_size;
	usize bits;
	usize i, j;
	ptype pt;
	color c;
	bool has_pawns;

	pctype pcs[MAX_MEN + 2];
	usize group_sizes[MAX_MEN + 2];
	position *pos;
	state_frame *sf;

	has_pawns = false;
	bits = 1;
	c = WHITE;

	for (j = i = 0; men[i]; ++i)
	{
		switch (men[i])
		{
		case 'K': pt = KING; break;
		case 'Q': pt = QUEEN; break;
		case 'R': pt = ROOK; break;
		case 'B': pt = BISHOP; break;
		case 'N': pt = KNIGHT; break;
		case 'P': pt = PAWN; has_pawns = true; break;
		case 'v': c = BLACK; continue;
		default: assert(false); break;
		}

		for (group_size = 1; men[i] == men[i + group_size]; ++group_size);
		i += group_size - 1;

		pcs[j] = pctype_of(pt, c);
		group_sizes[j] = group_size;
		++j;

		bits *= C[pt == PAWN ? 48 : 64][group_size];
	}
	bits = (bits / 64) * (has_pawns ? 32 : 10); // symmetry compression
	bits *= 2; // stm encoding

	pcs[j] = EMPTY;
	group_sizes[j] = 0;
	sf = &(state_frame) {};
	pos = &(position) { .sf=sf };

	return terminals_rec(pos, pcs, group_sizes, bitmap_of(bits));
}

/* TODO:
 * - en passant
 * - applying wins/losses from bm to table
 * - generate unmoves (pawn backwards moves specifically)
 */
struct endgame_table
egtable(const char *men)
{
	usize domain, current, i;
	struct endgame_table egt;
	bitmap frontier[2];
	position *pos;
	state_frame sf[2];
	move ms[MAX_MOVES];

	current = 0;
	frontier[current] = terminals(men);
	domain = (frontier[current].bytes * 8) - frontier[current].pad;
	egt.data = calloc((domain + 3) / 4, 1);
	strncpy(egt.men, men, MAX_MEN + 1);

	while (!frontier[current].empty)
	{
		for (i = 0; i < frontier[current].bytes * 8; ++i)
		{
			if (!bm_get(frontier[current], i))
				continue;

			decode(pos, sf, i, men);

			// forwards
			generate_legals(pos, ms);
			for (move m : ms)
			{
				// check if all win, all loss, or inconclusive
				do_move(pos, m, sf + 1);
				if (m.type == EN_PASSANT || pos->by_square[m.to] != EMPTY)
				{
					// check smaller
				}
				else if (m.type == PROMOTION)
				{
					// check sibling table
				}
				else
				{

				}
				undo_move(pos, m);
			}

			// backwards
			generate_legals(pos, ms);
			for (move m : ms)
			{
				if (m.type != NORMAL || pos->by_square[m.to] != EMPTY)
					continue;

				do_move(pos, m, sf + 1);
				if (egt.data[i] == UNKNOWN) // TODO: impl egt_set()
					bm_set(frontier[current ^ 1], encode(pos));
				undo_move(pos, m);
			}
		}

		bm_clear(frontier[current]);
		current ^= 1;
	}

	return egt;
}

void
egtb_init(void)
{
	unsigned file, rank, man;
	square sq;

	for (file = 0; file < 8; ++file)
	{
		for (rank = 0; rank < 8; ++rank)
		{
			sq = square_of(file, rank);

			SYMMETRY_MAP[0][sq] = square_of(file, rank);
			SYMMETRY_MAP[1][sq] = square_of(7 - file, rank);
			SYMMETRY_MAP[2][sq] = square_of(file, 7 - rank);
			SYMMETRY_MAP[3][sq] = square_of(7 - file, 7 - rank);
			SYMMETRY_MAP[4][sq] = square_of(rank, file);
			SYMMETRY_MAP[5][sq] = square_of(rank, 7 - file);
			SYMMETRY_MAP[6][sq] = square_of(7 - rank, file);
			SYMMETRY_MAP[7][sq] = square_of(7 - rank, 7 - file);

			C[sq][0] = 1;
		}
	}
	C[64][0] = 1;

	for (man = 1; man <= MAX_MEN; ++man)
	{
		for (sq = man; sq < NUM_SQUARES + 1; ++sq)
		{
			C[sq][man] = C[sq - 1][man - 1] + C[sq - 1][man];
		}
	}
}
