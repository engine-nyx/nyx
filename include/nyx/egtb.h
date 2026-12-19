#ifndef NYX_EGTB_H
#define NYX_EGTB_H

#include <nyx/int.h>
#include <nyx/position.h>

constexpr usize MAX_MEN = 7;

enum wld_state
{
	UNKNOWN,
	LOSS,
	WIN,
	DRAW,
};

struct endgame_table
{
	char men[MAX_MEN + 2];
	enum wld_state *data;
};

void egtb_init(void);
u64 encode(const position *pos);
struct endgame_table egtable(const char *men);

#endif // NYX_EGTB_H
