// Copyright (c) 2026 Kilian Chung
// SPDX-License-Identifier: NLPL

#ifndef NYX_POSITION_H
#define NYX_POSITION_H

#include <nyx/int.h>
#include <nyx/types.h>

typedef struct state_frame
{
	square ep;
	pctype capture;
	castling_rights castle;
	unsigned rule50;
	int material;
	u64 key;

	// transient
	struct state_frame *previous;
	bitboard checkers;
	bitboard blockers[NUM_COLORS], pinners[NUM_COLORS];
	bitboard check_squares[NUM_PIECE_TYPES];
} state_frame;

typedef struct
{
	color stm;
	unsigned ply, root_fullmove, root_ply;

	state_frame *sf;

	bitboard by_color[NUM_COLORS];
	bitboard by_ptype[NUM_PIECE_TYPES];
	pctype by_square[NUM_SQUARES];

	u64 key;
} position;

void put_piece(position *p, pctype pc, square sq);
void remove_piece(position *p, square sq);

void do_move(position *p, move m, state_frame *sf);
void undo_move(position *p, move m);

square king_square(const position *pos, color c);

bool see_ge(const position *pos, move m, int ge);
bool is_legal(const position *pos, move m);
bool is_pseudo_legal(const position *pos, move m);
bool is_capture(const position *pos, move m);
bool in_check(const position *pos);
bool gives_check(const position *pos, move m);
pctype captured_piece(const position *pos, move m);
bool is_mated(const position *pos);

void finalize_position(position *p);

void position_init(void);

bool is_repetition(const position *pos);

#endif // NYX_POSITION_H
