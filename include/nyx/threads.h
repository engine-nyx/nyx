// Copyright (c) 2026 Kilian Chung
// SPDX-License-Identifier: NLPL

#ifndef NYX_THREADS_H
#define NYX_THREADS_H

#include <compat/threads.h>
#include <nyx/int.h>
#include <nyx/position.h>
#include <nyx/time.h>
#include <nyx/transposition.h>
#include <nyx/types.h>

struct search_args
{
	position pos;
	time_manager tm;
	transposition_table tt;
};

struct worker_pool
{
	thrd_t *workers;
	usize num_workers, running, ready;

	mtx_t mtx;
	cnd_t request, finished;
	bool shutdown, search_parity;

	struct search_args sa;
};

void workers_wait(struct worker_pool *wp);
void workers_shutdown(struct worker_pool *wp);
void worker_pool_resize(struct worker_pool *wp, usize num_workers);
void workers_search(struct worker_pool *wp, position *pos, time_manager *tm, transposition_table *tt);

#endif // NYX_THREADS_H
