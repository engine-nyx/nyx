#ifndef COMPAT_THREADS_H
#define COMPAT_THREADS_H

#if !defined(_WIN32) || (defined(__has_include) && __has_include(<threads.h>))

#include <threads.h>

#else // _WIN32

#include <stdlib.h>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif // WIN32_LEAN_AND_MEAN
#include <windows.h>

typedef HANDLE thrd_t;
typedef int (*thrd_start_t)(void *);

enum
{
	thrd_success  = 0,
	thrd_busy     = 1,
	thrd_error    = 2,
	thrd_nomem    = 3,
	thrd_timedout = 4,
};

enum { mtx_plain = 0x1, mtx_recursive = 0x2, mtx_timed = 0x4 };

typedef CRITICAL_SECTION mtx_t;
typedef CONDITION_VARIABLE cnd_t;

typedef struct
{
	thrd_start_t fn;
	void *arg;
} compat_thrd_ctx;

static inline DWORD WINAPI
compat_thrd_entry(LPVOID p)
{
	compat_thrd_ctx ctx = *(compat_thrd_ctx *) p;
	free(p);
	return (DWORD) ctx.fn(ctx.arg);
}

static inline int
thrd_create(thrd_t *t, thrd_start_t fn, void *arg)
{
	compat_thrd_ctx *ctx = malloc(sizeof(*ctx));
	if (!ctx) return thrd_nomem;
	ctx->fn = fn;
	ctx->arg = arg;
	*t = CreateThread(NULL, 0, compat_thrd_entry, ctx, 0, NULL);
	if (!*t)
	{
		free(ctx);
		return thrd_error;
	}
	return thrd_success;
}

static inline int
thrd_join(thrd_t t, int *res)
{
	if (WaitForSingleObject(t, INFINITE) != WAIT_OBJECT_0) return thrd_error;
	if (res)
	{
		DWORD code = 0;
		GetExitCodeThread(t, &code);
		*res = (int) code;
	}
	CloseHandle(t);
	return thrd_success;
}

static inline int
mtx_init(mtx_t *mtx, int type)
{
	(void) type;
	InitializeCriticalSection(mtx);
	return thrd_success;
}

static inline void
mtx_destroy(mtx_t *mtx)
{
	DeleteCriticalSection(mtx);
}

static inline int
mtx_lock(mtx_t *mtx)
{
	EnterCriticalSection(mtx);
	return thrd_success;
}

static inline int
mtx_trylock(mtx_t *mtx)
{
	return TryEnterCriticalSection(mtx) ? thrd_success : thrd_busy;
}

static inline int
mtx_unlock(mtx_t *mtx)
{
	LeaveCriticalSection(mtx);
	return thrd_success;
}

static inline int
cnd_init(cnd_t *cnd)
{
	InitializeConditionVariable(cnd);
	return thrd_success;
}

static inline void
cnd_destroy(cnd_t *cnd)
{
	(void) cnd;
}

static inline int
cnd_signal(cnd_t *cnd)
{
	WakeConditionVariable(cnd);
	return thrd_success;
}

static inline int
cnd_broadcast(cnd_t *cnd)
{
	WakeAllConditionVariable(cnd);
	return thrd_success;
}

static inline int
cnd_wait(cnd_t *cnd, mtx_t *mtx)
{
	return SleepConditionVariableCS(cnd, mtx, INFINITE) ? thrd_success : thrd_error;
}

// nyx/time.h declares an enumerator named INFINITE.
#undef INFINITE

#endif // _WIN32

#endif // COMPAT_THREADS_H
