// Copyright (c) 2026 Kilian Chung
// SPDX-License-Identifier: NLPL

#include <assert.h>
#include <compat/threads.h>
#include <future/c2y.h>
#include <nyx/generation.h>
#include <nyx/perft.h>
#include <nyx/position.h>
#include <nyx/search.h>
#include <nyx/threads.h>
#include <nyx/time.h>
#include <nyx/transposition.h>
#include <nyx/types.h>
#include <nyx/uci.h>
#include <nyx/utils.h>
#include <nyx/version.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Rule75 guarantees non reversable moves every 150 halfmoves
constexpr usize STATE_FRAME_RING_BUFFER_SIZE = 150;

static struct
{
	time_manager tm, ponder_tm;
	atomic_bool stop, step;
	position p;
	color us;
	state_frame sf[STATE_FRAME_RING_BUFFER_SIZE];
	struct worker_pool wp;

	bool ponder;

	transposition_table tt;

	bool quit;
} UCI_state;

static struct
{
	usize tt_cap;
	usize threads;
	bool ponder;
} UCI_config;

enum option_type
{
	SPIN,
	CHECK,
};

static void
update_hash(void) { tt_resize(&UCI_state.tt, UCI_config.tt_cap * 1000); }
static void
update_threads(void) { worker_pool_resize(&UCI_state.wp, UCI_config.threads); }

static const struct
{
	enum option_type type;
	union
	{
		struct
		{
			usize min, max, value;
		};
		bool check;
	};
	void *ptr;
	const char *name;
	void (*cb)(void);
} UCI_OPTIONS[] =
{
	{ .type=SPIN , .min=1, .max=33554432, .value=10000, .ptr=&UCI_config.tt_cap , .name="Hash"   , .cb=update_hash    },
	{ .type=SPIN , .min=1, .max=256     , .value=4    , .ptr=&UCI_config.threads, .name="Threads", .cb=update_threads },
	{ .type=CHECK, .check=false                       , .ptr=&UCI_config.ponder , .name="Ponder" },
};

static void uci_stop(const char *args);
static void uci_position(const char *cmd);

static void
soft_quit(void)
{
	workers_wait(&UCI_state.wp);
	workers_shutdown(&UCI_state.wp);
	UCI_state.quit = true;
}

static void
uci_quit(const char *args)
{
	(void) args;

	uci_stop("");
	workers_shutdown(&UCI_state.wp);
	mtx_destroy(&UCI_state.wp.mtx);
	cnd_destroy(&UCI_state.wp.request);
	cnd_destroy(&UCI_state.wp.finished);
	UCI_state.quit = true;
}

static const char AUTHORS[] =
{
	#embed "AUTHORS" suffix(, 0)
};

static void
uci_id(void)
{
	const char *start, *end;

	FOUT("id name Nyx v" NYX_VERSION "\n");

	for (start = end = AUTHORS; *start && end; start = end + 1)
	{
		end = strchr(start, '\n');

		FOUT("id author %.*s\n", (int) (end ? end - start : (int) strlen(start)), start);
	}
}

static void
uci_options(void)
{
	usize i;

	for (i = 0; i < lengthof(UCI_OPTIONS); ++i)
	{
		FOUT("option name %s ", UCI_OPTIONS[i].name);

		switch (UCI_OPTIONS[i].type)
		{
		case SPIN:
			FOUT("type spin ");
			FOUT("default %zu ", UCI_OPTIONS[i].value);
			FOUT("min %zu ", UCI_OPTIONS[i].min);
			FOUT("max %zu\n", UCI_OPTIONS[i].max);
			break;
		case CHECK:
			FOUT("type check ");
			FOUT("default %s\n", UCI_OPTIONS[i].value ? "true" : "false");
			break;
		default:
			assert(false);
		}
	}
}

static void uci_setoption(const char *args);

static void
uci_default_options(void)
{
	usize i;
	char cmd[4096];

	for (i = 0; i < lengthof(UCI_OPTIONS); ++i)
	{
		switch (UCI_OPTIONS[i].type)
		{
		case SPIN:
			snprintf(cmd, 4096, "name %s value %zu\n", UCI_OPTIONS[i].name, UCI_OPTIONS[i].value);
			break;
		case CHECK:
			snprintf(cmd, 4096, "name %s value %s\n", UCI_OPTIONS[i].name, UCI_OPTIONS[i].value ? "true" : "false");
			break;
		default:
			assert(false);
		}
		uci_setoption(cmd);
	}
}

static void uci_ucinewgame(const char *args);

static void
uci_uci(const char *)
{
	uci_id();
	FOUT("\n");
	uci_options();
	FOUT("\n");
	FOUT("uciok\n");
}

static void
uci_ucinewgame(const char *)
{
	uci_stop("");
	uci_position("startpos");
	tt_clear(&UCI_state.tt);
}

static void
uci_isready(const char *)
{
	FOUT("readyok\n");
}

static void
uci_setoption(const char *args)
{
	usize i, value;

	uci_stop("");

	assert(str_consume(&args, "name")); assert(str_ltrim(&args) && "setting separator");
	for (i = 0; i < lengthof(UCI_OPTIONS); ++i)
	{
		if (!str_consume(&args, UCI_OPTIONS[i].name))
			continue;

		assert(str_ltrim(&args) && "setting separator");
		assert(str_consume(&args, "value")); assert(str_ltrim(&args) && "setting separator");
		switch (UCI_OPTIONS[i].type)
		{
		case SPIN:
			value = strtoull(args, nullptr, 10);
			if (value < UCI_OPTIONS[i].min || value > UCI_OPTIONS[i].max)
				assert(false);
			*(usize *) UCI_OPTIONS[i].ptr = value;
			break;
		case CHECK:
			if (str_consume(&args, "true"))
				*(bool *) UCI_OPTIONS[i].ptr = true;
			else if (str_consume(&args, "false"))
				*(bool *) UCI_OPTIONS[i].ptr = false;
			else
				assert(false);
			break;
		default:
			assert(false);
		}
		break;
	}

	assert(i != lengthof(UCI_OPTIONS) && "unknown option");

	if (UCI_OPTIONS[i].cb)
		UCI_OPTIONS[i].cb();
}

static const char *startpos = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";

static bool
is_file(char c) { return c >= 'a' && c <= 'h'; }
static bool
is_rank(char c) { return c >= '1' && c <= '8'; }

static bool
is_move(const char *s)
{
	return strlen(s) >= 4 && is_file(s[0]) && is_rank(s[1]) && is_file(s[2]) && is_rank(s[3]);
}

static void
uci_position(const char *args)
{
	usize frame;

	uci_stop("");

	if (str_consume(&args, "startpos"))
	{
		parse_fen(startpos, &UCI_state.p, UCI_state.sf);
	}

	else if (str_consume(&args, "fen"))
	{
		assert(str_ltrim(&args) > 0 && "fen separator");
		args += parse_fen(args, &UCI_state.p, UCI_state.sf);
	}

	else
	{
		assert(false && "Invalid position command");
	}

	UCI_state.us = UCI_state.p.stm;

	if (!str_ltrim(&args) || !str_consume(&args, "moves") || !str_ltrim(&args))
		return;

	for (frame = 1; is_move(args); frame = (frame + 1) % STATE_FRAME_RING_BUFFER_SIZE)
	{
		args += do_lan_move(&UCI_state.p, args, UCI_state.sf + frame);
		if (!str_ltrim(&args)) break;
	}
}

static void
uci_go(const char *args)
{
	time_manager *tm;

	uci_stop("");

	UCI_state.ponder = false;

	if (str_consume(&args, "ponder"))
	{
		if (!str_ltrim(&args)) assert(false);
		if (!UCI_config.ponder) return;
		UCI_state.ponder = true;
	}

	if (str_consume(&args, "perft"))
	{
		str_ltrim(&args);
		perft_verbose(&UCI_state.p, (unsigned) strtoul(args, nullptr, 10));
		return;
	}

	else if (str_consume(&args, "depth"))
	{
		str_ltrim(&args);
		unsigned depth = (unsigned) strtoul(args, nullptr, 10);
		UCI_state.tm.lim = (limit)
		{
			.type=DEPTH,
			.depth=depth,
		};
	}

	else if (str_consume(&args, "mate"))
	{
		str_ltrim(&args);
		unsigned mate = (unsigned) strtoul(args, nullptr, 10);
		UCI_state.tm.lim = (limit)
		{
			.type=MATE,
			.mate=mate,
		};
	}

	else if (str_consume(&args, "movetime"))
	{
		str_ltrim(&args);
		millis ms = (millis) (strtoull(args, nullptr, 10));
		UCI_state.tm.lim = (limit)
		{
			.type=MOVETIME,
			.movetime=ms,
		};
	}

	else if (str_consume(&args, "nodes"))
	{
		str_ltrim(&args);
		node_count nodes = (node_count) (strtoull(args, nullptr, 10));
		UCI_state.tm.lim = (limit)
		{
			.type=NODES,
			.nodes=nodes,
		};
	}

	else if (str_consume(&args, "infinite"))
	{
		UCI_state.tm.lim = (limit) { .type=INFINITE };
	}

	else
	{
		char *endptr;
		UCI_state.tm.lim = (limit) { .type=CLOCK };

		if (!str_consume(&args, "wtime")) assert(false);
		if (!str_ltrim(&args))            assert(false);
		UCI_state.tm.lim.time[WHITE] = (unsigned) strtoul(args, &endptr, 10); args = endptr;
		if (!str_ltrim(&args))            assert(false);
		if (!str_consume(&args, "btime")) assert(false);
		if (!str_ltrim(&args))            assert(false);
		UCI_state.tm.lim.time[BLACK] = (unsigned) strtoul(args, &endptr, 10); args = endptr;

		if (str_ltrim(&args) && str_consume(&args, "winc"))
		{
			if (!str_ltrim(&args))           assert(false);
			UCI_state.tm.lim.inc[WHITE] = (unsigned) strtoul(args, &endptr, 10); args = endptr;
			if (!str_ltrim(&args))           assert(false);
			if (!str_consume(&args, "binc")) assert(false);
			if (!str_ltrim(&args))           assert(false);
			UCI_state.tm.lim.inc[BLACK] = (unsigned) strtoul(args, nullptr, 10);
		}

		millis time_left, inc;
		unsigned moves_left;

		time_left = UCI_state.tm.lim.time[UCI_state.p.stm];
		inc = UCI_state.tm.lim.inc[UCI_state.p.stm];
		moves_left = MAX(40 - (int) UCI_state.p.root_fullmove, 10);

		UCI_state.tm.soft = (time_left / moves_left) + (3 * inc / 4);
		UCI_state.tm.hard = MIN(3 * UCI_state.tm.soft / 2, time_left);
	}

	UCI_state.stop = false;
	UCI_state.step = false;
	UCI_state.tm.lim.stop = &UCI_state.stop;
	UCI_state.ponder_tm = (time_manager)
	{
		.lim=(limit) { .type=INFINITE, .stop=&UCI_state.stop },
		.next=&UCI_state.tm,
		.step=&UCI_state.step,
	};
	tm = UCI_state.ponder ? &UCI_state.ponder_tm : &UCI_state.tm;
	tm_start(tm);
	workers_search(&UCI_state.wp, &UCI_state.p, tm, &UCI_state.tt);
}

static void
uci_stop(const char *)
{
	UCI_state.stop = true;
	workers_wait(&UCI_state.wp);
}

static void
uci_ponderhit(const char *)
{
	if (!UCI_state.ponder) return;
	UCI_state.ponder = false;

	// TODO: following block doesnt do anything
	if (UCI_state.tm.lim.type == CLOCK)
	{
		UCI_state.tm.lim.time[other_color(UCI_state.us)] -= now() - UCI_state.ponder_tm.start;
		UCI_state.tm.lim.time[other_color(UCI_state.us)] += UCI_state.tm.lim.inc[other_color(UCI_state.us)];
	}

	tm_start(&UCI_state.tm);
	atomic_store_explicit(UCI_state.ponder_tm.step, true, memory_order_release);
}

static void
uci_d(const char *)
{
	print_board(&UCI_state.p);
}

const struct
{
	const char *cmd;
	void (*handler)(const char *args);
} UCI_HANDLERS[] =
{
	{ "quit"      , uci_quit       },
	{ "ucinewgame", uci_ucinewgame },
	{ "uci"       , uci_uci        },
	{ "isready"   , uci_isready    },
	{ "setoption" , uci_setoption  },
	{ "position"  , uci_position   },
	{ "go"        , uci_go         },
	{ "stop"      , uci_stop       },
	{ "ponderhit" , uci_ponderhit  },
	{ "d"         , uci_d          },
};

static void
uci_handle(const char *cmd)
{
	usize i;

	for (i = 0; i < lengthof(UCI_HANDLERS); ++i)
	{
		if (str_consume(&cmd, UCI_HANDLERS[i].cmd))
		{
			str_ltrim(&cmd);
			UCI_HANDLERS[i].handler(cmd);
			return;
		}
	}

	FOUT("Invalid command!\n");
}

static constexpr usize UCI_BUF_SIZE = 4096;

void
uci_loop(void)
{
	char line[UCI_BUF_SIZE];

	UCI_state.quit = false;

	uci_default_options();
	uci_ucinewgame("");

	while (!UCI_state.quit)
	{
		memset(line, 0, UCI_BUF_SIZE);
		if (fgets(line, UCI_BUF_SIZE, stdin) == nullptr)
			soft_quit();
		else
			uci_handle(line);
	}

	tt_free(&UCI_state.tt);
}

void
uci_init(void)
{
	mtx_init(&UCI_state.wp.mtx, mtx_plain);
	cnd_init(&UCI_state.wp.request);
	cnd_init(&UCI_state.wp.finished);
}
