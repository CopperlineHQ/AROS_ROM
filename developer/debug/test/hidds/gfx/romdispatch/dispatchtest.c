/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */
#include <aros/debug.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <hidd/gfx.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/oop.h>
#include <string.h>

OOP_AttrBase MetaAttrBase;
OOP_AttrBase HiddColorMapAttrBase;

static IPTR readColor(OOP_Class *cl, OOP_Object *object, OOP_Msg message)
{
    struct pHidd_ColorMap_GetColor *color = (struct pHidd_ColorMap_GetColor *)message;
    if (!(BOOL)OOP_DoSuperMethod(cl, object, message))
        return FALSE;
    color->colorReturn->red = 0x1234;
    return TRUE;
}

static LONG elapsed(const struct DateStamp *start, const struct DateStamp *end)
{
    return (end->ds_Minute-start->ds_Minute) * (60 * TICKS_PER_SECOND) + end->ds_Tick-start->ds_Tick;
}

/* ROM class IDs should cost no RAM. Callers may reuse the storage they
 * pass for dynamic IDs immediately after registration. */
static BOOL testIDs(OOP_Class *parent)
{
    const char *name = "test.dispatch.temporary";
    char buffer[32];
    OOP_AttrBase first, second;
    BOOL ok;

    strcpy(buffer, name);
    first = OOP_ObtainAttrBase(buffer);
    if (!first)
        return FALSE;
    buffer[0] = 'X';
    second = OOP_ObtainAttrBase(name);
    if (second)
        OOP_ReleaseAttrBase(name);
    ok = first == second && OOP_GetAttrBase(name) == first;
    OOP_ReleaseAttrBase(name);
    ok = ok && !OOP_GetAttrBase(name);
    bug("HIDD DISPATCH: dynamic ID lifetime %ld, ROM class ID in RAM %ld\n",
        (LONG)ok, (LONG)(TypeOfMem(parent->ClassNode.ln_Name) != 0));
    return ok && !TypeOfMem(parent->ClassNode.ln_Name) &&
           !strcmp(parent->ClassNode.ln_Name, CLID_Hidd_ColorMap);
}

static BOOL testOverride(OOP_Class *parent, struct TagItem *cls_tags,
                         struct TagItem *object_tags, struct pHidd_ColorMap_GetColor *query)
{
    char name[] = "test.dispatch.derived";
    struct TagItem tags[] = {
        {aMeta_ID, (IPTR)name}, {TAG_MORE, (IPTR)cls_tags}
    };
    OOP_Class *derived = (OOP_Class *)OOP_NewObject(NULL, CLID_HiddMeta, tags);
    OOP_Class *owner = NULL;
    OOP_Object *object = derived ? OOP_NewObject(derived, NULL, object_tags) : NULL;
    BOOL result = FALSE;

    name[0] = 'X';
    if (object && !strcmp(derived->ClassNode.ln_Name, "test.dispatch.derived") &&
        OOP_DoMethod(object, (OOP_Msg)query) && query->colorReturn->red == 0x1234)
    {
        OOP_MethodFunc method = OOP_GetMethod(object, query->mID, &owner);
        if (method == readColor && owner == derived && method(owner, object, (OOP_Msg)query))
        {
            OOP_MethodID dispose = OOP_GetMethodID(IID_Root, moRoot_Dispose);
            OOP_MethodFunc inherited = OOP_GetMethod(object, dispose, &owner);
            query->colorNo = 8;
            result = inherited && owner == parent && !OOP_DoMethod(object, (OOP_Msg)query);
            query->colorNo = 0;
        }
    }
    if (object)
        OOP_DisposeObject(object);
    if (derived)
        OOP_DisposeObject((OOP_Object *)derived);
    return result;
}

static BOOL testInheritedRoot(OOP_Class *parent, struct TagItem *cls_tags, struct TagItem *object_tags)
{
    OOP_Class *derived = (OOP_Class *)OOP_NewObject(NULL, CLID_MIMeta, cls_tags);
    OOP_Class *owner = NULL;
    OOP_Object *object = derived ? OOP_NewObject(derived, NULL, object_tags) : NULL;
    IPTR entries = 0;
    BOOL result = FALSE;

    if (object)
    {
        OOP_MethodID dispose = OOP_GetMethodID(IID_Root, moRoot_Dispose);
        OOP_GetAttr(object, aHidd_ColorMap_NumEntries, &entries);
        result = entries == 8 && OOP_GetMethod(object, dispose, &owner) && owner == parent;
        OOP_DisposeObject(object);
    }
    if (derived)
        OOP_DisposeObject((OOP_Object *)derived);
    return result;
}

int main(void)
{
    static const struct OOP_MethodDescr parent_methods[] = {
        {readColor, moHidd_ColorMap_GetColor}, {NULL, 0}
    };
    static const struct OOP_InterfaceDescr interfaces[] = {
        {parent_methods, IID_Hidd_ColorMap, 1}, {NULL, NULL, 0}
    };
    struct OOP_ABDescr attrs[] = {{IID_Meta, &MetaAttrBase}, {IID_Hidd_ColorMap, &HiddColorMapAttrBase}, {NULL, NULL}};
    struct DateStamp start, end;
    HIDDT_Color color;
    struct pHidd_ColorMap_GetColor query = {0};
    OOP_Class *parent, *owner = NULL;
    OOP_Object *base_object = NULL;
    OOP_MethodFunc method;
    LONG count, result = RETURN_FAIL;
    BOOL obtained = FALSE;

    *(volatile UWORD *)0xdff1be = 0x0b73;
    obtained = OOP_ObtainAttrBases(attrs);
    if (!obtained)
        goto done;
    parent = OOP_FindClass(CLID_Hidd_ColorMap);
    struct TagItem cls_tags[] = {
        {aMeta_SuperPtr, (IPTR)parent}, {aMeta_InterfaceDescr, (IPTR)interfaces},
        {aMeta_InstSize, 0}, {TAG_DONE, 0}
    };
    struct TagItem object_tags[] = {{aHidd_ColorMap_NumEntries, 8}, {TAG_DONE, 0}};
    if (!parent)
        goto done;
    *(volatile UWORD *)0xdff1be = 0x0b74;
    base_object = OOP_NewObject(parent, NULL, object_tags);
    if (!base_object)
        goto done;
    *(volatile UWORD *)0xdff1be = 0x0b75;
    query.mID = OOP_GetMethodID(IID_Hidd_ColorMap, moHidd_ColorMap_GetColor);
    query.colorNo = 0;
    query.colorReturn = &color;
    method = OOP_GetMethod(base_object, query.mID, &owner);
    if (!method || owner != parent || !(BOOL)method(owner, base_object, (OOP_Msg)&query) || color.red)
        goto done;

    *(volatile UWORD *)0xdff1be = 0x0b70;
    DateStamp(&start);
    for (count = 0; count < 12000; ++count)
        if (!(BOOL)OOP_DoMethod(base_object, (OOP_Msg)&query))
            goto done;
    DateStamp(&end);
    *(volatile UWORD *)0xdff1be = 0x0b71;
    bug("HIDD DISPATCH: 12000 base calls in %ld ticks\n", (long)elapsed(&start, &end));

    if (!testOverride(parent, cls_tags, object_tags, &query) ||
        !testInheritedRoot(parent, cls_tags, object_tags) || !testIDs(parent))
        goto done;

    result = RETURN_OK;
done:
    if (base_object)
        OOP_DisposeObject(base_object);
    if (obtained)
        OOP_ReleaseAttrBases(attrs);
    bug("HIDD DISPATCH: %s\n", result == RETURN_OK ? "base dispatch and runtime HIDD and MI subclasses passed" : "FAIL");
    *(volatile UWORD *)0xdff1be = result == RETURN_OK ? 0x0b72 : 0x0b78;
    return result;
}
