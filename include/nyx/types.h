// Copyright (c) 2026 Kilian Chung
// SPDX-License-Identifier: NLPL

#ifndef NYX_TYPES_H
#define NYX_TYPES_H

#include <future/c2y.h>
#include <limits.h>
#include <nyx/int.h>
#include <stddef.h>

typedef u64f node_count;
typedef size_t usize;

typedef enum
{
	WHITE,
	BLACK,
} color;
constexpr usize NUM_COLORS = 2;

typedef enum
{
	NONE,
	PAWN, KNIGHT, BISHOP, ROOK, QUEEN, KING,
	ALL
} ptype;
constexpr usize NUM_PIECE_TYPES = 8;

typedef enum : u8
{
	EMPTY,

	WHITE_PAWN   = PAWN   + (WHITE << 3),
	WHITE_KNIGHT = KNIGHT + (WHITE << 3),
	WHITE_BISHOP = BISHOP + (WHITE << 3),
	WHITE_ROOK   = ROOK   + (WHITE << 3),
	WHITE_QUEEN  = QUEEN  + (WHITE << 3),
	WHITE_KING   = KING   + (WHITE << 3),

	BLACK_PAWN   = PAWN   + (BLACK << 3),
	BLACK_KNIGHT = KNIGHT + (BLACK << 3),
	BLACK_BISHOP = BISHOP + (BLACK << 3),
	BLACK_ROOK   = ROOK   + (BLACK << 3),
	BLACK_QUEEN  = QUEEN  + (BLACK << 3),
	BLACK_KING   = KING   + (BLACK << 3),
} pctype;
constexpr usize NUM_PIECE_COLORED_TYPES = 16;

static inline color
other_color(color c) { return (WHITE + BLACK) - c; }
static inline color
color_of(pctype pc) { return pc >> 3; }
static inline ptype
ptype_of(pctype pc) { return pc & 7; }
static inline pctype
pctype_of(ptype pt, color c) { return pt + (c << 3); }

typedef enum : u8
{
	A1, B1, C1, D1, E1, F1, G1, H1,
	A2, B2, C2, D2, E2, F2, G2, H2,
	A3, B3, C3, D3, E3, F3, G3, H3,
	A4, B4, C4, D4, E4, F4, G4, H4,
	A5, B5, C5, D5, E5, F5, G5, H5,
	A6, B6, C6, D6, E6, F6, G6, H6,
	A7, B7, C7, D7, E7, F7, G7, H7,
	A8, B8, C8, D8, E8, F8, G8, H8,
	NO_EP,
} square;
constexpr usize NUM_SQUARES = 64;
static inline unsigned
rank_of(square sq) { return sq >> 3; }
static inline unsigned
file_of(square sq) { return sq & 7; }
static inline square
square_of(unsigned file, unsigned rank) { return (rank << 3) | file; }

typedef enum : u8
{
	NO_CASTLING = 0,
	WHITE_OO    = 1,
	WHITE_OOO   = 2,
	BLACK_OO    = 4,
	BLACK_OOO   = 8,

	KING_SIDE      = WHITE_OO  | BLACK_OO,
	QUEEN_SIDE     = WHITE_OOO | BLACK_OOO,
	WHITE_CASTLING = WHITE_OO  | WHITE_OOO,
	BLACK_CASTLING = BLACK_OO  | BLACK_OOO,
} castling_rights;


typedef u64 bitboard;
static inline bitboard
bbsq(square sq) { return (((bitboard) 1) << sq); }
constexpr bitboard EMPTYBB = 0;
constexpr bitboard FULLBB = ~EMPTYBB;

typedef enum
{
	NORMAL,
	PROMOTION,
	EN_PASSANT,
	CASTLING,
} mtype;

typedef union
{
	u16 raw;

	struct
	{
		u16
			to   : 6,
			from : 6,
			prom : 2,
			type : 2;
	};
} move;

static inline ptype
promtype_of(move m) { return m.prom + KNIGHT; }

constexpr move NULL_MOVE = {};
static inline bool
is_null(move m) { return !(m.from || m.to); }

enum bound_type
{
	INVALID,
	EXACT,
	UPPER,
	LOWER,
};

constexpr int oo = 0x7FFF;

typedef u64f millis;

#define MAX(a, b) ((a) >= (b) ? (a) : (b))
#define MIN(a, b) ((a) >= (b) ? (b) : (a))

#define PARAMETER(name) (NYX_PARAMETER_ ## name)

#endif // NYX_TYPES_H
