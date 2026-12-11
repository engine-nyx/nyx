// Copyright (c) 2026 Kilian Chung
// SPDX-License-Identifier: NLPL

#include <assert.h>
#include <nyx/search.h>
#include <nyx/transposition.h>
#include <nyx/types.h>
#include <nyx/utils.h>
#include <stdlib.h>
#include <string.h>

constexpr usize cluster_size = 4;

static tt_entry *
cluster_of(const transposition_table *tt, u64 key)
{
	return &tt->entries[(key % (tt->capacity / cluster_size)) * cluster_size];
}

tt_entry
probe(const transposition_table *tt, u64 key)
{
	tt_entry *ent;
	usize i;

	ent = cluster_of(tt, key);
	for (i = 0; i < cluster_size; ++i)
	{
		if (ent[i].key == (key & BITMASK(16)))
			return ent[i];
	}

	return (tt_entry) { .bound=INVALID };
}

static u8
age(const transposition_table *tt, u8 generation)
{
	return (tt->generation - generation) & BITMASK(5);
}

void
store(transposition_table *tt, u64 key, tt_entry data)
{
	tt_entry *dest, *ent;
	usize i;

	assert(data.score >= -MATE_IN_ZERO && data.score <= MATE_IN_ZERO);

	data.generation = tt->generation;
	data.key = (u16) key;

	// replace data if entry already present
	ent = cluster_of(tt, key);
	for (i = 0; i < cluster_size; ++i)
	{
		if (ent[i].bound != INVALID && ent[i].key != (key & BITMASK(16))) continue;

		if (ent[i].bound == INVALID || data.depth >= ent[i].depth)
			ent[i] = data;

		return;
	}

	// replace older entries with strategy
	dest = ent = cluster_of(tt, key);
	for (i = 1; i < cluster_size; ++i)
		if (ent[i].depth - (PARAMETER(tt_age_weight) * age(tt, ent[i].generation)) < dest->depth - (PARAMETER(tt_age_weight) * age(tt, dest->generation)))
			dest = &ent[i];

	*dest = data;
}

void
tt_new_search(transposition_table *tt)
{
	++tt->generation;
}

void
tt_resize(transposition_table *tt, usize capacity)
{
	tt->capacity = ((capacity + (cluster_size - 1)) / cluster_size) * cluster_size;
	assert(tt->capacity >= 1000 && "TT needs at least 1k entries");
	tt->entries = realloc(tt->entries, tt->capacity * sizeof(tt_entry));
	assert(tt->entries && "Not enough memory for transposition table");
	tt_clear(tt);
}

bool
is_empty_entry(tt_entry ent)
{
	return !memcmp(&ent, &(tt_entry) {}, sizeof(tt_entry));
}

void
tt_clear(transposition_table *tt)
{
	usize i;

	memset(tt->entries, 0, tt->capacity * sizeof(tt_entry));

	for (i = 0; i < tt->capacity; ++i)
		assert(is_empty_entry(tt->entries[i]) && "Entry not empty after tt_clear");

	tt->generation = 0;
}

void
tt_free(transposition_table *tt)
{
	if (tt->entries)
		free(tt->entries);
}

unsigned
tt_hashfull(const transposition_table *tt)
{
	unsigned permille;
	usize i;
	tt_entry ent;

	permille = 0;

	for (i = 0; i < 1000; ++i)
	{
		ent = tt->entries[i];
		if (!age(tt, ent.generation) && ent.bound != INVALID)
			++permille;
	}

	return permille;
}
