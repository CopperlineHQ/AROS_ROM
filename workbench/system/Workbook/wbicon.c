/*
    Copyright (C) 2011-2026, The AROS Development Team. All rights reserved.

    Desc: Workbook Icon Class
*/

#define DEBUG 0
#include <string.h>

#include <aros/debug.h>

#include <proto/icon.h>
#include <proto/intuition.h>
#include <proto/gadtools.h>
#include <proto/utility.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/icon.h>
#include <proto/graphics.h>
#include <proto/workbench.h>

#include <intuition/cghooks.h>

#include "workbook_intern.h"
#include "classes.h"

struct wbIcon {
    STRPTR             File;
    struct DiskObject *Icon;
    STRPTR             Label;
    struct Screen     *Screen;
    WORD               DrawOffsetX;
    WORD               DrawOffsetY;
    BOOL               Positioned;
};

const struct TagItem wbIcon_DrawTags[] = {
    { ICONDRAWA_Frameless, TRUE, },
    { ICONDRAWA_Borderless, TRUE, },
    { ICONDRAWA_EraseBackground, FALSE, },
    { TAG_DONE },
};

void wbIcon_Update(Class *cl, Object *obj)
{
    struct WorkbookBase *wb = (APTR)cl->cl_UserData;
    struct wbIcon *my = INST_DATA(cl, obj);
    struct Rectangle rect;
    UWORD w,h;

    /* Update the parent's idea of how big we are
     */
    GetIconRectangleA(&my->Screen->RastPort, my->Icon, (STRPTR)my->Label, &rect, (struct TagItem *)wbIcon_DrawTags);

    w = (rect.MaxX - rect.MinX) + 1;
    h = (rect.MaxY - rect.MinY) + 1;
    my->DrawOffsetX = -rect.MinX;
    my->DrawOffsetY = -rect.MinY;

    /* If the icon is outside of the bounds for this
     * screen, ignore the position information
     */
    if ((my->Icon->do_CurrentX != NO_ICON_POSITION ||
         my->Icon->do_CurrentY != NO_ICON_POSITION) && my->Screen) {
        if ((my->Icon->do_CurrentX != NO_ICON_POSITION &&
            (my->Icon->do_CurrentX < my->Screen->LeftEdge ||
            (my->Icon->do_CurrentX > (my->Screen->LeftEdge + my->Screen->Width - w)))) ||
            (my->Icon->do_CurrentY != NO_ICON_POSITION &&
            (my->Icon->do_CurrentY < my->Screen->TopEdge ||
            (my->Icon->do_CurrentY > (my->Screen->TopEdge + my->Screen->Height - h))))) {
            my->Icon->do_CurrentY = NO_ICON_POSITION;
            my->Icon->do_CurrentX = NO_ICON_POSITION;
        }
    }

    D(bug("%s: %dx%d @%d,%d (%s)\n", my->File, (int)w, (int)h, (WORD)my->Icon->do_CurrentX, (WORD)my->Icon->do_CurrentY, my->Label));
    my->Positioned = my->Icon->do_CurrentX != NO_ICON_POSITION &&
                     my->Icon->do_CurrentY != NO_ICON_POSITION;
    SetAttrs(obj,
        GA_Left, (my->Icon->do_CurrentX == NO_ICON_POSITION) ? ~0 : my->Icon->do_CurrentX + rect.MinX,
        /* Classic Workbench leaves one pixel between Y=0 icons and the
         * inner top edge of the window or backdrop screen. */
        GA_Top, (my->Icon->do_CurrentY == NO_ICON_POSITION) ? ~0 : my->Icon->do_CurrentY + rect.MinY + 1,
        GA_Width, w,
        GA_Height, h,
        TAG_END);
}

// OM_NEW
static IPTR wbIconNew(Class *cl, Object *obj, struct opSet *ops)
{
    struct WorkbookBase *wb = (APTR)cl->cl_UserData;
    struct wbIcon *my;
    CONST_STRPTR file, label = "???";

    obj = (Object *)DoSuperMethodA(cl, obj, (Msg)ops);
    if (obj == NULL)
        return 0;

    my = INST_DATA(cl, obj);

    my->File = NULL;
    my->Icon = (struct DiskObject *)GetTagData(WBIA_Icon, (IPTR)NULL, ops->ops_AttrList);
    my->Screen = (struct Screen *)GetTagData(WBIA_Screen, (IPTR)NULL, ops->ops_AttrList);
    if (my->Icon != NULL) {
        if (my->Icon->do_Gadget.GadgetText != NULL &&
            my->Icon->do_Gadget.GadgetText->IText != NULL)
            label = my->Icon->do_Gadget.GadgetText->IText;
    } else {
        file = (CONST_STRPTR)GetTagData(WBIA_File, (IPTR)NULL, ops->ops_AttrList);
        if (file == NULL)
            goto error;

        my->File = StrDup(file);
        if (my->File == NULL)
            goto error;

        strcpy(my->File, file);

        label = FilePart(my->File);

        my->Icon = GetIconTags(my->File,
                               ICONGETA_Screen, my->Screen,
                               ICONGETA_FailIfUnavailable, FALSE,
                               TAG_END);
        if (my->Icon == NULL)
            goto error;

    }

    my->Label = StrDup((CONST_STRPTR)GetTagData(WBIA_Label, (IPTR)label, ops->ops_AttrList));
    if (my->Label == NULL)
        goto error;

    wbIcon_Update(cl, obj);

    return (IPTR)obj;

error:
    if (my->File)
        FreeVec(my->File);
    DoSuperMethod(cl, obj, OM_DISPOSE);
    return 0;
}

// OM_DISPOSE
static IPTR wbIconDispose(Class *cl, Object *obj, Msg msg)
{
    struct WorkbookBase *wb = (APTR)cl->cl_UserData;
    struct wbIcon *my = INST_DATA(cl, obj);
#if 0
    struct TagItem tags[] = {
        { ICONPUTA_OnlyUpdatePosition, TRUE },
        { TAG_END } };

    /* If need be, update the on-disk Icon's position information */
    PutIconTagList(my->File, my->Icon, tags);
#endif

    if (wb->wb_LastIcon == obj)
        wb->wb_LastIcon = NULL;

    /* If my->File is set, then we allocated it
     * and my->Icon. Otherwise, Icon was passed in
     * via WBIA_Icon, and its the caller's responsibility.
     */
    if (my->File) {
        FreeVec(my->File);
        if (my->Icon)
            FreeDiskObject(my->Icon);
    }

    if (my->Label)
        FreeVec(my->Label);

    return DoSuperMethodA(cl, obj, msg);
}

// OM_GET
static IPTR wbIconGet(Class *cl, Object *obj, struct opGet *opg)
{
    struct wbIcon *my = INST_DATA(cl, obj);
    IPTR rc = TRUE;

    switch (opg->opg_AttrID) {
    case WBIA_File:
        *(opg->opg_Storage) = (IPTR)my->File;
        break;
    case WBIA_Label:
        *(opg->opg_Storage) = (IPTR)my->Label;
        break;
    case WBIA_Positioned:
        *(opg->opg_Storage) = my->Positioned;
        break;
    default:
        rc = DoSuperMethodA(cl, obj, (Msg)opg);
        break;
    }

    return rc;
}

// GM_RENDER
static IPTR wbIconRender(Class *cl, Object *obj, struct gpRender *gpr)
{
    struct WorkbookBase *wb = (APTR)cl->cl_UserData;
    struct wbIcon *my = INST_DATA(cl, obj);
    struct RastPort *rp = gpr->gpr_RPort;
    struct Window *win = gpr->gpr_GInfo->gi_Window;
    struct Region *clip;
    struct Gadget *gadget = (struct Gadget *)obj;       /* Legal for 'gadgetclass' */
    WORD x,y;

    x = gadget->LeftEdge + my->DrawOffsetX;
    y = gadget->TopEdge + my->DrawOffsetY;

    /* Clip to the window for drawing */
    clip = wbClipWindow(wb, win);
    DrawIconStateA(rp, my->Icon, (STRPTR)my->Label, x, y,
        (gadget->Flags & GFLG_SELECTED) ? TRUE : FALSE, (struct TagItem *)wbIcon_DrawTags);
    wbUnclipWindow(wb, win, clip);

    return 0;
}

/* Selection belongs to the Workbook task, which also owns the icon lists.
 * An ordinary second click opens an icon without toggling its image off. */
void wbIconSelect(struct WorkbookBase *wb, Object *obj, struct Window *win,
                  const struct IntuiMessage *click, BOOL extend)
{
    struct Gadget *g = (struct Gadget *)obj;
    BOOL selected = (g->Flags & GFLG_SELECTED) != 0;
    /* Recognise the second click before applying Shift's selection toggle.
     * The first Shift-click may have selected or deselected this icon. */
    BOOL open = click && wb->wb_LastIcon == obj &&
        DoubleClick(wb->wb_ClickSeconds, wb->wb_ClickMicros,
                    click->Seconds, click->Micros);
    BOOL select = click && (open || !extend || !selected);

    if (click) {
        wb->wb_LastIcon = open ? NULL : obj;
        wb->wb_ClickSeconds = click->Seconds;
        wb->wb_ClickMicros = click->Micros;
    }
    if (select != selected) {
        if (select)
            g->Flags |= GFLG_SELECTED;
        else
            g->Flags &= ~GFLG_SELECTED;
        AddGadget(win, g, 0);
        RefreshGList(g, win, NULL, 1);
        RemoveGadget(win, g);
    }
    if (open) {
        STACKED ULONG method = WBIM_Open;
        DoMethodA(obj, (Msg)&method);
    }
}

// WBIM_Open
static IPTR wbIconOpen(Class *cl, Object *obj, Msg msg)
{
    struct WorkbookBase *wb = (APTR)cl->cl_UserData;
    struct wbIcon *my = INST_DATA(cl, obj);

    struct TagItem tags[] = {
        { NP_Seglist,     (IPTR)wb->wb_OpenerSegList },
        { NP_Arguments,   (IPTR)my->File },
        { NP_FreeSeglist, FALSE },
        /* The opener gets an absolute path. Inheriting Workbook's
         * PROGDIR lock can fail before the child starts if the boot
         * disk was ejected. Let the child request missing media. */
        { NP_HomeDir,     BNULL },
        { NP_WindowPtr,   0 },
        { TAG_END, 0 },
    };
    CreateNewProc(tags);

    return TRUE;
}

// WBIM_Copy
static IPTR wbIconCopy(Class *cl, Object *obj, Msg msg)
{
    return FALSE;
}

// WBIM_Rename
static IPTR wbIconRename(Class *cl, Object *obj, Msg msg)
{
    return FALSE;
}

// WBIM_Info
static IPTR wbIconInfo(Class *cl, Object *obj, Msg msg)
{
    struct WorkbookBase *wb = (APTR)cl->cl_UserData;
    struct wbIcon *my = INST_DATA(cl, obj);

    return WBInfo(BNULL, my->File, NULL);
}

// WBIM_Snapshot
static IPTR wbIconSnapshot(Class *cl, Object *obj, Msg msg)
{
    return FALSE;
}

// WBIM_Unsnapshot
static IPTR wbIconUnsnapshot(Class *cl, Object *obj, Msg msg)
{
    return FALSE;
}

// WBIM_Leave_Out
static IPTR wbIconLeaveOut(Class *cl, Object *obj, Msg msg)
{
    return FALSE;
}

// WBIM_Put_Away
static IPTR wbIconPutAway(Class *cl, Object *obj, Msg msg)
{
    return FALSE;
}

// WBIM_Delete
static IPTR wbIconDelete(Class *cl, Object *obj, Msg msg)
{
    return FALSE;
}

// WBIM_Format
static IPTR wbIconFormat(Class *cl, Object *obj, Msg msg)
{
    return FALSE;
}

// WBIM_Empty_Trash
static IPTR wbIconEmptyTrash(Class *cl, Object *obj, Msg msg)
{
    return FALSE;
}

static IPTR dispatcher(Class *cl, Object *obj, Msg msg)
{
    IPTR rc = 0;

    switch (msg->MethodID) {
    case OM_NEW:           rc = wbIconNew(cl, obj, (APTR)msg); break;
    case OM_DISPOSE:       rc = wbIconDispose(cl, obj, (APTR)msg); break;
    case OM_GET:           rc = wbIconGet(cl, obj, (APTR)msg); break;
    case GM_RENDER:        rc = wbIconRender(cl, obj, (APTR)msg); break;
    case WBIM_Open:        rc = wbIconOpen(cl, obj, msg); break;
    case WBIM_Copy:        rc = wbIconCopy(cl, obj, msg); break;
    case WBIM_Rename:      rc = wbIconRename(cl, obj, msg); break;
    case WBIM_Info:        rc = wbIconInfo(cl, obj, msg); break;
    case WBIM_Snapshot:    rc = wbIconSnapshot(cl, obj, msg); break;
    case WBIM_Unsnapshot:  rc = wbIconUnsnapshot(cl, obj, msg); break;
    case WBIM_Leave_Out:   rc = wbIconLeaveOut(cl, obj, msg); break;
    case WBIM_Put_Away:    rc = wbIconPutAway(cl, obj, msg); break;
    case WBIM_Delete:      rc = wbIconDelete(cl, obj, msg); break;
    case WBIM_Format:      rc = wbIconFormat(cl, obj, msg); break;
    case WBIM_Empty_Trash: rc = wbIconEmptyTrash(cl, obj, msg); break;
    default:               rc = DoSuperMethodA(cl, obj, msg); break;
    }

    return rc;
}

Class *WBIcon_MakeClass(struct WorkbookBase *wb)
{
    Class *cl;

    cl = MakeClass( NULL, "gadgetclass", NULL,
                    sizeof(struct wbIcon),
                    0);
    if (cl != NULL) {
        cl->cl_Dispatcher.h_Entry = HookEntry;
        cl->cl_Dispatcher.h_SubEntry = dispatcher;
        cl->cl_Dispatcher.h_Data = NULL;
        cl->cl_UserData = (IPTR)wb;
    }

    return cl;
}
