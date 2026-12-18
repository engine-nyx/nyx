// Copyright (c) 2026 Kilian Chung
// SPDX-License-Identifier: NLPL

#include <nyx/attacks.h>
#include <nyx/egtb.h>
#include <nyx/evaluation.h>
#include <nyx/generation.h>
#include <nyx/position.h>
#include <nyx/search.h>
#include <nyx/transposition.h>
#include <nyx/types.h>
#include <nyx/uci.h>
#include <nyx/utils.h>
#include <stdatomic.h>
#include <stdlib.h>

#include <inttypes.h>
#include <signal.h>
#include <string.h>

static atomic_bool stop = false;

static void
sig_handler(int signum)
{
	if (signum == SIGINT) stop = true;
}

static char fen_arg_buffer[1024];

static void
str_join(int argc, char **argv, char sep_char, char *dest)
{
	usize i;
	char sep[2];

	dest[0] = '\0';
	sep[0] = sep_char;
	sep[1] = '\0';

	for (i = 0; i < (unsigned) argc; ++i)
	{
		strcat(dest, argv[i]);
		if (argc - 1 - i)
			strcat(dest, sep);
	}
}

int
main(int argc, char **argv)
{
	attacks_init();
	generation_init();
	position_init();
	evaluation_init();
	search_init();
	uci_init();
	egtb_init();

	if (argc == 1 || !strcmp(argv[1], "uci"))
	{
		uci_loop();
	}
	else if (argc > 1 && !strcmp(argv[1], "egtb"))
	{
		usize arg;

		for (arg = 2; arg < (unsigned) argc; ++arg)
			egtable(argv[arg]);
	}
	else
	{
		signal(SIGINT, sig_handler);

		position p;
		state_frame sf;
		transposition_table tt = {};
		limit lim;
		usize parsed;

		str_join(argc - 1, argv + 1, ' ', fen_arg_buffer);

		parsed = parse_fen(fen_arg_buffer, &p, &sf);
		unsigned long arg_depth = strtoul(fen_arg_buffer + parsed, nullptr, 10);
		lim = arg_depth ? (limit) { .type=DEPTH, .depth=arg_depth } : (limit) { .type=INFINITE };
		lim.stop = &stop;

		tt_resize(&tt, 100000);

		print_board(&p);
		FOUT("Press Ctrl+C to stop search...");

		struct search_result res = search(&p, lim, &tt);

		tt_free(&tt);

		FOUT("\nBest move: ");
		print_move(res.best);
		FOUT(" (%d)\nAt depth %u: %" PRIuFAST64 " nodes (%" PRIuFAST64 " qnodes)\n", res.score, res.depth, res.nodes, res.qnodes);
		print_line(res.pv, res.depth);
	}

	return EXIT_SUCCESS;
}
