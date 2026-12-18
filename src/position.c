// Copyright (c) 2026 Kilian Chung
// SPDX-License-Identifier: NLPL

#include <assert.h>
#include <nyx/attacks.h>
#include <nyx/generation.h>
#include <nyx/int.h>
#include <nyx/position.h>
#include <nyx/types.h>
#include <nyx/utils.h>
#include <stdlib.h>

static u64 zobrist_piece_square[12][64];
static u64 zobrist_stm;
static u64 zobrist_ep[8];
static u64 zobrist_castling[16];

static inline u64
zobrist_of(pctype pc, square sq)
{
	usize pc_idx;

	pc_idx = (ptype_of(pc) - 1) + (color_of(pc) * 6);

	return zobrist_piece_square[pc_idx][sq];
}

static inline u64
random_key(void)
{
	return (u64)
		((rand() & BITMASK(16)) << 48) |
		((rand() & BITMASK(16)) << 32) |
		((rand() & BITMASK(16)) << 16) |
		((rand() & BITMASK(16)) << 00) ;
}

void
position_init(void)
{
	square sq;
	unsigned piece, file, cr;

	for (piece = 0; piece < 12; ++piece)
	{
		for (sq = 0; sq < NUM_SQUARES; ++sq)
		{
			zobrist_piece_square[piece][sq] = random_key();
		}
	}

	zobrist_stm = random_key();

	for (file = 0; file < 8; ++file)
		zobrist_ep[file] = random_key();

	for (cr = 0; cr < 16; ++cr)
		zobrist_castling[cr] = random_key();
}

square
king_square(const position *pos, color c)
{
	return lsb(pos->by_ptype[KING] & pos->by_color[c]);
}

static int PIECE_VALUE[NUM_PIECE_COLORED_TYPES] =
{
	[EMPTY] = 0,

	[WHITE_PAWN]   = 100,
	[WHITE_KNIGHT] = 320,
	[WHITE_BISHOP] = 330,
	[WHITE_ROOK]   = 500,
	[WHITE_QUEEN]  = 900,
	[WHITE_KING]   = oo,

	[BLACK_PAWN]   = -100,
	[BLACK_KNIGHT] = -320,
	[BLACK_BISHOP] = -330,
	[BLACK_ROOK]   = -500,
	[BLACK_QUEEN]  = -900,
	[BLACK_KING]   = -oo,
};

void
put_piece(position *p, pctype pc, square sq)
{
	p->by_square[sq] = pc;
	p->by_ptype[ALL]          |= bbsq(sq);
	p->by_ptype[ptype_of(pc)] |= bbsq(sq);
	p->by_color[color_of(pc)] |= bbsq(sq);

	p->sf->material += PIECE_VALUE[pc];
	p->key ^= zobrist_of(pc, sq);
}

void
remove_piece(position *p, square sq)
{
	pctype pc;

	pc = p->by_square[sq];

	p->by_square[sq] = EMPTY;
	p->by_ptype[ALL]          ^= bbsq(sq);
	p->by_ptype[ptype_of(pc)] ^= bbsq(sq);
	p->by_color[color_of(pc)] ^= bbsq(sq);

	p->sf->material -= PIECE_VALUE[pc];
	p->key ^= zobrist_of(pc, sq);
}

static void
move_piece(position *p, square from, square to)
{
	pctype pc;
	bitboard from_to;

	pc = p->by_square[from];
	from_to = bbsq(from) | bbsq(to);

	p->by_square[from] = EMPTY;
	p->by_square[to]   = pc;
	p->by_ptype[ALL]          ^= from_to;
	p->by_ptype[ptype_of(pc)] ^= from_to;
	p->by_color[color_of(pc)] ^= from_to;

	p->key ^= zobrist_of(pc, from) ^ zobrist_of(pc, to);
}

static void
swap_piece(position *p, pctype pc, square sq)
{
	remove_piece(p, sq);
	put_piece(p, pc, sq);
}

extern bitboard between_lut[NUM_SQUARES][NUM_SQUARES];
extern bitboard dia_straight_lut[NUM_SQUARES][NUM_SQUARES];
castling_rights castling_rights_mask[NUM_SQUARES] =
{
	[A1] = WHITE_OOO,
	[E1] = WHITE_CASTLING,
	[H1] = WHITE_OO,
	[A8] = BLACK_OOO,
	[E8] = BLACK_CASTLING,
	[H8] = BLACK_OO,
};

static void
update_blockers(position *p, color c)
{
	square ksq, sniper;
	bitboard snipers, occ, line;

	ksq = king_square(p, c);
	snipers = EMPTYBB;
	snipers |= attacks_rook  (ksq, EMPTYBB) & (p->by_ptype[QUEEN] | p->by_ptype[ROOK]);
	snipers |= attacks_bishop(ksq, EMPTYBB) & (p->by_ptype[QUEEN] | p->by_ptype[BISHOP]);
	snipers &= p->by_color[other_color(c)];
	occ = p->by_ptype[ALL] ^ snipers;

	p->sf->blockers[c] = EMPTYBB;
	p->sf->pinners[other_color(c)] = EMPTYBB;
	while (snipers)
	{
		sniper = pop_lsb(&snipers);
		line = between_lut[sniper][ksq] & occ;

		if (popcnt(line) == 1)
		{
			p->sf->blockers[c] |= line;
			if (line & p->by_color[c])
				p->sf->pinners[other_color(c)] |= bbsq(sniper);
		}
	}
}

static void
update_check_squares(position *p)
{
	square ksq;
	bitboard occ;
	color us;

	us = other_color(p->stm);
	ksq = king_square(p, us);
	occ = p->by_ptype[ALL];

	p->sf->check_squares[PAWN]   = attacks_pawn  (ksq, us);
	p->sf->check_squares[KNIGHT] = attacks_knight(ksq);
	p->sf->check_squares[BISHOP] = attacks_bishop(ksq, occ);
	p->sf->check_squares[ROOK]   = attacks_rook  (ksq, occ);
	p->sf->check_squares[QUEEN]  = attacks_queen (ksq, occ);
	p->sf->check_squares[KING]   = EMPTYBB;
}

bool
gives_check(const position *pos, move m)
{
	color them;
	bitboard occ, ksq, attacks;

	them = other_color(pos->stm);
	ksq = king_square(pos, them);

	assert(pos->by_square[m.from] != EMPTY);

	// direct check
	if (pos->sf->check_squares[ptype_of(pos->by_square[m.from])] & bbsq(m.to))
		return true;

	// discovered check
	if (pos->sf->blockers[them] & bbsq(m.from))
		return !(dia_straight_lut[m.from][m.to] & bbsq(ksq)) || m.type == CASTLING;

	switch (m.type)
	{
	case NORMAL:
		return false;

	case PROMOTION:
		attacks = attacks_piece(promtype_of(m), m.to, pos->by_ptype[ALL] ^ bbsq(m.from));
		return attacks & bbsq(king_square(pos, them));

	case EN_PASSANT:
		occ = pos->by_ptype[ALL];
		occ ^= bbsq(square_of(file_of(m.to), rank_of(m.from)));
		occ ^= bbsq(m.from);
		occ |= bbsq(m.to);

		attacks = EMPTYBB;
		attacks |= attacks_rook  (ksq, occ) & (pos->by_ptype[QUEEN] | pos->by_ptype[ROOK]);
		attacks |= attacks_bishop(ksq, occ) & (pos->by_ptype[QUEEN] | pos->by_ptype[BISHOP]);

		return attacks & pos->by_color[pos->stm];

	case CASTLING:
		return pos->sf->check_squares[ROOK] &
			bbsq(square_of(m.from < m.to ? F1 : D1, rank_of(m.from)));
	}

	assert(false);
	return false;
}

static inline bool
en_passant_capturable(const position *p, move m)
{
	color them;
	square ep, ksq;
	bitboard their_attacks, prev_blockers;
	bool we_discover, they_cover;

	them = other_color(p->stm);
	ep = (m.from + m.to) / 2;
	their_attacks =
		attacks_pawn(ep, p->stm) &
		p->by_ptype[PAWN] &
		p->by_color[them];

	if (!their_attacks) return false;

	ksq = king_square(p, them);
	prev_blockers = p->sf->previous->blockers[them];

	we_discover = (prev_blockers & bbsq(m.from)) && file_of(m.from) != file_of(ksq);
	they_cover = their_attacks & (~prev_blockers | dia_straight_lut[ksq][ep]);

	return !we_discover && they_cover;
}

static void do_null_move(position *pos, state_frame *sf);

void
do_move(position *p, move m, state_frame *sf)
{
	color them;
	pctype pc;
	bool check;

	if (is_null(m))
	{
		do_null_move(p, sf);
		return;
	}

	assert(color_of(p->by_square[m.from]) == p->stm && "Wrong color moved");

	*sf = *p->sf;
	sf->previous = p->sf;
	p->sf = sf;
	sf->key = p->key;

	them = other_color(p->stm);
	pc = p->by_square[m.from];
	sf->capture = captured_piece(p, m);
	check = gives_check(p, m);

	if (ptype_of(pc) == PAWN || sf->capture) sf->rule50 = 0;
	else ++sf->rule50;

	switch (m.type)
	{
	case CASTLING:
		// king
		move_piece(p, m.from, m.to);
		// rook
		move_piece(p, m.from + (m.from < m.to ? +3 : -4), (m.from + m.to) / 2);
		break;
	case PROMOTION:
		pc = pctype_of(promtype_of(m), p->stm);

		if (sf->capture)
		{
			remove_piece(p, m.from);
			swap_piece(p, pc, m.to);
		}
		else
		{
			remove_piece(p, m.from);
			put_piece(p, pc, m.to);
		}
		break;
	case NORMAL:
		if (sf->capture)
			remove_piece(p, m.to);
		move_piece(p, m.from, m.to);
		break;
	case EN_PASSANT:
		remove_piece(p, p->sf->ep + white_black(-8, +8, p->stm));
		move_piece(p, m.from, m.to);
		break;
	}

	if (sf->ep != NO_EP)
	{
		p->key ^= zobrist_ep[file_of(sf->ep)];
		sf->ep = NO_EP;
	}
	if (ptype_of(pc) == PAWN && (m.from ^ m.to) == 16 && en_passant_capturable(p, m))
	{
		sf->ep = (m.from + m.to) / 2;
		p->key ^= zobrist_ep[file_of(sf->ep)];
	}

	p->key ^= zobrist_castling[p->sf->castle];
	p->sf->castle &= ~(castling_rights_mask[m.from] | castling_rights_mask[m.to]);
	p->key ^= zobrist_castling[p->sf->castle];

	sf->checkers = check ? attackers_to(p, king_square(p, them)) & p->by_color[p->stm] : 0;

	p->stm = them;
	p->key ^= zobrist_stm;
	++p->ply; ++p->root_ply; p->root_fullmove += white_black(1, 0, p->stm);

	finalize_position(p);

	assert(popcnt(p->by_ptype[KING]) == 2 && "There should always be two kings on the board");
}

void
finalize_position(position *p)
{
	update_blockers(p, WHITE);
	update_blockers(p, BLACK);
	update_check_squares(p);
}

void
undo_move(position *p, move m)
{
	--p->ply; --p->root_ply; p->root_fullmove -= white_black(1, 0, p->stm);
	p->stm = other_color(p->stm);

	if (!is_null(m))
	{
		switch (m.type)
		{
		case CASTLING:
			// king
			move_piece(p, m.to, m.from);
			// rook
			move_piece(p, (m.from + m.to) / 2, m.from + (m.from < m.to ? +3 : -4));
			break;
		case PROMOTION:
			swap_piece(p, pctype_of(PAWN, p->stm), m.to);
			move_piece(p, m.to, m.from);
			if (p->sf->capture)
				put_piece(p, p->sf->capture, m.to);
			break;
		case EN_PASSANT:
			put_piece(p, p->sf->capture, m.to + white_black(-8, +8, p->stm));
			move_piece(p, m.to, m.from);
			break;
		case NORMAL:
			move_piece(p, m.to, m.from);
			if (p->sf->capture)
				put_piece(p, p->sf->capture, m.to);
			break;
		}
	}

	p->key = p->sf->key;
	p->sf = p->sf->previous;
}

static void
do_null_move(position *pos, state_frame *sf)
{
	*sf = *pos->sf;
	sf->previous = pos->sf;
	pos->sf = sf;
	sf->key = pos->key;
	++sf->rule50;
	if (sf->ep != NO_EP)
	{
		pos->key ^= zobrist_ep[file_of(sf->ep)];
		sf->ep = NO_EP;
	}
	pos->stm = other_color(pos->stm);
	pos->key ^= zobrist_stm;
	++pos->ply; ++pos->root_ply; pos->root_fullmove += white_black(1, 0, pos->stm);
	update_check_squares(pos);
}

// we assume no check
bool
is_legal(const position *pos, move m)
{
	color us, them;
	pctype pc;
	bitboard enemy, occ; // TODO: check if should use attackers_to or attackers_exist

	us = pos->stm;
	them = other_color(us);
	pc = pos->by_square[m.from];
	enemy = pos->by_color[them];

	if (m.type == CASTLING)
		return !((attackers_to(pos, m.to) | attackers_to(pos, (m.from + m.to) / 2)) & enemy);

	if (ptype_of(pc) == KING)
		return !attackers_exist(pos, m.to, pos->by_ptype[ALL] ^ bbsq(m.from), them);

	if (m.type == EN_PASSANT)
	{
		// remove captured pawn; move attacking pawn
		occ = pos->by_ptype[ALL];
		occ ^= bbsq(m.from) | bbsq(m.to + white_black(-8, +8, us));
		occ |= bbsq(m.to);

		return !(attackers_explicit(pos, king_square(pos, us), occ) & enemy & ~pos->by_ptype[PAWN]);
	}

	if (!(pos->sf->blockers[us] & bbsq(m.from)))
		return true;

	return dia_straight_lut[m.from][m.to] & bbsq(king_square(pos, us));
}

bool
is_pseudo_legal(const position *pos, move m)
{
	move ms[MAX_MOVES];
	usize generated, i;
	pctype pc;
	ptype pt;
	bool is_capture_pawn, is_single_pawn, is_double_pawn;

	if (m.type != NORMAL)
	{
		generated = generate(in_check(pos) ? EVASIONS : NON_EVASIONS, pos, ms);

		for (i = 0; i < generated; ++i)
			if (ms[i].raw == m.raw)
				return true;
		return false;
	}

	assert(!m.prom && "Prom field of normal move should be empty");

	pc = pos->by_square[m.from];
	pt = ptype_of(pc);

	if (pc == EMPTY || color_of(pc) != pos->stm)
		return false;

	if (pos->by_color[pos->stm] & bbsq(m.to))
		return false;

	if (pt == PAWN)
	{
		if (rank_of(m.to) == 0 || rank_of(m.to) == 7)
			return false;

		is_capture_pawn = attacks_pawn(m.from, pos->stm) & pos->by_color[other_color(pos->stm)] & bbsq(m.to);
		is_single_pawn = m.to == m.from + white_black(+8, -8, pos->stm) && pos->by_square[m.to] == EMPTY;
		is_double_pawn = m.to == m.from + white_black(+16, -16, pos->stm) && pos->by_square[m.to] == EMPTY &&
			rank_of(m.from) == white_black(1, 6, pos->stm) && pos->by_square[m.from + white_black(+8, -8, pos->stm)] == EMPTY;

		if (!(is_capture_pawn || is_single_pawn || is_double_pawn))
			return false;
	}
	else if (!(attacks_piece(pt, m.from, pos->by_ptype[ALL]) & bbsq(m.to)))
		return false;

	if (in_check(pos) && pt != KING)
	{
		// in double check, it's the king that has to move
		if (popcnt(pos->sf->checkers) > 1)
			return false;

		// blocking piece
		if (!(between_lut[lsb(pos->sf->checkers)][king_square(pos, pos->stm)] & bbsq(m.to)))
			return false;
	}

	return true;
}

static bitboard
lowest_piece_bb(const position *pos, bitboard bb)
{
	ptype pt;
	bitboard subset;

	for (pt = PAWN; pt <= KING; ++pt)
	{
		subset = bb & pos->by_ptype[pt];
		if (subset)
			return subset & -subset;
	}

	return EMPTYBB;
}

bool
see_ge(const position *pos, move m, int ge)
{
	int value;
	bitboard attackers, attackers_stm, occ, from_bb;
	color stm;
	ptype pt;

	if (m.type != NORMAL) return 0 >= ge;
	value = PIECE_VALUE[ptype_of(pos->by_square[m.to])] - ge;  // TODO: this piece table queried is PCTYPE indexed instead of PTYPE; Fix later
	if (value < 0) return false;
	value = PIECE_VALUE[ptype_of(pos->by_square[m.from])] - value;
	if (value <= 0) return true;

	occ = pos->by_ptype[ALL] ^ bbsq(m.from) ^ bbsq(m.to);
	stm = other_color(pos->stm);

	for (attackers = attackers_explicit(pos, m.to, occ) & occ; (attackers_stm = attackers & pos->by_color[stm]); stm = other_color(stm))
	{
		// filter out pinned pieces as long as there are pinners
		if (pos->sf->pinners[other_color(stm)] & occ)
		{
			attackers_stm &= ~pos->sf->blockers[stm];
			if (!attackers_stm) break;
		}

		from_bb = lowest_piece_bb(pos, attackers_stm);
		pt = ptype_of(pos->by_square[lsb(from_bb)]);
		value = PIECE_VALUE[pt] - value;
		if (value < (int) (stm == pos->stm))
			return stm == pos->stm;

		occ &= ~from_bb;

		// reveal xray attacks
		switch (pt)
		{
		case PAWN   : attackers |=  attacks_piece(BISHOP, m.to, occ) & (pos->by_ptype[BISHOP] | pos->by_ptype[QUEEN]); break;
		case KNIGHT : break;
		case BISHOP : attackers |=  attacks_piece(BISHOP, m.to, occ) & (pos->by_ptype[BISHOP] | pos->by_ptype[QUEEN]); break;
		case ROOK   : attackers |=  attacks_piece(ROOK  , m.to, occ) & (pos->by_ptype[ROOK]   | pos->by_ptype[QUEEN]); break;
		case QUEEN  : attackers |= (attacks_piece(BISHOP, m.to, occ) & pos->by_ptype[BISHOP]) | (attacks_piece(ROOK, m.to, occ) & pos->by_ptype[ROOK]); break;
		case KING   : return (bool) (attackers & ~pos->by_color[stm]) == (stm == pos->stm);
		default     : assert(false);
		}
		attackers &= occ;
	}

	// return true if it's the enemy's turn but they don't have any more defenders;
	// return false otherwise.
	return stm != pos->stm;
}

bool
is_repetition(const position *pos)
{
	usize i;
	state_frame *sf;

	sf = pos->sf;

	for (i = 0; i < pos->sf->rule50 / 2; ++i)
	{
		if (!(sf = sf->previous)) break;
		if (pos->key == sf->key) return true;
		if (!(sf = sf->previous)) break;
	}

	return false;
}

bool
is_capture(const position *pos, move m)
{
	if (is_null(m)) return false;

	return
		pos->by_square[m.to] != EMPTY ||
		m.type == EN_PASSANT ||
		(m.type == PROMOTION && promtype_of(m) == QUEEN);
}

pctype
captured_piece(const position *pos, move m)
{
	if (m.type == EN_PASSANT)
		return pctype_of(PAWN, other_color(pos->stm));
	return pos->by_square[m.to];
}

bool
in_check(const position *pos)
{
	return (bool) pos->sf->checkers;
}

bool
is_mate(const position *pos)
{
	move ms[MAX_MOVES];

	return in_check(pos) && !generate_evasions(pos, ms);
}
