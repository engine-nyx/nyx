#include <nyx/generation.h>
#include <nyx/types.h>
#include <stdlib.h>
#include <string.h>

static unsigned
count_pawns(const char *men)
{
	unsigned pawns;

	pawns = 0;
	while ((men = strchr(men, 'P')))
		++pawns;
	return pawns;
}

static void
generate_(const char *men)
{
	unsigned num_men, num_pawns;
	char *current, *next;

	num_men = strlen(men) - 1;
	num_pawns = count_pawns(men);

	malloc(num_men * (has_pawn ? 4 : 1));
}
