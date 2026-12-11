// Copyright (c) 2026 Kilian Chung
// SPDX-License-Identifier: NLPL

#include <assert.h>
#include <ctype.h>
#include <nyx/attacks.h>
#include <nyx/position.h>
#include <nyx/types.h>
#include <nyx/utils.h>
#include <stdbit.h>
#include <stdio.h>
#include <string.h>

usize
str_consume(const char **s, const char *pattern)
{
	usize len;

	len = strlen(pattern);
	if (strncmp(*s, pattern, len))
		return 0;

	*s += len;
	return len;
}

unsigned
str_ltrim(const char **s)
{
	unsigned count;

	for (count = 0; isblank(**s); ++count)
		++*s;

	return count;
}

void
print_bitboard(bitboard bb)
{
	usize i, j;
	bitboard mask;

	printf("┌───┬───┬───┬───┬───┬───┬───┬───┐\n");
	for (i = 0; i < 8; ++i)
	{
		printf("│");

		for (j = 0; j < 8; ++j)
		{
			mask = 1ull << (((7 - i) * 8) + j);
			printf(" %c │", bb & mask ? 'X' : ' ');
		}

		printf("\n");
		if (i < 7)
			printf("├───┼───┼───┼───┼───┼───┼───┼───┤\n");
	}

	printf("└───┴───┴───┴───┴───┴───┴───┴───┘\n");
}

static char PIECE_CHAR[NUM_PIECE_COLORED_TYPES] =
{
	[EMPTY]=' ',
	[WHITE_PAWN]='P', [WHITE_KNIGHT]='N', [WHITE_BISHOP]='B', [WHITE_ROOK]='R', [WHITE_QUEEN]='Q', [WHITE_KING]='K',
	[BLACK_PAWN]='p', [BLACK_KNIGHT]='n', [BLACK_BISHOP]='b', [BLACK_ROOK]='r', [BLACK_QUEEN]='q', [BLACK_KING]='k',
};

void
print_board(const position *p)
{
	unsigned i, j;
	square sq;

	printf("┌───┬───┬───┬───┬───┬───┬───┬───┐\n");
	for (i = 0; i < 8; ++i)
	{
		printf("│");

		for (j = 0; j < 8; ++j)
		{
			sq = square_of(j, 7 - i);
			printf(" %c │", PIECE_CHAR[p->by_square[sq]]);
		}

		printf("\n");
		if (i < 7)
			printf("├───┼───┼───┼───┼───┼───┼───┼───┤\n");
	}

	printf("└───┴───┴───┴───┴───┴───┴───┴───┘\n");
}

static usize
parse_board(const char *s, position *p)
{
	usize i;
	unsigned file, rank;
	square sq;
	ptype pt;

	for (sq = 0; sq < NUM_SQUARES; ++sq)
		p->by_square[sq] = EMPTY;
	for (pt = 0; pt < NUM_PIECE_TYPES; ++pt)
		p->by_ptype[pt] = EMPTYBB;
	p->by_color[WHITE] = p->by_color[BLACK] = EMPTYBB;

	i = 0;
	for (rank = 7; rank < 8; --rank)
	{
		for (file = 0; file < 8; ++file)
		{
			switch (s[i++])
			{
			case '8': file += 7; break;
			case '7': file += 6; break;
			case '6': file += 5; break;
			case '5': file += 4; break;
			case '4': file += 3; break;
			case '3': file += 2; break;
			case '2': file += 1; break;
			case '1': file += 0; break;

			case 'P': put_piece(p, WHITE_PAWN  , square_of(file, rank)); break;
			case 'N': put_piece(p, WHITE_KNIGHT, square_of(file, rank)); break;
			case 'B': put_piece(p, WHITE_BISHOP, square_of(file, rank)); break;
			case 'R': put_piece(p, WHITE_ROOK  , square_of(file, rank)); break;
			case 'Q': put_piece(p, WHITE_QUEEN , square_of(file, rank)); break;
			case 'K': put_piece(p, WHITE_KING  , square_of(file, rank)); break;

			case 'p': put_piece(p, BLACK_PAWN  , square_of(file, rank)); break;
			case 'n': put_piece(p, BLACK_KNIGHT, square_of(file, rank)); break;
			case 'b': put_piece(p, BLACK_BISHOP, square_of(file, rank)); break;
			case 'r': put_piece(p, BLACK_ROOK  , square_of(file, rank)); break;
			case 'q': put_piece(p, BLACK_QUEEN , square_of(file, rank)); break;
			case 'k': put_piece(p, BLACK_KING  , square_of(file, rank)); break;

			default: assert(false && "Invalid symbol");
			}
		}

		assert(file == 8 && "Must fill all files");
		if (rank > 0)
		{
			assert(s[i] == '/' && "Rank separator");
			++i;
		}
	}

	return i;
}

static usize
parse_stm(const char *s, position *p)
{
	assert((*s == 'w' || *s == 'b') && "Invalid color");

	switch (*s)
	{
	case 'w': p->stm = WHITE; break;
	case 'b': p->stm = BLACK; break;
	}

	return 1;
}

static usize
parse_castle(const char *s, state_frame *sf)
{
	usize i;

	sf->castle = NO_CASTLING;

	if (*s == '-') return 1;

	for (i = 0; i < 4; ++i)
	{
		switch (s[i])
		{
		case 'K':
			assert(!(sf->castle & WHITE_OO));
			sf->castle |= WHITE_OO;
			break;
		case 'Q':
			assert(!(sf->castle & WHITE_OOO));
			sf->castle |= WHITE_OOO;
			break;
		case 'k':
			assert(!(sf->castle & BLACK_OO));
			sf->castle |= BLACK_OO;
			break;
		case 'q':
			assert(!(sf->castle & BLACK_OOO));
			sf->castle |= BLACK_OOO;
			break;
		default:
			return i;
		}
	}

	return i;
}

static unsigned
get_file(char c)
{
	assert(c >= 'a' && c <= 'h');
	return (unsigned) (c - 'a');
}

static unsigned
get_rank(char c)
{
	assert(c >= '1' && c <= '8');
	return (unsigned) (c - '1');
}

static unsigned char
get_digit(char c)
{
	assert(isdigit(c));
	return (unsigned char) (c - '0');
}

static usize
parse_ep(const char *s, state_frame *sf)
{
	unsigned file, rank;

	if (*s == '-')
	{
		sf->ep = NO_EP;
		return 1;
	}

	file = get_file(s[0]);
	rank = get_rank(s[1]);

	assert((rank == 2 || rank == 5) && "Invalid ep rank");

	sf->ep = square_of(file, rank);

	return 2;
}

static usize
parse_rule50(const char *s, state_frame *sf)
{
	usize i;

	sf->rule50 = get_digit(s[0]);
	if (!sf->rule50) return 1;

	for (i = 1; isdigit(s[i]); ++i)
		sf->rule50 = (10 * sf->rule50) + get_digit(s[i]);

	return i;
}

static usize
parse_ply(const char *s, position *p)
{
	usize i;

	p->root_fullmove = get_digit(s[0]);
	if (!p->root_fullmove) return 1;

	for (i = 1; isdigit(s[i]); ++i)
		p->root_fullmove = (p->root_fullmove * 10) + get_digit(s[i]);

	p->ply = 2 * (p->root_fullmove - 1);
	p->ply += white_black(0, 1, p->stm);

	return i;
}

usize
parse_fen(const char *fen, position *p, state_frame *sf)
{
	usize i;

	i = 0;
	str_ltrim(&fen);
	p->sf = sf;
	sf->rule50 = 0;
	p->ply = 0;
	p->root_fullmove = 0;
	p->root_ply = 0;
	p->key = 0;
	sf->material = 0;
	sf->capture = EMPTY;

	i += parse_board (fen + i, p ); assert(fen[i] == ' ' && "Single space separator"); ++i;
	i += parse_stm   (fen + i, p ); assert(fen[i] == ' ' && "Single space separator"); ++i;
	i += parse_castle(fen + i, sf); assert(fen[i] == ' ' && "Single space separator"); ++i;
	i += parse_ep    (fen + i, sf);
	if (fen[i] == ' ' && isdigit(fen[i + 1]) && ++i)
		i += parse_rule50(fen + i, sf);
	if (fen[i] == ' ' && isdigit(fen[i + 1]) && ++i)
		i += parse_ply(fen + i, p);

	sf->key = p->key;
	sf->checkers = attackers_to(p, king_square(p, p->stm)) & p->by_color[other_color(p->stm)];
	sf->previous = nullptr;

	finalize_position(p);

	return i;
}

void
print_square(square sq)
{
	printf("%c%c", file_of(sq) + 'a', rank_of(sq) + '1');
}

void
print_move(move m)
{
	if (is_null(m))
	{
		printf("0000");
		return;
	}

	print_square(m.from);
	print_square(m.to);

	if (m.type == PROMOTION)
	{
		switch (promtype_of(m))
		{
		case KNIGHT: printf("%c", 'n'); break;
		case BISHOP: printf("%c", 'b'); break;
		case ROOK  : printf("%c", 'r'); break;
		case QUEEN : printf("%c", 'q'); break;
		case PAWN  : assert(false);
		case KING  : assert(false);
		case NONE  : assert(false);
		case ALL   : assert(false);
		}
	}
}

void
print_line(move *ms, usize len)
{
	usize i;

	for (i = 0; i < len; ++i)
	{
		if (is_null(ms[i])) break;

		if (!i) (void) 0;
		else if (i % 2) printf(" ");
		else printf("\n");

		print_move(ms[i]);
	}
	printf("\n");
}

bitboard
strbb(const char *s)
{
	bitboard res;
	unsigned file, rank;

	res = 0;

	for (rank = 7; rank < 8; --rank)
	{
		for (file = 0; file < 8; ++file)
		{
			switch (*s++)
			{
			case '\0': return res;
			case ' ' : break;
			default  : res |= bbsq(square_of(file, rank));
			}
		}
	}

	return res;
}

square
lsb(bitboard bb)
{
	assert(bb && "No lsb of empty bitboard");

	return stdc_first_trailing_one(bb) - 1;
}

square
pop_lsb(bitboard* bb)
{
	square sq;

	sq = lsb(*bb);
	*bb &= *bb - 1;

	return sq;
}

usize
do_lan_move(position *p, const char *lan, state_frame *sf)
{
	move m;
	ptype pt;

	m = (move) {};
	m.from = square_of(get_file(lan[0]), get_rank(lan[1]));
	m.to   = square_of(get_file(lan[2]), get_rank(lan[3]));

	pt = ptype_of(p->by_square[m.from]);

	if (pt == PAWN && (rank_of(m.to) == 0 || rank_of(m.to) == 7))
	{
		m.type = PROMOTION;

		switch (lan[4])
		{
		case 'n': pt = KNIGHT; break;
		case 'b': pt = BISHOP; break;
		case 'r': pt = ROOK  ; break;
		case 'q': pt = QUEEN ; break;
		default: assert(false && "Invalid LAN promotion");
		}

		m = promotion_move(m.from, m.to, pt);
	}

	else if (pt == PAWN && file_of(m.from) != file_of(m.to) && p->by_square[m.to] == EMPTY)
	{
		m.type = EN_PASSANT;
	}

	else if (pt == KING && (file_of(m.to) == file_of(m.from) + 2 || file_of(m.from) == file_of(m.to) + 2))
	{
		m.type = CASTLING;
	}

	else
	{
		m.type = NORMAL;
	}

	do_move(p, m, sf);

	return m.type == PROMOTION ? 5 : 4;
}

unsigned
popcnt(bitboard bb)
{
	return stdc_count_ones(bb);
}

move
promotion_move(square from, square to, ptype pt)
{
	return (move)
	{
		.from=from,
		.to  =to,
		.type=PROMOTION,
		.prom=(pt - KNIGHT) & BITMASK(2),
	};
}

move *
movecpy(move *restrict dest, const move *restrict src, usize n)
{
	usize i;

	for (i = 0; i < n && !is_null(src[i]); ++i)
		dest[i] = src[i];

	return &dest[i];
}
