/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* CDTV DeBox picture subset. The vector ABI follows the CDTV SDK.
 * The decoder is based on compressed picture data and the corresponding
 * public bitmap output. All block sizes and offsets are big endian. */
#include <aros/libcall.h>
#include <exec/memory.h>
#include <graphics/gfx.h>
#include <proto/exec.h>

#define BAD_HEADER (-1)
#define BAD_DATA   (-2)
#define BAD_TYPE   (-3)
#define NO_MEMORY  (-4)
#define RANGE_BYTES 54  /* CDTV RangeInfo including 32 color indices */

struct Block {
    UBYTE check, version, reserved, type;
    UBYTE flags, method, plane, reference;
    ULONG size, packed;
};

struct Info {
    ULONG size, colors, ranges;
    UWORD width, height;
    UBYTE depth, flags;
    UWORD modes;
    UBYTE numColors, numRanges, transparent, pad;
    ULONG reserved;
};

static LONG picture(const UBYTE *header, const UBYTE **data, ULONG *size)
{
    const struct Block *pic = (const struct Block *)(header ? header : *data);

    if (!pic || !*data || pic->version != 1 || pic->packed > 0x7fffffff)
        return BAD_HEADER;
    if (pic->type != 1 || pic->method != 16)
        return BAD_TYPE;
    if (!header)
        *data += sizeof(*pic);
    *size = pic->packed;
    return 0;
}

/* The packed length includes any word padding, but excludes the header. */
static const struct Block *nextBlock(const UBYTE **data, ULONG *left)
{
    const struct Block *b = (const struct Block *)*data;

    if (*left < sizeof(*b) || b->version != 1 || b->type ||
        b->packed > *left - sizeof(*b) || (b->packed & 1))
        return NULL;
    *left -= sizeof(*b) + b->packed;
    *data += sizeof(*b) + b->packed;
    return b;
}

/* A flag byte describes up to eight literals or 12-bit backwards
 * distances. Copy forwards so a short distance can expand a repeated run. */
static BOOL unpack(const UBYTE *src, ULONG len, UBYTE *out, ULONG size)
{
    ULONG pos = 0;
    while (pos < size) {
        if (!len)
            return FALSE;
        UBYTE bits = *src++;
        len--;
        for (UWORD bit = 1; bit < 256 && pos < size; bit <<= 1) {
            if (bits & bit) {
                if (!len)
                    return FALSE;
                out[pos++] = *src++;
                len--;
            } else {
                if (len < 2)
                    return FALSE;
                ULONG distance = src[0] | ((src[1] & 0xf0) << 4);
                ULONG count = 3 + (src[1] & 15);
                if (!distance || distance > pos || count > size - pos)
                    return FALSE;
                src += 2;
                len -= 2;
                while (count--) {
                    out[pos] = out[pos - distance];
                    pos++;
                }
            }
        }
    }
    return TRUE;
}

static BOOL relocate(ULONG *offset, struct Info *info, ULONG bytes)
{
    if (!*offset)
        return TRUE;
    if ((*offset & 1) || *offset < sizeof(*info) || *offset > info->size ||
        bytes > info->size - *offset)
        return FALSE;
    *offset += (IPTR)info;
    return TRUE;
}

AROS_LH3(APTR, DecompBMInfo,
    AROS_LHA(APTR, buffer, A0),
    AROS_LHA(const UBYTE *, header, A1),
    AROS_LHA(const UBYTE *, data, A2),
    struct Library *, base, 13, DeBox)
{
    AROS_LIBFUNC_INIT

    ULONG left;
    if (picture(header, &data, &left))
        return NULL;
    const struct Block *b = nextBlock(&data, &left);
    if (!b || b->size < sizeof(struct Info) || b->size > 0x7fffffff)
        return NULL;
    struct Info *info = buffer ? buffer : AllocVec(b->size, MEMF_ANY);
    if (!info)
        return NULL;
    const UBYTE *src = (const UBYTE *)(b + 1);
    if (!b->method && b->packed >= b->size)
        CopyMem(src, info, b->size);
    else if (b->method != 1 || !unpack(src, b->packed, (UBYTE *)info, b->size))
        goto fail;
    if (info->size == b->size &&
        relocate(&info->colors, info, 2 * info->numColors) &&
        relocate(&info->ranges, info, RANGE_BYTES * info->numRanges))
        return info;
fail:
    if (!buffer)
        FreeVec(info);
    return NULL;

    AROS_LIBFUNC_EXIT
}

AROS_LH1(void, FreeBMInfo, AROS_LHA(APTR, info, A0),
    struct Library *, base, 14, DeBox)
{
    AROS_LIBFUNC_INIT
    FreeVec(info);
    AROS_LIBFUNC_EXIT
}

/* Column runs advance down the plane, then wrap to the next column.
 * Method 2 selects literal, fill, or copy-from-reference runs. Method 5
 * escapes repeats and combines the expanded bytes with a reference by XOR. */
static LONG plane(const struct Block *b, struct BitMap *bm, UBYTE *mask)
{
    const UBYTE *src = (const UBYTE *)(b + 1);
    const UBYTE *end = src + b->packed;
    ULONG size = b->size;
    UBYTE *out, *ref = NULL;
    UBYTE escape = 0;
    ULONG pos = 0;

    if (!size || size != (ULONG)bm->BytesPerRow * bm->Rows ||
        b->plane > bm->Depth || b->packed < 2)
        return BAD_DATA;
    out = b->plane == bm->Depth ? mask : bm->Planes[b->plane];
    if (!out)
        return BAD_DATA;
    if (b->reference != b->plane) {
        if (b->reference >= bm->Depth || !(ref = bm->Planes[b->reference]))
            return BAD_DATA;
    }
    if (b->method == 3) {
        /* Only the zero-fill form occurs in the picture streams. */
        if (*src)
            return BAD_DATA;
        while (size--)
            *out++ = 0;
        return 0;
    }
    ULONG step = (src[0] << 8) | src[1];
    if (!step || step > size || size % step)
        return BAD_DATA;
    src += 2;
    if (b->method == 5 && src < end)
        escape = *src++;
    else if (b->method != 2)
        return BAD_DATA;

    ULONG left = size;
    while (left) {
        if (src == end)
            return BAD_DATA;
        UBYTE value = *src++;
        ULONG count = 1;
        BOOL literal = FALSE;
        BOOL combine = b->method == 5;
        if (combine) {
            if (value == escape) {
                if (src == end)
                    return BAD_DATA;
                count = *src++;
                if (count) {
                    if (src == end)
                        return BAD_DATA;
                    value = *src++;
                } else
                    count = 1;
            }
        } else if (value && value < 128) {
            literal = TRUE;
            count = value;
            if (count > end - src)
                return BAD_DATA;
        } else {
            if (src == end)
                return BAD_DATA;
            if (!value) {
                combine = TRUE;
                count = *src++;
            } else {
                count = 256 - value;
                value = *src++;
            }
        }
        if (!count || count > left)
            return BAD_DATA;
        left -= count;
        while (count--) {
            UBYTE byte = literal ? *src++ : value;
            if (combine && ref)
                byte ^= ref[pos];
            out[pos] = byte;
            pos += step;
            if (pos >= size)
                pos -= size - 1;
        }
    }
    return 0;
}

static LONG planes(const UBYTE *data, ULONG left, struct BitMap *bm, UBYTE *mask,
                   BOOL nested)
{
    while (left) {
        const struct Block *b = nextBlock(&data, &left);
        LONG error;
        if (!b)
            return BAD_HEADER;
        if (b->method == 1 && (b->flags & 0x40) && !nested) {
            /* The wrapper stores the intermediate block stream length
             * separately from the total uncompressed bitplane size. */
            if (b->packed < 4)
                return BAD_DATA;
            const ULONG *length = (const ULONG *)(b + 1);
            if (!*length || *length > 0x7fffffff)
                return BAD_DATA;
            UBYTE *blocks = AllocVec(*length, MEMF_ANY);
            if (!blocks)
                return NO_MEMORY;
            error = unpack((const UBYTE *)(length + 1), b->packed - 4, blocks, *length)
                ? planes(blocks, *length, bm, mask, TRUE) : BAD_DATA;
            FreeVec(blocks);
        } else
            error = plane(b, bm, mask);
        if (error)
            return error;
    }
    return 0;
}

AROS_LH4(LONG, DecompBitMap,
    AROS_LHA(const UBYTE *, header, A0),
    AROS_LHA(const UBYTE *, data, A1),
    AROS_LHA(struct BitMap *, bitmap, A2),
    AROS_LHA(UBYTE *, mask, A3),
    struct Library *, base, 15, DeBox)
{
    AROS_LIBFUNC_INIT

    ULONG left;
    LONG error = picture(header, &data, &left);
    if (error)
        return error;
    if (!nextBlock(&data, &left) || !left)
        return BAD_HEADER;
    if (!bitmap || !bitmap->Depth || bitmap->Depth > 8)
        return BAD_DATA;
    return planes(data, left, bitmap, mask, FALSE);

    AROS_LIBFUNC_EXIT
}
