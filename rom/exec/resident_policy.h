/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#ifndef EXEC_RESIDENT_POLICY_H
#define EXEC_RESIDENT_POLICY_H

#include <exec/nodes.h>
#include <exec/resident.h>
#include <string.h>

#define DEFERRED_RESIDENT_RESOURCE "deferredresident.resource"

struct DeferredResident
{
    CONST_STRPTR name;
    UBYTE type;
    CONST_STRPTR dependency;
    UBYTE dependency_type;
    /* Open this companion after a public open releases the loader lock. */
    CONST_STRPTR companion;
};

struct DeferredClass
{
    CONST_STRPTR id;
    CONST_STRPTR module;
    UBYTE type;
};

struct DeferredResidentPolicy
{
    struct Node resource;
    const struct DeferredResident *residents;
    const struct DeferredClass *classes;
    BOOL (*is_boot_rom)(const struct Resident *);
};

static inline const struct DeferredResident *DeferredResidentLookup(
    const struct DeferredResidentPolicy *policy, const struct Resident *resident)
{
    const struct DeferredResident *entry;

    if (!policy || !resident || !policy->is_boot_rom(resident))
        return NULL;

    for (entry = policy->residents; entry->name; ++entry)
        if (entry->type == resident->rt_Type && strcmp(entry->name, resident->rt_Name) == 0)
            return entry;

    return NULL;
}

#endif
