// Copyright (c) 2026 Kilian Chung
// SPDX-License-Identifier: NLPL

#include <assert.h>
#include <compat/threads.h>
#include <nyx/int.h>
#include <nyx/position.h>
#include <nyx/threads.h>
#include <nyx/time.h>
#include <nyx/transposition.h>
#include <nyx/types.h>
#include <nyx/search.h>
#include <nyx/utils.h>
#include <stdlib.h>

struct worker_args
{
	struct worker_pool *wp;
	usize index;
};

constexpr usize NUM_SEARCH_DEPTH_OFFSETS = 4;

static int
worker(void *arg)
{
	struct worker_args *args;
	struct worker_pool *wp;
	struct search_args sa;
	bool main, parity;
	usize index;
	struct search_result res;

	args = arg;
	wp = args->wp;
	index = args->index;
	main = !index;

	mtx_lock(&wp->mtx);
	parity = wp->search_parity;
	if (++wp->ready == wp->num_workers)
		cnd_signal(&wp->finished);
	mtx_unlock(&wp->mtx);

	while (true)
	{
		mtx_lock(&wp->mtx);
		while (!wp->shutdown && parity == wp->search_parity)
			cnd_wait(&wp->request, &wp->mtx);

		if (wp->shutdown)
		{
			mtx_unlock(&wp->mtx);
			break;
		}

		parity = wp->search_parity;
		sa = wp->sa;
		mtx_unlock(&wp->mtx);

		if (main)
		{
			res = search_uci(&sa.pos, &sa.tm, &sa.tt, 0);

			FOUT("bestmove ");
			print_move(res.pv[0]);
			if (!is_null(res.pv[1]))
			{
				FOUT(" ponder ");
				print_move(res.pv[1]);
			}
			FOUT("\n");
		}
		else
		{
			search_uci_quiet(&sa.pos, &sa.tm, &sa.tt, index % NUM_SEARCH_DEPTH_OFFSETS);
		}

		mtx_lock(&wp->mtx);
		if (--wp->running == 0)
			cnd_signal(&wp->finished);
		mtx_unlock(&wp->mtx);
	}

	return EXIT_SUCCESS;
}

void
workers_wait(struct worker_pool *wp)
{
	mtx_lock(&wp->mtx);
	while (wp->running)
		cnd_wait(&wp->finished, &wp->mtx);
	mtx_unlock(&wp->mtx);
}

void
workers_shutdown(struct worker_pool *wp)
{
	usize i;

	mtx_lock(&wp->mtx);
	wp->shutdown = true;
	mtx_unlock(&wp->mtx);

	cnd_broadcast(&wp->request);
	for (i = 0; i < wp->num_workers; ++i)
		thrd_join(wp->workers[i], nullptr);
	wp->shutdown = false;
}

void
worker_pool_resize(struct worker_pool *wp, usize num_workers)
{
	usize i;
	struct worker_args args[num_workers];

	workers_shutdown(wp);

	wp->workers = realloc(wp->workers, num_workers * sizeof(thrd_t));
	assert(wp->workers);
	wp->num_workers = num_workers;
	wp->ready = 0;

	for (i = 0; i < wp->num_workers; ++i)
	{
		args[i] = (struct worker_args)
		{
			.wp=wp,
			.index=i,
		};

		thrd_create(&wp->workers[i], worker, &args[i]);
	}

	mtx_lock(&wp->mtx);
	while (wp->ready != wp->num_workers)
		cnd_wait(&wp->finished, &wp->mtx);
	mtx_unlock(&wp->mtx);

	workers_wait(wp);
}

void
workers_search(struct worker_pool *wp, position *pos, time_manager *tm, transposition_table *tt)
{
	mtx_lock(&wp->mtx);
	{
		assert(!wp->running);
		tt_new_search(tt);
		wp->sa = (struct search_args)
		{
			.pos=*pos,
			.tm=*tm,
			.tt=*tt
		};
		wp->search_parity = !wp->search_parity;
		wp->running = wp->num_workers;
	}
	mtx_unlock(&wp->mtx);

	cnd_broadcast(&wp->request);
}
