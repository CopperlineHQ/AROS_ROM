/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#include <aros/debug.h>
#include <dos/dos.h>
#include <exec/memory.h>
#include <libraries/gadtools.h>
#include <proto/exec.h>
#include <proto/gadtools.h>
#include <string.h>

static struct NewMenu mixed[] = {
    { NM_TITLE, "Menu" },
    { NM_ITEM, "Parent", "P" },
    { NM_IGNORE },
    { NM_SUB, "First" },
    { NM_SUB, "Second", "Ctrl S", NM_COMMANDSTRING },
    { NM_ITEM, NM_BARLABEL },
    { NM_ITEM, "Last", "L", 0, 0, (APTR)42 },
    { NM_END }
};

static BOOL labels(struct Menu *menu)
{
    struct MenuItem *parent = menu->FirstItem;
    struct MenuItem *a = parent ? parent->SubItem : NULL;
    struct MenuItem *b = a ? a->NextItem : NULL;
    struct MenuItem *bar = parent ? parent->NextItem : NULL;
    struct MenuItem *last = bar ? bar->NextItem : NULL;
    if (!b || !last || (bar->Flags & ITEMTEXT) || !bar->ItemFill)
        return FALSE;
    struct IntuiText *label = parent->ItemFill;
    struct IntuiText *first = a->ItemFill;
    struct IntuiText *second = b->ItemFill;
    return label && label->NextText && label->NextText->IText &&
           !(parent->Flags & COMMSEQ) && first && !first->NextText &&
           !strcmp(first->IText, "First") && second && second->NextText &&
           !strcmp(second->NextText->IText, "Ctrl S") &&
           last->Command == 'L' && GTMENUITEM_USERDATA(last) == (APTR)42;
}

int main(void)
{
    static struct NewMenu plain[26];
    struct Menu *menu;
    ULONG i, before, used;
    BOOL ok;

    plain[0].nm_Type = NM_TITLE;
    plain[0].nm_Label = "Plain";
    for (i = 1; i <= 24; ++i)
    {
        plain[i].nm_Type = NM_ITEM;
        plain[i].nm_Label = "Item";
    }
    plain[25].nm_Type = NM_END;
    Forbid();
    before = AvailMem(MEMF_ANY);
    menu = CreateMenusA(plain, NULL);
    used = before - AvailMem(MEMF_ANY);
    if (menu)
        FreeMenus(menu);
    ok = menu && used <= 1664 && AvailMem(MEMF_ANY) == before;
    Permit();

    menu = CreateMenusA(mixed, NULL);
    BOOL mixedOK = menu && labels(menu);
    if (menu)
        FreeMenus(menu);
    bug("MENU TEXT TEST: 24 items %lu bytes, mixed %ld, %s\n",
        used, (LONG)mixedOK, ok && mixedOK ? "pass" : "FAIL");
    return ok && mixedOK ? RETURN_OK : RETURN_FAIL;
}
