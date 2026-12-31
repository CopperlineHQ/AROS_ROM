/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* The Amiga ROM build fills this reserved read-only area after the final link. */
__asm__(".pushsection .rodata\n.balign 4\n.globl aros_hidd_dispatch_data\n"
        "aros_hidd_dispatch_data:\n.space 8192\n"
        ".size aros_hidd_dispatch_data, .-aros_hidd_dispatch_data\n.popsection");
extern const UBYTE aros_hidd_dispatch_data[];
#define HIDD_ROM_MAGIC 0x48494444UL

struct rom_hidd_class
{
    const struct OOP_InterfaceDescr *descriptor;
    const struct OOP_InterfaceDescr *parent_descriptor;
    ULONG interfaces_offset;
    ULONG methods_offset;
    UWORD num_interfaces;
    UWORD num_methods;
};

struct rom_hidd_directory
{
    ULONG magic;
    ULONG count;
    struct rom_hidd_class classes[];
};

_Static_assert(sizeof(OOP_Class *) == 4 && sizeof(struct rom_hidd_class) == 20 &&
               sizeof(struct if_info) == 8, "ROM HIDD catalog layout");

static inline const struct rom_hidd_directory *romDirectory(void)
{
    return (const struct rom_hidd_directory *)aros_hidd_dispatch_data;
}

/* Only the final ROM link defines these pools. In RAM and standalone
 * builds the weak bounds are zero, so all IDs retain private copies. */
BOOL HiddRomString(CONST_STRPTR id)
{
    extern const UBYTE _romstr_start[] __attribute__((weak));
    extern const UBYTE _romstr_end[] __attribute__((weak));
    extern const UBYTE _extstr_start[] __attribute__((weak));
    extern const UBYTE _extstr_end[] __attribute__((weak));
    IPTR address = (IPTR)id;
    return (address >= (IPTR)_romstr_start && address < (IPTR)_romstr_end) ||
           (address >= (IPTR)_extstr_start && address < (IPTR)_extstr_end);
}

static inline __attribute__((always_inline)) OOP_Class *romMethodOwner(const struct hiddmeta_inst *inst, ULONG index)
{
    /* The ROM stores the defining class's distance in pointer-sized
     * steps. Follow the existing class links instead of keeping five
     * ancestor pointers in every class. Most methods belong to self. */
    OOP_Class *owner = (OOP_Class *)inst;
    UBYTE offset = inst->data.rom_owner_offsets[index];
    while (offset)
    {
        owner = owner->superclass;
        offset -= sizeof(owner);
    }
    return owner;
}

static struct IFMethod unpackMethod(const struct hiddmeta_inst *inst, ULONG index)
{
    struct IFMethod method;
    method.MethodFunc = (IFMethodFunc_t)inst->data.rom_methods[index];
    method.mClass = method.MethodFunc ? romMethodOwner(inst, index) : NULL;
    return method;
}

static BOOL selectRomClass(struct hiddmeta_inst *inst, const struct P_meta_allocdisptabs *msg,
                          struct IntOOPBase *OOPBase)
{
    const struct rom_hidd_directory *rom = romDirectory();
    const struct OOP_InterfaceDescr *parent_descriptor = NULL;
    const struct rom_hidd_class *record;
    const struct OOP_InterfaceDescr *desc;
    struct if_info *interfaces;
    ULONG index;

    if (rom->magic != HIDD_ROM_MAGIC || !msg->superclass)
        return FALSE;
    if (OOP_OCLASS(msg->superclass) == OOPBase->ob_HIDDMetaClass)
    {
        const struct hiddmeta_inst *parent = (const struct hiddmeta_inst *)msg->superclass;
        if (!parent->data.rom_methods)
            return FALSE;
        parent_descriptor = rom->classes[parent->data.rom_index].descriptor;
    }
    else if (msg->superclass != ROOTCLASSPTR)
        return FALSE;

    for (index = 0; index < rom->count; ++index)
    {
        record = &rom->classes[index];
        if (record->descriptor == msg->ifdescr && record->parent_descriptor == parent_descriptor)
            break;
    }
    if (index == rom->count)
        return FALSE;

    inst->data.rom_index = index;
    interfaces = (struct if_info *)(aros_hidd_dispatch_data + record->interfaces_offset);
    const struct if_info *introduced = NULL;
    for (desc = msg->ifdescr; desc->MethodTable; ++desc)
    {
        if (HiddHasInterface(msg->superclass, desc->InterfaceID, OOPBase))
            continue;
        if (introduced)
            return FALSE;
        for (index = 0; index < record->num_interfaces; ++index)
            if (strcmp(interfaces[index].interface_id, desc->InterfaceID) == 0)
                break;
        if (index == record->num_interfaces)
            return FALSE;
        introduced = &interfaces[index];
    }
    if (introduced)
    {
        ULONG base;
        if (!init_methodbase(introduced->interface_id, introduced->mtab_offset, &base, OOPBase))
            return FALSE;
        if (base != introduced->mtab_offset)
        {
            release_idbucket(introduced->interface_id, OOPBase);
            return FALSE;
        }
    }

    inst->base.numinterfaces = record->num_interfaces;
    inst->data.ifinfo = interfaces;
    inst->data.num_methods = record->num_methods;
    inst->data.rom_methods = (const ULONG *)(aros_hidd_dispatch_data + record->methods_offset);
    inst->data.rom_owner_offsets = (const UBYTE *)(inst->data.rom_methods + record->num_methods);
    return TRUE;
}

static BOOL materializeDispatch(struct hiddmeta_inst *inst, struct ExecBase *SysBase)
{
    ULONG index;
    struct IFMethod *copy;

    if (inst->data.methodtable)
        return TRUE;
    if (!inst->data.rom_methods)
        return FALSE;
    /* Introspection can request the original contiguous IFMethod array. */
    copy = AllocVec(sizeof(*copy) * inst->data.num_methods, MEMF_ANY);
    if (!copy)
        return FALSE;
    for (index = 0; index < inst->data.num_methods; ++index)
        copy[index] = unpackMethod(inst, index);
    Forbid();
    if (!inst->data.methodtable)
    {
        inst->data.methodtable = copy;
        copy = NULL;
    }
    Permit();
    FreeVec(copy);
    return TRUE;
}

static inline struct IFMethod lookupHiddMethod(const struct hiddmeta_inst *inst, ULONG index)
{
    struct IFMethod missing = { NULL, NULL };
    if (index >= inst->data.num_methods)
        return missing;
    if (inst->data.rom_methods)
        return unpackMethod(inst, index);
    return inst->data.methodtable[index];
}

BOOL HiddLookupPacked(OOP_Class *object_class, OOP_MethodID index, struct IFMethod *result,
                      struct IntOOPBase *OOPBase)
{
    const struct hiddmeta_inst *inst = (const struct hiddmeta_inst *)object_class;
    if (OOP_OCLASS(object_class) != OOPBase->ob_HIDDMetaClass || !inst->data.rom_methods)
        return FALSE;
    *result = lookupHiddMethod(inst, index);
    return TRUE;
}

static inline __attribute__((always_inline)) IPTR invokeRomMethod(OOP_Class *cl, OOP_Object *o, OOP_Msg msg)
{
    const struct hiddmeta_inst *inst = (const struct hiddmeta_inst *)cl;
    ULONG index = *msg;
    OOP_MethodFunc method;

    if (index >= inst->data.num_methods)
        return hiddmeta_unimplemented(cl, o, msg);
    method = (OOP_MethodFunc)inst->data.rom_methods[index];
    if (!method)
        return hiddmeta_unimplemented(cl, o, msg);
    return method(romMethodOwner(inst, index), o, msg);
}

static IPTR HIDD_RomDoMethod(OOP_Object *o, OOP_Msg msg)
{
    return invokeRomMethod(OOP_OCLASS(o), o, msg);
}

static IPTR HIDD_RomCoerceMethod(OOP_Class *cl, OOP_Object *o, OOP_Msg msg)
{
    return invokeRomMethod(cl, o, msg);
}
