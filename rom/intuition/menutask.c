/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.
    Copyright (C) 2001-2026, The MorphOS Development Team. All Rights Reserved.
*/

#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/alib.h>
#include <proto/layers.h>
#include <proto/graphics.h>
#include <proto/keymap.h>
#include <proto/cybergraphics.h>
#include <exec/memory.h>
#include <exec/alerts.h>
#include <exec/interrupts.h>
#include <exec/ports.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <intuition/imageclass.h>
#include <graphics/gfxmacros.h>
#include <graphics/rpattr.h>
#include <devices/inputevent.h>
#include <devices/input.h>
#include <devices/timer.h>
#include "inputhandler.h"
#include "intuition_intern.h"
#include <string.h>

#ifdef SKINS
#include "intuition_customize.h"
#endif

#include "menus.h"
#include "menutask.h"
#include <cybergraphx/cybergraphics.h>

#undef DEBUG
#define DEBUG 0
#include <aros/debug.h>

/**************************************************************************************************/

/* this #defines are taken from workbench/libs/gadtools/menus.c!! */

#define TEXT_AMIGAKEY_SPACING  6

#define ITEXT_EXTRA_LEFT   2
#define ITEXT_EXTRA_RIGHT  2
#define ITEXT_EXTRA_TOP    1
#define ITEXT_EXTRA_BOTTOM 1

/**************************************************************************************************/

/* Menu layers have no public Intuition window. Match the exact layer,
 * including submenus which can overlap their parent. */
static struct Window *MenuWindowAt(struct MenuHandlerData *mhd,
                                   struct IntuitionBase *IntuitionBase)
{
    struct LayersBase *LayersBase = GetPrivIBase(IntuitionBase)->LayersBase;
    struct Layer *layer;

    LockLayerInfo(&mhd->scr->LayerInfo);
    layer = WhichLayer(&mhd->scr->LayerInfo, mhd->scrmousex, mhd->scrmousey);
    UnlockLayerInfo(&mhd->scr->LayerInfo);
    if (!mhd->layerMenus)
        return layer ? layer->Window : NULL;
    if (mhd->submenuwin && layer == mhd->submenuwin->WLayer)
        return mhd->submenuwin;
    if (mhd->menuwin && layer == mhd->menuwin->WLayer)
        return mhd->menuwin;
    if (mhd->menubarwin && layer == mhd->menubarwin->WLayer)
        return mhd->menubarwin;
    return NULL;
}

static void HandleMouseMove(struct MenuHandlerData *mhd, struct IntuitionBase *IntuitionBase);
static void HandleMouseClick(struct InputEvent *ie, struct MenuHandlerData *mhd,
                             struct IntuitionBase *IntuitionBase);
static void HandleCheckItem(struct Window *win, struct MenuItem *item,
                            struct MenuHandlerData *mhd, struct IntuitionBase *IntuitionBase);

static void HighlightMenuTitle(struct Menu *menu, struct MenuHandlerData *mhd,
                               struct IntuitionBase *IntuitionBase);

static struct Menu *FindMenu(WORD *var, struct MenuHandlerData *mhd, struct IntuitionBase *IntuitionBase);
static struct MenuItem *FindItem(WORD *var, struct MenuHandlerData *mhd);
static struct MenuItem *FindSubItem(WORD *var, struct MenuHandlerData *mhd);

static void MakeMenuBarWin(struct MenuHandlerData *mhd, struct IntuitionBase *IntuitionBase);
static void KillMenuBarWin(struct MenuHandlerData *mhd, struct IntuitionBase *IntuitionBase);
static void RenderMenuBar(struct MenuHandlerData *mhd, struct IntuitionBase *IntuitionBase);

static void MakeMenuWin(struct MenuHandlerData *mhd, struct IntuitionBase *IntuitionBase);
static void KillMenuWin(struct MenuHandlerData *mhd, struct IntuitionBase *IntuitionBase);
static void RenderMenu(struct MenuHandlerData *mhd, struct IntuitionBase *IntuitionBase);
static void RenderMenuTitle(struct Menu *menu, struct MenuHandlerData *mhd,
                            struct IntuitionBase *IntuitionBase);

static void MakeSubMenuWin(struct MenuHandlerData *mhd, struct IntuitionBase *IntuitionBase);
static void KillSubMenuWin(struct MenuHandlerData *mhd, struct IntuitionBase *IntuitionBase);
static void RenderSubMenu(struct MenuHandlerData *mhd, struct IntuitionBase *IntuitionBase);

static void RenderItem(struct MenuItem *item, WORD itemtype,  struct Rectangle *box,
                       struct MenuHandlerData *mhd, struct IntuitionBase *IntuitionBase);

static void RenderMenuBG(struct Window *win, struct MenuHandlerData *mhd,
                         struct IntuitionBase *IntuitionBase);
static void RenderCheckMark(struct MenuItem *item, WORD itemtype, struct MenuHandlerData *mhd,
                            struct IntuitionBase *IntuitionBase);
static void RenderAmigaKey(struct MenuItem *item, WORD itemtype, struct MenuHandlerData *mhd,
                           struct IntuitionBase *IntuitionBase);
static void RenderDisabledPattern(struct RastPort *rp, WORD x1, WORD y1, WORD x2, WORD y2,
                                  struct MenuHandlerData *mhd, struct IntuitionBase *IntuitionBase);
static void RenderFrame(struct RastPort *rp, WORD x1, WORD y1, WORD x2, WORD y2, WORD state,
                        struct MenuHandlerData *mhd, struct IntuitionBase *IntuitionBase);
static void HighlightItem(struct MenuItem *item, WORD itemtype, struct MenuHandlerData *mhd,
                          struct IntuitionBase *IntuitionBase);
static WORD CalcMaxCommKeyWidth(struct Window *win, struct MenuHandlerData *mhd,
                                struct IntuitionBase *IntuitionBase);
static void AddToSelection(struct MenuHandlerData *mhd, struct IntuitionBase *IntuitionBase);

/**************************************************************************************************/

/***************************
**  DefaultMenuHandler()  **
***************************/
void DefaultMenuHandler(struct MenuTaskParams *taskparams)
{
    struct IntuitionBase    *IntuitionBase = taskparams->intuitionBase;
    struct GfxBase          *GfxBase = GetPrivIBase(IntuitionBase)->GfxBase;
    struct MenuHandlerData *mhd = AllocMem(sizeof(*mhd), MEMF_PUBLIC | MEMF_CLEAR);
    struct MsgPort *port = mhd ? CreateMsgPort() : NULL;
    /* These private descriptors live only on the menu task's stack.
     * They are never published as Intuition windows. */
    struct Window surfaces[3] = {0};

    if (!port && mhd)
        FreeMem(mhd, sizeof(*mhd));

    taskparams->MenuHandlerPort = port;
    taskparams->success = port != NULL;
    Signal(taskparams->Caller, taskparams->Signal);

    if (!port)
        return;

    mhd->surfaces = surfaces;
    D(bug("DefaultMenuHandler: initialization ok. Now waiting for messages from Intuition.\n"));

    for(;;)
    {
        struct MenuMessage *msg;

        WaitPort(port);
        while((msg = GetMenuMessage(port, IntuitionBase)))
        {
            switch(msg->code)
            {
            case MMCODE_START:
                mhd->win                = msg->win;
                mhd->scr                = mhd->win->WScreen;
                mhd->dri                = GetScreenDrawInfo(mhd->scr);
                mhd->menu               = msg->win->MenuStrip;
                mhd->activemenunum      = -1;
                mhd->activeitemnum      = -1;
                mhd->activesubitemnum   = -1;
                mhd->checkmark          = ((struct IntWindow *)mhd->win)->Checkmark;
                mhd->amigakey           = ((struct IntWindow *)mhd->win)->AmigaKey;
                mhd->submenuimage          = ((struct IntWindow *)mhd->win)->SubMenuImage;
                mhd->scrmousex          = mhd->scr->MouseX;
                mhd->scrmousey          = mhd->scr->MouseY;
                mhd->firstmenupick      = MENUNULL;
                mhd->keepmenuup         = TRUE;
                mhd->TrueColor          = GetBitMapAttr(mhd->scr->RastPort.BitMap, BMA_DEPTH) > 8 ? TRUE: FALSE;

                mhd->layerMenus = !mhd->TrueColor && !MENUS_UNDERMOUSE(IntuitionBase) &&
                    UseLayerMenus(mhd->scr) &&
                    OCLASS(GetPrivScreen(mhd->scr)->MenuDecorObj) == GetPrivIBase(IntuitionBase)->MenuDecorClass;
                mhd->activemenu = NULL;
                MakeMenuBarWin(mhd, IntuitionBase);
                if (mhd->activemenu)
                    MakeMenuWin(mhd, IntuitionBase);
                else
                    HandleMouseMove(mhd, IntuitionBase);
                mhd->active = TRUE;
                break;

            case MMCODE_EVENT:
                /* there might come additional messages from Intuition
                   even when we have already told it to make the menus
                   inactive, but since everything is async, this cannot
                   be avoided, so check if we are really active */

                if (mhd->active)
                {
                    switch(msg->ie.ie_Class)
                    {
                        case IECLASS_RAWMOUSE:
                            if (msg->ie.ie_Code == IECODE_NOBUTTON)
                            {
                                HandleMouseMove(mhd, IntuitionBase);
                            }
                            else
                            {
                                HandleMouseClick(&msg->ie, mhd, IntuitionBase);
                            }
                            break;
                    }

                } /* if (mhd->active) */
                break;

            } /* switch(msg->code) */

            ReplyMenuMessage(msg, IntuitionBase);

        } /* while((msg = (struct MenuMessage *)GetMsg(port))) */

    } /* for(;;) */

    /* should never reach here but just incase.. */
    if (port)
        DeleteMsgPort(port);
}

/**************************************************************************************************/

/*******************************
**  InitDefaultMenuHandler()  **
*******************************/
BOOL InitDefaultMenuHandler(struct IntuitionBase *IntuitionBase)
{
    struct MenuTaskParams params = {0};
    struct Task *task;
    BYTE signal = AllocSignal(-1);

    if (signal < 0)
        return FALSE;

    params.intuitionBase = IntuitionBase;
    params.Caller = FindTask(NULL);
    params.Signal = 1UL << signal;

    task = NewCreateTask(TASKTAG_NAME, "Intuition menu handler",
                 TASKTAG_PC  , DefaultMenuHandler,
                 TASKTAG_PRI , MENUTASK_PRIORITY,
#ifdef __mc68000
                 /*
                  * Menu rendering peaks well under 1 KB of stack on
                  * m68k; 4 KB keeps several times that in headroom
                  * without pinning 16 KB of chip RAM for the machine's
                  * whole lifetime.
                  */
                 TASKTAG_STACKSIZE, 4096,
#endif
                 TASKTAG_ARG1, &params,
                 TAG_DONE);

    if (task)
    {
        Wait(params.Signal);
        if (params.success)
            GetPrivIBase(IntuitionBase)->MenuHandlerPort = params.MenuHandlerPort;
    }

    FreeSignal(signal);
    return params.success;
}

/**************************************************************************************************/

BOOL EnsureDefaultMenuHandler(struct IntuitionBase *IntuitionBase)
{
    struct IntIntuitionBase *priv = GetPrivIBase(IntuitionBase);
    BOOL result = TRUE;

    ObtainSemaphore(priv->IBaseLock);
    if (!priv->MenuHandlerPort)
        result = InitDefaultMenuHandler(IntuitionBase);
    ReleaseSemaphore(priv->IBaseLock);

    return result;
}


/**************************************************************************************************/

static void HandleMouseMove(struct MenuHandlerData *mhd, struct IntuitionBase *IntuitionBase)
{
    struct Window *win;
    struct Menu     *menu;
    struct MenuItem *item;
    WORD             new_activemenunum = mhd->activemenunum;
    WORD             new_activeitemnum = mhd->activeitemnum;
    WORD             new_activesubitemnum = mhd->activesubitemnum;

    mhd->scrmousex = mhd->scr->MouseX;
    mhd->scrmousey = mhd->scr->MouseY;

    win = MenuWindowAt(mhd, IntuitionBase);
    if (win)
    {
        if (win == mhd->submenuwin)
        {
            /* Mouse over submenu box */
            item = FindSubItem(&new_activesubitemnum, mhd);

            if (new_activesubitemnum != mhd->activesubitemnum)
            {
                if (mhd->activesubitemnum != -1)
                {
                    HighlightItem(mhd->activesubitem, ITEM_SUBITEM, mhd, IntuitionBase);
                }

                mhd->activesubitemnum = new_activesubitemnum;
                mhd->activesubitem = item;

                if (item)
                {
                    HighlightItem(mhd->activesubitem, ITEM_SUBITEM, mhd, IntuitionBase);
                }
            }

        }
        else if (win == mhd->menuwin)
        {
            item = FindItem(&new_activeitemnum, mhd);

            if (new_activeitemnum != mhd->activeitemnum)
            {
                if (mhd->activeitemnum != -1)
                {
                    HighlightItem(mhd->activeitem, ITEM_ITEM, mhd, IntuitionBase);
                    KillSubMenuWin(mhd, IntuitionBase);
                }

                mhd->activeitemnum = new_activeitemnum;
                mhd->activeitem = item;

                if (item)
                {
                    HighlightItem(mhd->activeitem, ITEM_ITEM, mhd, IntuitionBase);

                    if (item->SubItem)
                    {
                        MakeSubMenuWin(mhd, IntuitionBase);
                    }
                }
            }
        } /* if (win && (win == mhd->menuwin)) */
        else if (win == mhd->menubarwin)
        {
            /* Mouse over menu box */

            menu = FindMenu(&new_activemenunum, mhd, IntuitionBase);

            if (new_activemenunum != mhd->activemenunum)
            {

                if (mhd->activemenunum != -1)
                {
                    /* Expose the entire title before inverting it. The
                     * classic popup overlaps the bar by one row. */
                    KillSubMenuWin(mhd, IntuitionBase);
                    KillMenuWin(mhd, IntuitionBase);
                    HighlightMenuTitle(mhd->activemenu, mhd, IntuitionBase);
                }

                mhd->activemenunum = new_activemenunum;
                mhd->activemenu = menu;

                if (menu)
                {
                    HighlightMenuTitle(mhd->activemenu, mhd, IntuitionBase);
                    MakeMenuWin(mhd, IntuitionBase);
                }
            }

            if ((mhd->activeitemnum != -1) && (!mhd->submenuwin))
            {
                HighlightItem(mhd->activeitem, ITEM_ITEM, mhd, IntuitionBase);
                mhd->activeitemnum = -1;
                mhd->activeitem = NULL;
            }

        } /* if (win && (win == mhd->menubarwin)) */
        else
        {
            win = NULL;
        }
    }

    if (!win)
    {
        /* mouse outside any menu window */

        if ((mhd->activeitemnum != -1) && (!mhd->submenuwin))
        {
            HighlightItem(mhd->activeitem, ITEM_ITEM, mhd, IntuitionBase);
            mhd->activeitemnum = -1;
            mhd->activeitem = NULL;
        }
        else if (mhd->activesubitemnum != -1)
        {
            HighlightItem(mhd->activesubitem, ITEM_SUBITEM, mhd, IntuitionBase);
            mhd->activesubitemnum = -1;
            mhd->activesubitem = NULL;
        }
    }

}

/**************************************************************************************************/

static void HandleSelection(struct MenuHandlerData *mhd, struct IntuitionBase *IntuitionBase)
{
    struct Window *win = MenuWindowAt(mhd, IntuitionBase);
    if (win)
    {
        struct MenuItem *item = NULL;

        if (win && (win == mhd->submenuwin) && (mhd->activesubitemnum != -1))
            item = mhd->activesubitem;
        else if (win && (win == mhd->menuwin) && (mhd->activeitemnum != -1))
            item = mhd->activeitem;

        if (item) {
        if (item->Flags & CHECKIT)
                HandleCheckItem(win, item, mhd, IntuitionBase);
    }

        AddToSelection(mhd, IntuitionBase);
    }
}

/**************************************************************************************************/

static void HandleMouseClick(struct InputEvent *ie, struct MenuHandlerData *mhd,
                             struct IntuitionBase *IntuitionBase)
{
    struct GfxBase *GfxBase = GetPrivIBase(IntuitionBase)->GfxBase;
    BOOL  die = FALSE;
    ULONG sticky = GetPrivIBase(IntuitionBase)->IControlPrefs.ic_Flags & ICF_STICKYMENUS; /* ic_Flags is ULONG */

    switch(ie->ie_Code)
    {
    case MENUUP:
        sticky = sticky && (DoubleClick(
            GetPrivIBase(IntuitionBase)->LastMenuDownSecs,
            GetPrivIBase(IntuitionBase)->LastMenuDownMicro,
            ie->ie_TimeStamp.tv_secs, ie->ie_TimeStamp.tv_micro)
            || mhd->keepmenuup);
        if (sticky)
            break;

    case SELECTDOWN:
        if (!sticky)
        {
        HandleSelection(mhd, IntuitionBase);

            if (ie->ie_Code == MENUUP)
            die = TRUE;
    }

        break;

    case SELECTUP:
        if (sticky)
        {
            HandleSelection(mhd, IntuitionBase);
            die = TRUE;
        }
        break;

    case MENUDOWN:
    if (sticky)
    {
        if (mhd->keepmenuup)
        mhd->keepmenuup = FALSE;
        else {
        HandleSelection(mhd, IntuitionBase);
        die = TRUE;
        }
        GetPrivIBase(IntuitionBase)->LastMenuDownSecs =
            ie->ie_TimeStamp.tv_secs;
        GetPrivIBase(IntuitionBase)->LastMenuDownMicro =
            ie->ie_TimeStamp.tv_micro;
    }
    break;
    } /* switch(ie->ie_Code) */

    if (die)
    {
        KillSubMenuWin(mhd, IntuitionBase);
        KillMenuWin(mhd, IntuitionBase);
        KillMenuBarWin(mhd, IntuitionBase);
        if (mhd->keyImage)
        {
            WaitBlit();
            FreeBitMap(mhd->keyImage);
            mhd->keyImage = NULL;
        }

        if (mhd->dri)
        {
            FreeScreenDrawInfo(mhd->scr, mhd->dri);
            mhd->dri = NULL;
        }
        MH2Int_MakeMenusInactive(mhd->win, mhd->firstmenupick, IntuitionBase);
        mhd->active = FALSE;
    }
}

/**************************************************************************************************/

static void HandleCheckItem(struct Window *win, struct MenuItem *item,
                            struct MenuHandlerData *mhd, struct IntuitionBase *IntuitionBase)
{
    /* Note: If you change something here, you probably must also change
             menus.c/CheckMenuItemWasClicked() which is used when the
      user uses the menu key shortcuts! */

    WORD itemtype = ((win == mhd->menuwin) ? ITEM_ITEM : ITEM_SUBITEM);

    BOOL re_render = FALSE;

    if (item->Flags & MENUTOGGLE)
    {
        item->Flags ^= CHECKED;
        re_render = TRUE;
    }
    else
    {
        if (!(item->Flags & CHECKED))
        {
            item->Flags |= CHECKED;
            re_render = TRUE;
        }
    }

    if (re_render)
    {
        BOOL toggle_hi = FALSE;

        if ((item->Flags & HIGHITEM) &&
                ((item->Flags & HIGHFLAGS) == HIGHCOMP)) toggle_hi = TRUE;

        if (toggle_hi) HighlightItem(item, itemtype, mhd, IntuitionBase);
        RenderCheckMark(item, itemtype, mhd, IntuitionBase);
        if (toggle_hi) HighlightItem(item, itemtype, mhd, IntuitionBase);

    }

    if (item->MutualExclude)
    {
        struct MenuItem *checkitem = (itemtype == ITEM_ITEM) ? mhd->activemenu->FirstItem :
                                                 mhd->activeitem->SubItem;
        BOOL        toggle_hi = FALSE;
        WORD        i;

        if ((item->Flags & HIGHITEM) &&
                ((item->Flags & HIGHFLAGS) == HIGHBOX)) toggle_hi = TRUE;

        if (toggle_hi) HighlightItem(item, itemtype, mhd, IntuitionBase);

        for(i = 0; (i < 32) && checkitem; i++, checkitem = checkitem->NextItem)
{
            if ((item->MutualExclude & (1L << i)) &&
                    ((checkitem->Flags & (CHECKED | CHECKIT)) == (CHECKIT | CHECKED)))
            {
                checkitem->Flags &= ~CHECKED;
                RenderCheckMark(checkitem, itemtype, mhd, IntuitionBase);
            }
        }

        if (toggle_hi) HighlightItem(item, itemtype, mhd, IntuitionBase);

    } /* if (item->MutualExclude) */
}

/**************************************************************************************************/

static inline BOOL CustomDrawBackground(struct RastPort *rp, struct Window *win,
        LONG itemleft, LONG itemtop, LONG itemwidth, LONG itemheight, UWORD flags,
        struct MenuHandlerData *mhd, struct IntuitionBase *IntuitionBase)
{
    struct mdpDrawBackground  msg;

    if (mhd->layerMenus) return FALSE;
    msg.MethodID = MDM_DRAWBACKGROUND;
    msg.mdp_RPort = rp;
    msg.mdp_TrueColor = mhd->TrueColor;
    msg.mdp_X = 0;
    msg.mdp_Y = 0;
    msg.mdp_Width = win->Width - 1;
    msg.mdp_Height = win->Height - 1;
    msg.mdp_ItemLeft = itemleft;
    msg.mdp_ItemTop = itemtop;
    msg.mdp_ItemWidth = itemwidth;
    msg.mdp_ItemHeight = itemheight;
    msg.mdp_Flags = flags;

    msg.mdp_MenuDecorFlags = (MENUS_UNDERMOUSE(IntuitionBase)) ? MDP_MDF_MENUS_UNDERMOUSE : 0;
    if (win == mhd->submenuwin) { msg.mdp_UserBuffer = mhd->SubDecorUserBuffer; msg.mdp_MenuDecorFlags |= MDP_MDF_SUBITEM; }
    else if (win == mhd->menuwin) { msg.mdp_UserBuffer = mhd->DecorUserBuffer; msg.mdp_MenuDecorFlags |= MDP_MDF_ITEM; }
    else { msg.mdp_UserBuffer = mhd->BarDecorUserBuffer; msg.mdp_MenuDecorFlags |= MDP_MDF_MENU; }

    return DoMethodA(((struct IntScreen *)(mhd->scr))->MenuDecorObj, (Msg)&msg);
}

/**************************************************************************************************/

static void HighlightMenuTitle(struct Menu *menu, struct MenuHandlerData *mhd, struct IntuitionBase *IntuitionBase)
{
    struct GfxBase *GfxBase = GetPrivIBase(IntuitionBase)->GfxBase;

    if ((menu->Flags & MENUENABLED) && mhd->menubarwin)
    {
        struct RastPort *rp = mhd->menubarwin->RPort;
        WORD x1, x2, y1, y2;
        
        if (MENUS_UNDERMOUSE(IntuitionBase))
        {
            WORD i;
            struct Menu *m = mhd->menu;
        
            x1 = mhd->innerleft;

            x2 = x1 + mhd->menubaritemwidth - 1;
            
            for(i = 0; m != menu; m = m->NextMenu) i++;
    
            y1 = mhd->innertop + i * mhd->menubaritemheight;
            y2 = y1 + mhd->menubaritemheight - 1;

        }
        else
        {
            x1 = menu->LeftEdge + mhd->scr->BarHBorder - mhd->scr->MenuHBorder;
            if (x1 < 0) x1 = 0;
            y1 = 0;
            x2 = x1 + menu->Width - 1;
            y2 = mhd->scr->BarHeight - 1;
        }

        menu->Flags ^= HIGHITEM;
        if (CustomDrawBackground(rp, mhd->win, x1, y1, x2 - x1 + 1, y2 - y1 + 1, menu->Flags, mhd, IntuitionBase))
        {
            RenderMenuTitle(menu, mhd, IntuitionBase);
            return;
        }

        if (MENUS_AMIGALOOK(IntuitionBase))
        {
            SetDrMd(rp, COMPLEMENT);
            RectFill(rp, x1, y1, x2, y2);
        }
        else
        {
            if (!MENUS_UNDERMOUSE(IntuitionBase))
                y1++;

            SetDrMd(rp, JAM1);
            SetAPen(rp, mhd->dri->dri_Pens[(menu->Flags & HIGHITEM) ? FILLPEN : BACKGROUNDPEN]);
            RectFill(rp, x1, y1, x2, y2);
            RenderMenuTitle(menu, mhd, IntuitionBase);
    
            if ((menu->Flags & HIGHITEM))
            {
                if (MENUS_UNDERMOUSE(IntuitionBase))
                {
                    RenderFrame(rp, x1, y1, x2, y2, IDS_SELECTED, mhd, IntuitionBase);
                }
                else
                {
                    SetAPen(rp, mhd->dri->dri_Pens[SHINEPEN]);
                    RectFill(rp, x1, y1, x1, y2);
                    SetAPen(rp, mhd->dri->dri_Pens[SHADOWPEN]);
                    RectFill(rp, x2, y1, x2, y2);
                }
            }
        }
    }
}

/**************************************************************************************************/

static struct Menu *FindMenu(WORD *var, struct MenuHandlerData *mhd, struct IntuitionBase *IntuitionBase)
{
    struct Menu *menu = NULL;
    WORD mouse_x, mouse_y, i;

    if(mhd->menubarwin)
    {
        mouse_x = mhd->scrmousex - mhd->menubarwin->LeftEdge;
        mouse_y = mhd->scrmousey - mhd->menubarwin->TopEdge;

        if (MENUS_UNDERMOUSE(IntuitionBase))
        {
            menu = NULL;
    
            mouse_x -= mhd->innerleft;
            mouse_y -= mhd->innertop;
    
            if ((mouse_x >= 0) && (mouse_x < mhd->menubaritemwidth) && (mouse_y >= 0))
            {
                i = mouse_y / mhd->menubaritemheight;
    
                if ((i >= 0) && (i < mhd->nummenubaritems))
                {
                    WORD i2 = i;
    
                    menu = mhd->menu;
                    while(i && menu)
                    {
                        i--;
                        menu = menu->NextMenu;
                    }
    
                    if (menu && (i == 0))
                    {
                        *var = i2;
                    }
                }
            }
        }
        else
        {
            for(menu = mhd->menu, i = 0; menu; menu = menu->NextMenu, i++)
            {
                if ((mouse_x >= menu->LeftEdge) &&
                        (mouse_x < menu->LeftEdge + menu->Width) &&
                        (mouse_y >= 0) &&
                        (mouse_y <= mhd->scr->BarHeight))
                {
                    *var = i;
                    break;
                }
            }
        }
    }
    return menu;
}

/**************************************************************************************************/

static struct MenuItem *FindItem(WORD *var, struct MenuHandlerData *mhd)
{
    struct MenuItem *item = NULL;
    WORD             mouse_x, mouse_y, i;

    if (mhd->menuwin)
    {
        mouse_x = mhd->scrmousex - mhd->menuwin->LeftEdge
            + mhd->activemenu->JazzX - mhd->menuinnerleft;
        mouse_y = mhd->scrmousey - mhd->menuwin->TopEdge
            + mhd->activemenu->JazzY - mhd->menuinnertop;

        for(item = mhd->activemenu->FirstItem, i = 0; item; item = item->NextItem, i++)
        {
            if ((mouse_x >= item->LeftEdge) &&
                    (mouse_x < item->LeftEdge + item->Width) &&
                    (mouse_y >= item->TopEdge) &&
                    (mouse_y < item->TopEdge + item->Height))
            {
                *var = i;
                break;
            }
        }
    } /* if (mhd->menuwin) */

    if ((item == NULL) && !mhd->submenuwin) *var = -1;

    return item;
}

/**************************************************************************************************/

static struct MenuItem *FindSubItem(WORD *var, struct MenuHandlerData *mhd)
{
    struct MenuItem *item = NULL;
    WORD             mouse_x, mouse_y, i;

    if (mhd->submenuwin)
    {
        mouse_x = mhd->scrmousex - mhd->submenuwin->LeftEdge + mhd->submenubox.MinX - mhd->menuinnerleft;
        mouse_y = mhd->scrmousey - mhd->submenuwin->TopEdge  + mhd->submenubox.MinY - mhd->menuinnertop;

        *var = -1;

        for(item = mhd->activeitem->SubItem, i = 0; item; item = item->NextItem, i++)
        {
            if ((mouse_x >= item->LeftEdge) &&
                    (mouse_x < item->LeftEdge + item->Width) &&
                    (mouse_y >= item->TopEdge) &&
                    (mouse_y < item->TopEdge + item->Height))
            {
                *var = i;
                break;
            }
        }

    } /* if (mhd->menuwin) */

    return item;
}

/**************************************************************************************************/


/* Tags common to the menu bar, menu and sub-menu windows */
static const struct TagItem menuwin_tags[] =
{
    {WA_Left        , 0                       },
    {WA_Top         , 0                       },
    {WA_Width       , 0                       },
    {WA_Height      , 0                       },
    {WA_AutoAdjust  , TRUE                    },
    {WA_Borderless  , TRUE                    },
    {WA_CustomScreen, 0                       },
    {WA_BackFill    , (IPTR)LAYERS_NOBACKFILL},
    {TAG_DONE       , 0                       }
};

/* Fill in the tag list for one of the menu windows */
static void InitMenuWinTags(struct TagItem *tags, LONG x, LONG y, LONG w, LONG h, struct MenuHandlerData *mhd)
{
    memcpy(tags, menuwin_tags, sizeof(menuwin_tags));
    tags[0].ti_Data = x;
    tags[1].ti_Data = y;
    tags[2].ti_Data = w;
    tags[3].ti_Data = h;
    tags[6].ti_Data = (IPTR)mhd->scr;
}

/*
 * Allocate the menu decorator's user buffer for a menu window that is about
 * to be opened with win_tags and tell the decorator about it. flag is the
 * MDP_MDF_ value naming the kind of window. Fails if there is no memory for
 * the buffer.
 */
static BOOL InitMenuDecor(struct MenuHandlerData *mhd, IPTR *buffer, struct TagItem *win_tags, ULONG flag,
                          struct IntuitionBase *IntuitionBase)
{
    IPTR userbuffersize;
    struct mdpInitMenu  msg;

    if (mhd->layerMenus) return TRUE;
    GetAttr(MDA_UserBuffer, ((struct IntScreen *)(mhd->scr))->MenuDecorObj, &userbuffersize);

    if (userbuffersize)
    {
        mhd->DecorUserBufferSize = userbuffersize;
        *buffer = (IPTR) AllocMem(userbuffersize, MEMF_ANY | MEMF_CLEAR);
        if (0 == *buffer) return FALSE;
    }

    msg.MethodID = MDM_INITMENU;
    msg.mdp_TrueColor = mhd->TrueColor;
    msg.mdp_RPort = &mhd->scr->RastPort;
    msg.mdp_Left = win_tags[0].ti_Data;
    msg.mdp_Top = win_tags[1].ti_Data;
    msg.mdp_Width = win_tags[2].ti_Data;
    msg.mdp_Height = win_tags[3].ti_Data;
    msg.mdp_UserBuffer = *buffer;
    msg.mdp_ScreenUserBuffer = ((struct IntScreen *) mhd->scr)->DecorUserBuffer;
    msg.mdp_MenuDecorFlags = (MENUS_UNDERMOUSE(IntuitionBase)) ? MDP_MDF_MENUS_UNDERMOUSE : 0;
    msg.mdp_MenuDecorFlags |= flag;
    msg.mdp_Screen = mhd->scr;

    DoMethodA(((struct IntScreen *)(mhd->scr))->MenuDecorObj, (Msg)&msg);
    return TRUE;
}

/* Tell the menu decorator that a menu window is gone and free its user buffer */
static void ExitMenuDecor(struct MenuHandlerData *mhd, IPTR *buffer, struct IntuitionBase *IntuitionBase)
{
    struct mdpExitMenu  msg;

    if (mhd->layerMenus) return;
    msg.MethodID       = MDM_EXITMENU;
    msg.mdp_TrueColor  = mhd->TrueColor;
    msg.mdp_UserBuffer = *buffer;
    DoMethodA(((struct IntScreen *)(mhd->scr))->MenuDecorObj, (Msg)&msg);

    if (*buffer)
    {
        FreeMem((void *)*buffer, mhd->DecorUserBufferSize);
    }
    *buffer = 0;
}

/* A popup only needs a clipped RastPort and geometry. Keep a private
 * descriptor for the renderers, without opening or activating a window. */
static struct Window *OpenMenuSurface(struct TagItem *tags, struct Window *win,
    struct MenuHandlerData *mhd, struct IntuitionBase *IntuitionBase)
{
    struct LayersBase *LayersBase = GetPrivIBase(IntuitionBase)->LayersBase;
    struct Screen *scr = mhd->scr;
    LONG x = tags[0].ti_Data, y = tags[1].ti_Data;
    LONG width = tags[2].ti_Data, height = tags[3].ti_Data;

    if (!mhd->layerMenus)
        return OpenWindowTagList(NULL, tags);
    if (x < 0 || y < 0 || x >= scr->Width || y >= scr->Height ||
        width <= 0 || height <= 0)
        return NULL;
    width = min(width, scr->Width - x);
    height = min(height, scr->Height - y);

    win->LeftEdge = x;
    win->TopEdge = y;
    win->Width = width;
    win->Height = height;
    win->WScreen = scr;
    win->WLayer = CreateUpfrontLayerTags(&scr->LayerInfo, scr->RastPort.BitMap,
        x, y, x + width - 1, y + height - 1, LAYERSMART,
        LA_BackfillHook, LAYERS_NOBACKFILL, LA_BackupSimple, TRUE, TAG_DONE);
    if (!win->WLayer)
        return NULL;
    win->RPort = win->WLayer->rp;
    return win;
}

/* Paint the background and entries together, then publish the finished
 * image. Under memory pressure the layer itself is a valid drawing target. */
static void PaintMenuSurface(struct Window *win, struct MenuHandlerData *mhd,
    void (*render)(struct MenuHandlerData *, struct IntuitionBase *),
    struct IntuitionBase *IntuitionBase)
{
    struct GfxBase *GfxBase = GetPrivIBase(IntuitionBase)->GfxBase;
    struct RastPort *target = win->RPort;
    struct RastPort rp;

    if (mhd->layerMenus)
    {
        /* One short-lived raster for all planes, with the original
         * separate-plane allocation as a low-memory fallback. */
        struct BitMap bitmap = {0};
        UWORD depth = GetBitMapAttr(target->BitMap, BMA_DEPTH);
        ULONG width = (win->Width + 15) & ~15UL;
        ULONG rows = win->Height * depth;
        PLANEPTR data = NULL;

        InitRastPort(&rp);
        if (depth && depth <= 8 && rows <= 65535)
            data = AllocRaster(width, rows);
        if (data)
        {
            ULONG stride = (width >> 3) * win->Height;
            UWORD i;
            InitBitMap(&bitmap, depth, width, win->Height);
            /* The default decorator paints the complete opaque surface.
             * The final blit excludes any word-alignment padding. */
            for (i = 0; i < depth; ++i)
                bitmap.Planes[i] = data + stride * i;
            rp.BitMap = &bitmap;
        }
        else
            rp.BitMap = AllocBitMap(win->Width, win->Height, depth, BMF_CLEAR, NULL);
        if (rp.BitMap)
        {
            win->RPort = &rp;
            render(mhd, IntuitionBase);
            win->RPort = target;
            SetFont(target, mhd->dri->dri_Font);
            BltBitMapRastPort(rp.BitMap, 0, 0, target, 0, 0,
                              win->Width, win->Height, 0xc0);
            WaitBlit();
            if (data)
                FreeRaster(data, width, rows);
            else
                FreeBitMap(rp.BitMap);
            return;
        }
    }
    render(mhd, IntuitionBase);
}

static void CloseMenuSurface(struct Window *win, struct MenuHandlerData *mhd,
    struct IntuitionBase *IntuitionBase)
{
    struct LayersBase *LayersBase = GetPrivIBase(IntuitionBase)->LayersBase;
    if (!mhd->layerMenus)
    {
        CloseWindow(win);
        return;
    }
    DeleteLayer(0, win->WLayer);
    CheckLayers(mhd->scr, IntuitionBase);
}

static void MakeMenuBarWin(struct MenuHandlerData *mhd, struct IntuitionBase *IntuitionBase)
{
    struct GfxBase *GfxBase = GetPrivIBase(IntuitionBase)->GfxBase;
    struct TagItem win_tags[9];
    struct Menu *menu;

    InitMenuWinTags(win_tags, 0, 0, mhd->scr->Width, mhd->scr->BarHeight + 1, mhd);

    mhd->menubarwin = NULL;
    /* No entry to draw ? */
    if(mhd->menu == NULL) return;

    if (MENUS_UNDERMOUSE(IntuitionBase))
    {
        struct RastPort *temprp;
        WORD w, maxw = 0;
    
        if (!(temprp = CloneRastPort(&mhd->scr->RastPort))) return;
    
        mhd->nummenubaritems = 0;
        for(menu = mhd->menu; menu; menu = menu->NextMenu)
        {
            w = TextLength(temprp, menu->MenuName, strlen(menu->MenuName));
            if (w > maxw) maxw = w;
            mhd->nummenubaritems++;
        }
    
        mhd->menubaritemwidth  = maxw + mhd->submenuimage->Width +
                                 TEXT_AMIGAKEY_SPACING +
                                 ITEXT_EXTRA_LEFT +
                                 ITEXT_EXTRA_RIGHT;
    
        if (temprp->TxHeight > mhd->submenuimage->Height)
        {
            mhd->menubaritemheight = temprp->TxHeight;
        }
        else
        {
            mhd->menubaritemheight = mhd->submenuimage->Height;
        }

        mhd->menubaritemheight += (ITEXT_EXTRA_TOP + ITEXT_EXTRA_BOTTOM);

        struct mdpGetMenuSpaces  msg;

        msg.MethodID        = MDM_GETMENUSPACES;
        msg.mdp_TrueColor  = mhd->TrueColor;
        msg.mdp_InnerLeft  = mhd->scr->MenuHBorder;
        msg.mdp_InnerTop   = mhd->scr->MenuVBorder;
        msg.mdp_InnerRight = mhd->scr->MenuHBorder;
        msg.mdp_InnerBottom   = mhd->scr->MenuVBorder;
        msg.mdp_ItemInnerLeft = 0;
        msg.mdp_ItemInnerTop = 0;
        msg.mdp_ItemInnerRight = 0;
        msg.mdp_ItemInnerBottom = 0;
        msg.mdp_MinWidth = 0;
        msg.mdp_MinHeight = 0;
        DoMethodA(((struct IntScreen *)(mhd->scr))->MenuDecorObj, (Msg)&msg);
        mhd->innerleft = msg.mdp_InnerLeft;
        mhd->innerright = msg.mdp_InnerRight;
        mhd->innertop = msg.mdp_InnerTop;
        mhd->innerbottom = msg.mdp_InnerBottom;
        mhd->iteminnerleft = msg.mdp_ItemInnerLeft;
        mhd->iteminnerright = msg.mdp_ItemInnerRight;
        mhd->iteminnertop = msg.mdp_ItemInnerTop;
        mhd->iteminnerbottom = msg.mdp_ItemInnerBottom;
        mhd->menubaritemwidth += (mhd->iteminnerleft + mhd->iteminnerright);
        mhd->menubaritemheight += (mhd->iteminnertop + mhd->iteminnerbottom);
 
        win_tags[2].ti_Data = mhd->menubaritemwidth + mhd->innerleft + mhd->innerright;
        win_tags[3].ti_Data = mhd->menubaritemheight * mhd->nummenubaritems + mhd->innertop + mhd->innerbottom;

        if (win_tags[2].ti_Data < msg.mdp_MinWidth)
        {
            mhd->menubaritemwidth += (msg.mdp_MinWidth - win_tags[2].ti_Data);
            win_tags[2].ti_Data = msg.mdp_MinWidth;
        }

        if (win_tags[3].ti_Data < msg.mdp_MinHeight)
        {
            win_tags[3].ti_Data = msg.mdp_MinHeight;
        }

        WORD PosX = mhd->scr->MouseX - win_tags[2].ti_Data / 2;
        win_tags[1].ti_Data = mhd->scr->MouseY;

        if ((PosX + win_tags[2].ti_Data) > mhd->scr->Width) PosX = mhd->scr->Width - win_tags[2].ti_Data;
        if ((win_tags[1].ti_Data + win_tags[3].ti_Data) > mhd->scr->Height) win_tags[1].ti_Data = mhd->scr->Height - win_tags[3].ti_Data;
        if (PosX < 0) PosX = 0;
        if (win_tags[1].ti_Data > 32000) win_tags[1].ti_Data = 0;

        win_tags[0].ti_Data = PosX;

        FreeRastPort(temprp);
    }

    if (!InitMenuDecor(mhd, &mhd->BarDecorUserBuffer, win_tags, MDP_MDF_MENU, IntuitionBase)) return;

    
    D(bug("MakeMenuBarWin: mhd 0x%lx\n", mhd));

    mhd->menubarwin = OpenMenuSurface(win_tags, &mhd->surfaces[0], mhd, IntuitionBase);
    if (!mhd->menubarwin)
    {
        ExitMenuDecor(mhd, &mhd->BarDecorUserBuffer, IntuitionBase);
        return;
    }

    for(menu = mhd->menu; menu; menu = menu->NextMenu)
    {
        menu->Flags &= ~HIGHITEM;
    }

    /* Paint the initial highlight into the same offscreen image as the
     * bar. Avoid publishing an unselected title and inverting it later. */
    if (mhd->layerMenus && MENUS_AMIGALOOK(IntuitionBase))
    {
        mhd->scrmousex = mhd->scr->MouseX;
        mhd->scrmousey = mhd->scr->MouseY;
        if (MenuWindowAt(mhd, IntuitionBase) == mhd->menubarwin)
            mhd->activemenu = FindMenu(&mhd->activemenunum, mhd, IntuitionBase);
    }
    PaintMenuSurface(mhd->menubarwin, mhd, RenderMenuBar, IntuitionBase);
}

/**************************************************************************************************/

static void KillMenuBarWin(struct MenuHandlerData *mhd, struct IntuitionBase *IntuitionBase)
{
    if (mhd->menubarwin)
    {

        CloseMenuSurface(mhd->menubarwin, mhd, IntuitionBase);
        mhd->menubarwin = NULL;

        ExitMenuDecor(mhd, &mhd->BarDecorUserBuffer, IntuitionBase);
    }

}

/**************************************************************************************************/

static void RenderMenuBar(struct MenuHandlerData *mhd, struct IntuitionBase *IntuitionBase)
{
    struct GfxBase *GfxBase = GetPrivIBase(IntuitionBase)->GfxBase;
    if (mhd->menubarwin)
    {
        struct Menu *menu = mhd->menu;
        struct Window *win = mhd->menubarwin;
        struct RastPort *rp = win->RPort;

        SetFont(rp, mhd->dri->dri_Font);

        /* Bar renders using different pens in Amiga mode than rest of menu */
        if (MENUS_UNDERMOUSE(IntuitionBase))
        {
            RenderMenuBG(win, mhd, IntuitionBase);
        }
        else
        {
            if ((!mhd->layerMenus || !DrawMenuBackground(win, mhd->dri, TRUE, IntuitionBase)) &&
                !CustomDrawBackground(rp, win, 0, 0, win->Width - 1, win->Height - 1, 0, mhd, IntuitionBase))
            {
                if (MENUS_AMIGALOOK(IntuitionBase))
                {
                    SetABPenDrMd(rp, mhd->dri->dri_Pens[BARBLOCKPEN], 0, JAM1);
                }
                else
                {
                    SetABPenDrMd(rp, mhd->dri->dri_Pens[BACKGROUNDPEN], 0, JAM1);
                }
    
                RectFill(rp, 0, 0, win->Width - 1, win->Height - 2);

                SetAPen(rp, mhd->dri->dri_Pens[BARTRIMPEN]);
                RectFill(rp, 0, win->Height - 1, win->Width - 1, win->Height - 1);

                if (!MENUS_AMIGALOOK(IntuitionBase))
                {
                    SetAPen(rp, mhd->dri->dri_Pens[SHINEPEN]);
                    RectFill(rp, 0, 0, 0, win->Height - 2);
                    RectFill(rp, 1, 0, win->Width - 1, 0);
                    SetAPen(rp, mhd->dri->dri_Pens[SHADOWPEN]);
                    RectFill(rp, win->Width - 1, 1, win->Width - 1, win->Height - 2);
                }
            }
        }
        
        for(; menu; menu = menu->NextMenu)
        {
            RenderMenuTitle(menu, mhd, IntuitionBase);
        }
        if (mhd->activemenu)
            HighlightMenuTitle(mhd->activemenu, mhd, IntuitionBase);
    }
}

/**************************************************************************************************/

static void RenderMenuTitle(struct Menu *menu, struct MenuHandlerData *mhd,
                            struct IntuitionBase *IntuitionBase)
{
    struct GfxBase *GfxBase = GetPrivIBase(IntuitionBase)->GfxBase;
    struct RastPort *rp;
    WORD len = 0;
    WORD x, y;

    if (menu->MenuName)
        len = strlen(menu->MenuName);
    else
    {
        bug("Intuition: MenuEntry with missing string @ 0x%p\n", menu);
    }

    if(mhd->menubarwin)
    {
        rp = mhd->menubarwin->RPort;
        SetDrMd(rp, JAM1);

        if (MENUS_UNDERMOUSE(IntuitionBase))
        {
            struct Menu *m;
            WORD         yoff;

            yoff = 0;
            for(m = mhd->menu; m && (m != menu);m = m ->NextMenu)
            {
                yoff++;
            }

            x = mhd->innerleft + ITEXT_EXTRA_LEFT;
            y = mhd->innertop + ITEXT_EXTRA_TOP + yoff * mhd->menubaritemheight;
        }
        else
        {
            /* A classic pull-down starts MenuVBorder rows above the first
             * item. Reserve its overlap for every title so highlighting
             * cannot move or clip a descender. The 3D bar has a top bevel. */
            BOOL classic = MENUS_AMIGALOOK(IntuitionBase);
            WORD top = classic ? 0 : 1;
            WORD height = mhd->scr->BarHeight - top;

            if (classic && mhd->scr->MenuVBorder > 1)
                height -= mhd->scr->MenuVBorder - 1;
            x = mhd->scr->BarHBorder + menu->LeftEdge;
            y = top + max(0, (height - rp->TxHeight) / 2);
        }

        if (menu->MenuName)
        {
            if (MENUS_AMIGALOOK(IntuitionBase))
            {
                SetAPen(rp, mhd->dri->dri_Pens[BARDETAILPEN]);
            }
            else
            {
                SetAPen(rp, mhd->dri->dri_Pens[(menu->Flags & HIGHITEM) ? FILLTEXTPEN : TEXTPEN]);
            }

            if (!DrawMenuText(rp, menu->MenuName, len, x, y, rp->FgPen, IntuitionBase))
            {
                Move(rp, x, y + rp->TxBaseline);
                Text(rp, menu->MenuName, len);
            }
        }

        if (MENUS_UNDERMOUSE(IntuitionBase))
        {
            if (menu->FirstItem)
            {
                WORD x2 = mhd->scr->MenuHBorder + mhd->menubaritemwidth - ITEXT_EXTRA_RIGHT - mhd->submenuimage->Width;

            DrawImageState(rp, mhd->submenuimage, x2, y + ((mhd->menubaritemheight - mhd->submenuimage->Height) >> 1), IDS_NORMAL, mhd->dri);
            }
        }

        if (!(menu->Flags & MENUENABLED))
        {
            WORD y2 = y + rp->TxHeight - 1;
            WORD x2;

            if (MENUS_UNDERMOUSE(IntuitionBase))
            {
                x2 = mhd->scr->MenuHBorder + mhd->menubaritemwidth - 1;
            }
            else if (menu->MenuName)
            {
                x2 = x + TextLength(rp, menu->MenuName, len) - 1;
            } else {
                x2 = x + TextLength(rp, " ", 1) - 1;
            }

            RenderDisabledPattern(rp, x, y, x2, y2, mhd, IntuitionBase);
        }
    }
}

/**************************************************************************************************/

static void MakeMenuWin(struct MenuHandlerData *mhd, struct IntuitionBase *IntuitionBase)
{
    struct MenuItem *item;

    WORD width  = mhd->activemenu->BeatX - mhd->activemenu->JazzX + 1;
    WORD height = mhd->activemenu->BeatY - mhd->activemenu->JazzY + 1;
    WORD xpos,ypos;

    struct mdpGetMenuSpaces  msg;

    msg.MethodID = MDM_GETMENUSPACES;
    msg.mdp_TrueColor = mhd->TrueColor;
    msg.mdp_InnerLeft  = 0;
    msg.mdp_InnerTop   = 0;
    msg.mdp_InnerRight = 0;
    msg.mdp_InnerBottom   = 0;
    msg.mdp_ItemInnerLeft = 0;
    msg.mdp_ItemInnerTop = 0;
    msg.mdp_ItemInnerRight = 0;
    msg.mdp_ItemInnerBottom = 0;
    DoMethodA(((struct IntScreen *)(mhd->scr))->MenuDecorObj, (Msg)&msg);
    mhd->menuinnerleft = msg.mdp_InnerLeft;
    mhd->menuinnerright = msg.mdp_InnerRight;
    mhd->menuinnertop = msg.mdp_InnerTop;
    mhd->menuinnerbottom = msg.mdp_InnerBottom;

    width += (mhd->menuinnerleft + mhd->menuinnerright);
    height += (mhd->menuinnertop + mhd->menuinnerbottom);

    if (MENUS_UNDERMOUSE(IntuitionBase))
    {
        xpos = mhd->menubarwin->LeftEdge + mhd->menubarwin->Width - 16;
        ypos = mhd->menubarwin->TopEdge;
    }
    else
    {
        xpos = mhd->activemenu->LeftEdge + mhd->scr->BarHBorder + mhd->activemenu->JazzX;
    
        if (MENUS_AMIGALOOK(IntuitionBase))
        {
            ypos = mhd->scr->BarHeight + 1 + mhd->activemenu->JazzY;
        }
        else
        {
            ypos = mhd->scr->BarHeight + 1;
        }
    }

    {
        struct TagItem win_tags[9];

        InitMenuWinTags(win_tags, xpos, ypos, width, height, mhd);

        if (MENUS_UNDERMOUSE(IntuitionBase))
        {
            win_tags[1].ti_Data += (mhd->menubaritemheight * mhd->activemenunum + mhd->scr->MenuVBorder) -
                                   height / 2;
            if (xpos + width > mhd->scr->Width)
            {
                win_tags[0].ti_Data = mhd->menubarwin->LeftEdge - width + 16;
            }
        }

     if ((win_tags[0].ti_Data + win_tags[2].ti_Data) > mhd->scr->Width) win_tags[0].ti_Data = mhd->scr->Width - win_tags[2].ti_Data;
     if ((win_tags[1].ti_Data + win_tags[3].ti_Data) > mhd->scr->Height) win_tags[1].ti_Data = mhd->scr->Height - win_tags[3].ti_Data;
        if (((LONG) win_tags[0].ti_Data) < 0) win_tags[0].ti_Data = 0;
        if (((LONG) win_tags[1].ti_Data) < 0) win_tags[1].ti_Data = 0;

        if ((item = mhd->activemenu->FirstItem))
        {

            while(item)
            {
                item->Flags &= ~HIGHITEM;
                item = item->NextItem;
            }

            if (!InitMenuDecor(mhd, &mhd->DecorUserBuffer, win_tags, MDP_MDF_ITEM, IntuitionBase)) return;

            mhd->menuwin = OpenMenuSurface(win_tags, &mhd->surfaces[1], mhd, IntuitionBase);
            if (!mhd->menuwin)
            {
                ExitMenuDecor(mhd, &mhd->DecorUserBuffer, IntuitionBase);
                return;
            }

            mhd->maxcommkeywidth_menu = CalcMaxCommKeyWidth(mhd->menuwin, mhd, IntuitionBase);

            PaintMenuSurface(mhd->menuwin, mhd, RenderMenu, IntuitionBase);

            mhd->activemenu->Flags |= MIDRAWN;
        }
    }
}

/**************************************************************************************************/

static void KillMenuWin(struct MenuHandlerData *mhd, struct IntuitionBase *IntuitionBase)
{
    if (mhd->menuwin)
    {
        struct MenuItem *item;

        CloseMenuSurface(mhd->menuwin, mhd, IntuitionBase);
        mhd->menuwin = NULL;

        if (!mhd->layerMenus)
            TimeDelay(UNIT_VBLANK,0,20000);

        for(item = mhd->activemenu->FirstItem; item; item = item->NextItem)
        {
            item->Flags &= ~ISDRAWN;
        }
        ExitMenuDecor(mhd, &mhd->DecorUserBuffer, IntuitionBase);

        mhd->activemenu->Flags &= ~MIDRAWN;

        mhd->activeitemnum = -1;
        mhd->activeitem = NULL;
    }
}

/**************************************************************************************************/

static void RenderMenu(struct MenuHandlerData *mhd, struct IntuitionBase *IntuitionBase)
{
    struct GfxBase *GfxBase = GetPrivIBase(IntuitionBase)->GfxBase;

    if (mhd->menuwin)
    {
        struct MenuItem *item;

        RenderMenuBG(mhd->menuwin, mhd, IntuitionBase);

        SetFont(mhd->menuwin->RPort, mhd->dri->dri_Font);

        for(item = mhd->activemenu->FirstItem; item; item = item->NextItem)
        {
            RenderItem(item, ITEM_ITEM, (struct Rectangle *)(&mhd->activemenu->JazzX), mhd, IntuitionBase);
        }

    } /* if (mhd->menuwin) */
}

/**************************************************************************************************/

static void MakeSubMenuWin(struct MenuHandlerData *mhd, struct IntuitionBase *IntuitionBase)
{
    struct MenuItem *item = mhd->activeitem->SubItem;

    struct TagItem  win_tags[9];

    InitMenuWinTags(win_tags, 0, 0, 0, 0, mhd);

    if(mhd->menubarwin)
    {
        GetMenuBox(mhd->menubarwin, item, &mhd->submenubox.MinX,
                   &mhd->submenubox.MinY,
                   &mhd->submenubox.MaxX,
                   &mhd->submenubox.MaxY);

        {
            struct mdpGetMenuSpaces  msg;

            msg.MethodID       = MDM_GETMENUSPACES;
            msg.mdp_TrueColor  = mhd->TrueColor;
            msg.mdp_InnerLeft  = 0;
            msg.mdp_InnerTop   = 0;
            msg.mdp_InnerRight = 0;
            msg.mdp_InnerBottom   = 0;

            DoMethodA(((struct IntScreen *)(mhd->scr))->MenuDecorObj, (Msg)&msg);
            mhd->menuinnerleft = msg.mdp_InnerLeft;
            mhd->menuinnerright = msg.mdp_InnerRight;
            mhd->menuinnertop = msg.mdp_InnerTop;
            mhd->menuinnerbottom = msg.mdp_InnerBottom;
        }

        win_tags[0].ti_Data = mhd->menuwin->LeftEdge +
                              mhd->activeitem->LeftEdge - mhd->activemenu->JazzX +
                              mhd->submenubox.MinX;

        win_tags[1].ti_Data = mhd->menuwin->TopEdge +
                              mhd->activeitem->TopEdge - mhd->activemenu->JazzY +
                              mhd->submenubox.MinY;

        win_tags[2].ti_Data = mhd->submenubox.MaxX - mhd->submenubox.MinX + 1 + mhd->menuinnerleft + mhd->menuinnerright;
        win_tags[3].ti_Data = mhd->submenubox.MaxY - mhd->submenubox.MinY + 1 + mhd->menuinnertop + mhd->menuinnerbottom;

        if ((win_tags[0].ti_Data + win_tags[2].ti_Data) > mhd->scr->Width) win_tags[0].ti_Data = mhd->scr->Width - win_tags[2].ti_Data;
        if ((win_tags[1].ti_Data + win_tags[3].ti_Data) > mhd->scr->Height) win_tags[1].ti_Data = mhd->scr->Height - win_tags[3].ti_Data;
        if (((LONG) win_tags[0].ti_Data) < 0) win_tags[0].ti_Data = 0;
        if (((LONG) win_tags[1].ti_Data) < 0) win_tags[1].ti_Data = 0;

        while(item)
        {
            item->Flags &= ~HIGHITEM;
            item = item->NextItem;
        }

        if (!InitMenuDecor(mhd, &mhd->SubDecorUserBuffer, win_tags, MDP_MDF_SUBITEM, IntuitionBase)) return;
        mhd->submenuwin = OpenMenuSurface(win_tags, &mhd->surfaces[2], mhd, IntuitionBase);
        if (!mhd->submenuwin)
        {
            ExitMenuDecor(mhd, &mhd->SubDecorUserBuffer, IntuitionBase);
            return;
        }

        mhd->maxcommkeywidth_submenu = CalcMaxCommKeyWidth(mhd->submenuwin, mhd, IntuitionBase);

        PaintMenuSurface(mhd->submenuwin, mhd, RenderSubMenu, IntuitionBase);
    }
}

/**************************************************************************************************/

static void KillSubMenuWin(struct MenuHandlerData *mhd, struct IntuitionBase *IntuitionBase)
{
    if (mhd->submenuwin)
    {
        CloseMenuSurface(mhd->submenuwin, mhd, IntuitionBase);

        if (!mhd->layerMenus)
            TimeDelay(UNIT_VBLANK,0,20000);
        ExitMenuDecor(mhd, &mhd->SubDecorUserBuffer, IntuitionBase);

        mhd->submenuwin = NULL;

        mhd->activesubitemnum = -1;
        mhd->activesubitem = NULL;
    }
}

/**************************************************************************************************/

static void RenderSubMenu(struct MenuHandlerData *mhd, struct IntuitionBase *IntuitionBase)
{
    struct GfxBase *GfxBase = GetPrivIBase(IntuitionBase)->GfxBase;

    if (mhd->submenuwin)
    {
        struct MenuItem *item;

        RenderMenuBG(mhd->submenuwin, mhd, IntuitionBase);

        SetFont(mhd->submenuwin->RPort, mhd->dri->dri_Font);

        for(item = mhd->activeitem->SubItem; item; item = item->NextItem)
        {
            RenderItem(item, ITEM_SUBITEM, (struct Rectangle *)(&mhd->submenubox), mhd, IntuitionBase);
        }

    } /* if (mhd->submenuwin) */
}

/**************************************************************************************************/


/*
 * Print the text of a menu item. Unless the classic menu look is used the text
 * is drawn in the given DrawInfo pen. An item with a sub-menu also gets the
 * sub-menu image, and only the first IntuiText of its chain is printed.
 */
static void PrintMenuItemText(struct MenuItem *item, struct IntuiText *it, struct RastPort *rp,
                              WORD offx, WORD offy, WORD pen,
                              struct MenuHandlerData *mhd, struct IntuitionBase *IntuitionBase)
{
    struct IntuiText *save = it->NextText;

    if (item->SubItem)
    {
        Forbid();
        it->NextText = NULL;
    }

    if (!MENUS_AMIGALOOK(IntuitionBase))
    {
        it->FrontPen = mhd->dri->dri_Pens[pen];
        it->DrawMode = JAM1;
    }
    if (!mhd->layerMenus || it->ITextFont || it->NextText || !it->IText ||
        it->DrawMode != JAM1 ||
        !DrawMenuText(rp, it->IText, strlen(it->IText),
                      offx + item->LeftEdge + it->LeftEdge,
                      offy + item->TopEdge + it->TopEdge, it->FrontPen, IntuitionBase))
        PrintIText(rp, it, offx + item->LeftEdge, offy + item->TopEdge);

    if (item->SubItem)
    {
        DrawImageState(rp, mhd->submenuimage, offx + item->Width - mhd->submenuimage->Width, offy + item->TopEdge + ((item->Height - mhd->submenuimage->Height) >> 1), IDS_NORMAL, mhd->dri);
        it->NextText = save;
        Permit();
    }
}

/* Draw the text or image an item shows while it is highlighted */
static void RenderHighFill(struct MenuItem *item, APTR fill, struct RastPort *rp, WORD offx, WORD offy,
                           struct MenuHandlerData *mhd, struct IntuitionBase *IntuitionBase)
{
    struct GfxBase *GfxBase = GetPrivIBase(IntuitionBase)->GfxBase;

    SetDrMd(rp, JAM1);

    if (item->Flags & ITEMTEXT)
    {
        PrintMenuItemText(item, (struct IntuiText *)fill, rp, offx, offy, TEXTPEN, mhd, IntuitionBase);
    }
    else
    {
        EraseImage(rp, (struct Image *)fill, offx + item->LeftEdge, offy + item->TopEdge);
        DrawImageState(rp, (struct Image *)fill, offx + item->LeftEdge, offy + item->TopEdge, IDS_SELECTED, mhd->dri);
    }
}

static void RenderItem(struct MenuItem *item, WORD itemtype,  struct Rectangle *box,
                       struct MenuHandlerData *mhd, struct IntuitionBase *IntuitionBase)
{
    struct GfxBase  *GfxBase = GetPrivIBase(IntuitionBase)->GfxBase;
    struct Window   *win = ((itemtype == ITEM_ITEM) ? mhd->menuwin : mhd->submenuwin);
    struct RastPort *rp = win->RPort;
    WORD             offx = -box->MinX + mhd->menuinnerleft;
    WORD             offy = -box->MinY + mhd->menuinnertop;
    BOOL             enabled = ((item->Flags & ITEMENABLED) &&
                               (mhd->activemenu->Flags & MENUENABLED) &&
                               ((itemtype == ITEM_ITEM) || (mhd->activeitem->Flags & ITEMENABLED)));
    BOOL             item_supports_disable = FALSE;

    SetDrMd(rp, JAM1);

    if (item->ItemFill)
    {

        if (item->Flags & ITEMTEXT)
        {
            PrintMenuItemText(item, (struct IntuiText *)item->ItemFill, rp, offx, offy, (item->Flags & HIGHITEM) ? FILLTEXTPEN : TEXTPEN, mhd, IntuitionBase);
        }
        else
        {
            struct Image *im = (struct Image *)item->ItemFill;
            LONG           state = IDS_NORMAL;

            if (!enabled && (im->Depth == CUSTOMIMAGEDEPTH))
            {
                IPTR val = 0;

                GetAttr(IA_SupportsDisable, (Object *)im, &val);
                if (val)
                {
                    item_supports_disable = TRUE;
                    state = IDS_DISABLED;
                }
            }

            DrawImageState(rp, im, offx + item->LeftEdge, offy + item->TopEdge, state, mhd->dri);
        }

    } /* if (item->ItemFill) */

    RenderCheckMark(item, itemtype, mhd, IntuitionBase);
    RenderAmigaKey(item, itemtype, mhd, IntuitionBase);

    if (!enabled && !item_supports_disable)
    {
        RenderDisabledPattern(rp, offx + item->LeftEdge,
                              offy + item->TopEdge,
                              offx + item->LeftEdge + item->Width - 1,
                              offy + item->TopEdge + item->Height - 1,
                              mhd,
                              IntuitionBase);
    }

}

/**************************************************************************************************/

static void RenderMenuBG(struct Window *win, struct MenuHandlerData *mhd,
                         struct IntuitionBase *IntuitionBase)
{

    struct GfxBase *GfxBase = GetPrivIBase(IntuitionBase)->GfxBase;
    struct RastPort *rp = win->RPort;
    WORD             borderx, bordery;

    if ((mhd->layerMenus && DrawMenuBackground(win, mhd->dri, FALSE, IntuitionBase)) ||
        CustomDrawBackground(rp, win, 0, 0, win->Width - 1, win->Height - 1, 0, mhd, IntuitionBase)) return;

    if (MENUS_AMIGALOOK(IntuitionBase))
    {
        borderx = mhd->scr->MenuHBorder / 2;
        bordery = mhd->scr->MenuVBorder / 2;
    }
    else
    {
        borderx = 1;
        bordery = 1;
    }

    /* White background */

    if (MENUS_AMIGALOOK(IntuitionBase))
    {
        SetABPenDrMd(rp, mhd->dri->dri_Pens[BARBLOCKPEN], 0, JAM1);
    }
    else
    {
        SetABPenDrMd(rp, mhd->dri->dri_Pens[BACKGROUNDPEN], 0, JAM1);
    }
    
    RectFill(rp, borderx,
             bordery,
             win->Width - 1 - borderx,
             win->Height - 1 - bordery);
    
    /* Black border frame */

    if (MENUS_AMIGALOOK(IntuitionBase))
    {
        SetAPen(rp, mhd->dri->dri_Pens[BARDETAILPEN]);
        RectFill(rp, 0, 0, win->Width - 1, bordery - 1);
        RectFill(rp, 0, bordery, borderx - 1, win->Height - 1 - bordery);
        RectFill(rp, win->Width - borderx, bordery, win->Width - 1, win->Height - 1);
        RectFill(rp, 0, win->Height - bordery, win->Width - 1 - borderx, win->Height - 1);
    }
    else
    {
        RenderFrame(rp, 0, 0, win->Width - 1, win->Height - 1, IDS_NORMAL, mhd, IntuitionBase);
    }
}

/**************************************************************************************************/

static void RenderCheckMark(struct MenuItem *item, WORD itemtype, struct MenuHandlerData *mhd,
                            struct IntuitionBase *IntuitionBase)
{
    struct GfxBase      *GfxBase = GetPrivIBase(IntuitionBase)->GfxBase;
    struct Window       *win = ((itemtype == ITEM_ITEM) ? mhd->menuwin : mhd->submenuwin);
    struct RastPort     *rp = win->RPort;
    struct Rectangle    *box = ((itemtype == ITEM_ITEM) ? ((struct Rectangle *)&mhd->activemenu->JazzX) : &mhd->submenubox);
    WORD                 offx = -box->MinX + mhd->menuinnerleft;
    WORD                 offy = -box->MinY + mhd->menuinnertop;
    WORD                 state = ((item->Flags & HIGHITEM) &&
                                 ((item->Flags & HIGHFLAGS) == HIGHCOMP)) ? IDS_SELECTED : IDS_NORMAL;

    if (item->Flags & CHECKIT)
    {
        WORD x1, y1, x2, y2;

        x1 = item->LeftEdge + offx;
        y1 = item->TopEdge  + offy + (item->Height - mhd->checkmark->Height) / 2;
        x2 = x1 + mhd->checkmark->Width  - 1;
        y2 = y1 + mhd->checkmark->Height - 1;

        SetDrMd(rp, JAM1);

        if (item->Flags & CHECKED)
        {
            if (!mhd->layerMenus || state != IDS_NORMAL ||
                !DrawMenuSymbol(rp, mhd->dri, mhd->checkmark, x1, y1, IntuitionBase))
                DrawImageState(rp, mhd->checkmark, x1, y1, state, mhd->dri);
        }
        else
        {
            if (MENUS_AMIGALOOK(IntuitionBase))
            {
                SetAPen(rp, mhd->dri->dri_Pens[BARBLOCKPEN]);
            }
            else
            {
                SetAPen(rp, mhd->dri->dri_Pens[(state == IDS_SELECTED) ? FILLPEN : BACKGROUNDPEN]);
            }

            if (!CustomDrawBackground(rp, win, x1, y1, x2 - x1 + 1, y2 - y1 + 1, item->Flags, mhd, IntuitionBase)) RectFill(rp, x1, y1, x2, y2);
        }
    }

}

/**************************************************************************************************/

static void RenderAmigaKey(struct MenuItem *item, WORD itemtype, struct MenuHandlerData *mhd,
                           struct IntuitionBase *IntuitionBase)
{
    struct GfxBase      *GfxBase = GetPrivIBase(IntuitionBase)->GfxBase;
    struct Window       *win = ((itemtype == ITEM_ITEM) ? mhd->menuwin : mhd->submenuwin);
    struct RastPort     *rp = win->RPort;
    struct Rectangle    *box = ((itemtype == ITEM_ITEM) ? ((struct Rectangle *)&mhd->activemenu->JazzX) : &mhd->submenubox);
    WORD                 commkeywidth = ((itemtype == ITEM_ITEM) ? mhd->maxcommkeywidth_menu : mhd->maxcommkeywidth_submenu);
    WORD                 offx = -box->MinX + mhd->menuinnerleft;
    WORD                 offy = -box->MinY + mhd->menuinnertop;
    WORD                 state = ((item->Flags & HIGHITEM) &&
                                 ((item->Flags & HIGHFLAGS) == HIGHCOMP)) ? IDS_SELECTED : IDS_NORMAL;

    if (item->Flags & COMMSEQ)
    {
        struct TextFont *oldfont = rp->Font;
        struct TextFont *newfont = NULL;

        WORD x1, y1;

        if (item->Flags & ITEMTEXT)
        {
            struct IntuiText *it = (struct IntuiText *)item->ItemFill;

            if (it->ITextFont)
            {
                if ((newfont = OpenFont(it->ITextFont)))
                {
                    SetFont(rp, newfont);
                }
            }
        }

        x1 = item->LeftEdge + offx + item->Width - AMIGAKEY_BORDER_SPACING -
             mhd->amigakey->Width - AMIGAKEY_KEY_SPACING - commkeywidth;
        y1 = item->TopEdge  + offy + (item->Height - mhd->amigakey->Height + 1) / 2;

        SetDrMd(rp, JAM1);

        if (!mhd->layerMenus || state != IDS_NORMAL ||
            !DrawMenuSymbol(rp, mhd->dri, mhd->amigakey, x1, y1, IntuitionBase))
        {
            /* The built-in shortcut glyph is opaque and identical for all
             * normal items. Draw its lines once per menu session. */
            if (mhd->layerMenus && mhd->amigakey == mhd->dri->dri_AmigaKey &&
                state == IDS_NORMAL && !mhd->keyImage)
            {
                struct Image *key = mhd->amigakey;
                struct RastPort tmp;

                InitRastPort(&tmp);
                tmp.BitMap = AllocBitMap(key->Width, key->Height, rp->BitMap->Depth,
                                         BMF_CLEAR, NULL);
                if (tmp.BitMap)
                {
                    DrawImageState(&tmp, key, 0, 0, state, mhd->dri);
                    mhd->keyImage = tmp.BitMap;
                }
            }
            if (mhd->keyImage && state == IDS_NORMAL)
                BltBitMapRastPort(mhd->keyImage, 0, 0, rp, x1, y1,
                                  mhd->amigakey->Width, mhd->amigakey->Height, 0xc0);
            else
                DrawImageState(rp, mhd->amigakey, x1, y1, state, mhd->dri);
        }

        x1 += mhd->amigakey->Width + AMIGAKEY_KEY_SPACING;

        if (MENUS_AMIGALOOK(IntuitionBase))
        {
            SetAPen(rp, mhd->dri->dri_Pens[BARDETAILPEN]);
        }
        else
        {
            SetAPen(rp, mhd->dri->dri_Pens[(item->Flags & HIGHITEM) ? FILLTEXTPEN : TEXTPEN]);
        }
        
        y1 = item->TopEdge + offy + (item->Height - rp->TxHeight) / 2;
        if (!DrawMenuText(rp, &item->Command, 1, x1, y1, rp->FgPen, IntuitionBase))
        {
            Move(rp, x1, y1 + rp->TxBaseline);
            Text(rp, &item->Command, 1);
        }

        if (newfont)
        {
            CloseFont(newfont);
            SetFont(rp, oldfont);
        }

    } /* if (item->Flags & COMMSEQ) */
}

/**************************************************************************************************/

static void RenderDisabledPattern(struct RastPort *rp, WORD x1, WORD y1, WORD x2, WORD y2,
                                  struct MenuHandlerData *mhd, struct IntuitionBase *IntuitionBase)
{
    struct GfxBase *GfxBase = GetPrivIBase(IntuitionBase)->GfxBase;
    static CONST UWORD pattern [] = {0x8888, 0x2222};

    SetDrMd(rp, JAM1);
    
    if (MENUS_AMIGALOOK(IntuitionBase))
    {
        SetAPen(rp, mhd->dri->dri_Pens[BARBLOCKPEN]);
    }
    else
    {
        SetAPen(rp, mhd->dri->dri_Pens[BACKGROUNDPEN]);
    }

    SetAfPt(rp, pattern, 1);

    RectFill(rp, x1, y1, x2, y2);

    SetAfPt(rp, NULL, 0);

}

/**************************************************************************************************/

static void RenderFrame(struct RastPort *rp, WORD x1, WORD y1, WORD x2, WORD y2, WORD state,
                        struct MenuHandlerData *mhd, struct IntuitionBase *IntuitionBase)
{
    struct GfxBase *GfxBase = GetPrivIBase(IntuitionBase)->GfxBase;

    SetAPen(rp, mhd->dri->dri_Pens[(state == IDS_SELECTED) ? SHADOWPEN : SHINEPEN]);

    RectFill(rp, x1, y1, x2, y1);
    RectFill(rp, x1, y1 + 1, x1, y2);

    SetAPen(rp, mhd->dri->dri_Pens[(state == IDS_SELECTED) ? SHINEPEN : SHADOWPEN]);
    RectFill(rp, x2, y1 + 1, x2, y2);
    RectFill(rp, x1 + 1, y2, x2 - 1, y2);
}
/**************************************************************************************************/

static void HighlightItem(struct MenuItem *item, WORD itemtype, struct MenuHandlerData *mhd,
                          struct IntuitionBase *IntuitionBase)
{
    struct GfxBase      *GfxBase = GetPrivIBase(IntuitionBase)->GfxBase;
    struct Window       *win = ((itemtype == ITEM_ITEM) ? mhd->menuwin : mhd->submenuwin);
    struct RastPort     *rp = win->RPort;
    struct Rectangle    *box = ((itemtype == ITEM_ITEM) ? ((struct Rectangle *)&mhd->activemenu->JazzX) : &mhd->submenubox);
    APTR                 fill;
    WORD                 offx = -box->MinX + mhd->menuinnerleft;
    WORD                 offy = -box->MinY + mhd->menuinnertop;
    WORD                 x1, y1, x2, y2;
    BOOL                 enabled;

    enabled = (item->Flags & ITEMENABLED) ? TRUE : FALSE;
    if (!(mhd->activemenu->Flags & MENUENABLED)) enabled = FALSE;
    if ((itemtype == ITEM_SUBITEM) && !(mhd->activeitem->Flags & ITEMENABLED)) enabled = FALSE;

    if (enabled)
    {
        item->Flags ^= HIGHITEM;

        fill = item->ItemFill;
        if ((item->Flags & HIGHITEM) && (item->SelectFill)) fill = item->SelectFill;

        x1 = offx + item->LeftEdge;
        y1 = offy + item->TopEdge;
        x2 = x1 + item->Width - 1;
        y2 = y1 + item->Height - 1;

    if (CustomDrawBackground(rp, win, x1, y1, x2 - x1 + 1, y2 - y1 + 1, item->Flags, mhd, IntuitionBase)) {
            RenderHighFill(item, fill, rp, offx, offy, mhd, IntuitionBase);
        RenderItem(item, itemtype, box, mhd, IntuitionBase);
        return;
    }

        switch(item->Flags & HIGHFLAGS)
        {
        case HIGHIMAGE:
            RenderHighFill(item, fill, rp, offx, offy, mhd, IntuitionBase);
            break;

        case HIGHCOMP:
            if (MENUS_AMIGALOOK(IntuitionBase))
            {
                SetDrMd(rp, COMPLEMENT);
                RectFill(rp, x1, y1, x2, y2);
            }
            else
            {
                WORD state = (item->Flags & HIGHITEM) ? IDS_SELECTED : IDS_NORMAL;
    
                SetDrMd(rp, JAM1);
                SetAPen(rp, mhd->dri->dri_Pens[(state == IDS_SELECTED) ? FILLPEN : BACKGROUNDPEN]);
                RectFill(rp, x1, y1, x2, y2);
    
                RenderItem(item, itemtype, box, mhd, IntuitionBase);
    
                if (state == IDS_SELECTED)
                {
                    RenderFrame(rp, x1, y1, x2, y2, state, mhd, IntuitionBase);
                }
            }
            break;

        case HIGHBOX:
            SetDrMd(rp, COMPLEMENT);
            offx = mhd->scr->MenuHBorder;
            offy = mhd->scr->MenuVBorder;

            x1 -= offx;
            x2 += offx;
            y1 -= offy;
            y2 += offy;

            RectFill(rp, x1, y1, x2, y1 + offy - 1);
            RectFill(rp, x2 - offx + 1, y1 + offy, x2, y2);
            RectFill(rp, x1, y2 - offy + 1, x2 - offx, y2);
            RectFill(rp, x1, y1 + offy, x1 + offx - 1,y2 - offy);
            break;

        case HIGHNONE:
            /* Do nothing */
            break;

        } /* switch(item->Flags & HIGHFLAGS) */

    } /* if (enabled) */

}

/**************************************************************************************************/

static WORD CalcMaxCommKeyWidth(struct Window *win, struct MenuHandlerData *mhd,
                                struct IntuitionBase *IntuitionBase)
{
    struct GfxBase *GfxBase = GetPrivIBase(IntuitionBase)->GfxBase;
    struct TextExtent te;
    WORD maxwidth;
    struct TextFont *base = mhd->dri->dri_Font;

    /* With no kerning or advance table every character has this width. */
    if (!base->tf_CharKern && !base->tf_CharSpace && !(base->tf_Flags & FPF_REVPATH))
        maxwidth = base->tf_XSize;
    else
    {
        FontExtent(base, &te);
        maxwidth = te.te_Width;
    }
    
    if (win)
    {
        struct MenuItem *item;

        if ((win == mhd->menuwin))
        {
            item = mhd->activemenu->FirstItem;
        }
        else
        {
            item = mhd->activeitem->SubItem;
        }

        for(; item; item = item->NextItem)
        {
            if (item->Flags & ITEMTEXT)
            {
                struct IntuiText *it = (struct IntuiText *)item->ItemFill;

                if (it->ITextFont)
                {
                    struct TextFont *font;

                    if ((font = OpenFont(it->ITextFont)))
                    {
                FontExtent(font, &te);
                        if (te.te_Width > maxwidth) maxwidth = te.te_Width;

                        CloseFont(font);
                    }
                }

            } /* if (item->Flags & ITEMTEXT) */

        } /* for(; item; item = item->NextItem); */

    } /* if (win) */

    return maxwidth;
}

/**************************************************************************************************/

static void AddToSelection(struct MenuHandlerData *mhd, struct IntuitionBase *IntuitionBase)
{
    if ((mhd->activemenunum != -1) && (mhd->activemenu->Flags & MENUENABLED) &&
            (mhd->activeitemnum != -1) && (mhd->activeitem->Flags & ITEMENABLED))
    {
        struct MenuItem *item = NULL;
        UWORD              men = FULLMENUNUM(mhd->activemenunum, mhd->activeitemnum, mhd->activesubitemnum);

        if (mhd->activesubitemnum != -1)
        {
            if (mhd->activesubitem->Flags & ITEMENABLED) item = mhd->activesubitem;
        }
        else if (!mhd->activeitem->SubItem)
        {
            item = mhd->activeitem;
        }

        if (item && (ItemAddress(mhd->menu, men) == item))
        {
            UWORD men = FULLMENUNUM(mhd->activemenunum, mhd->activeitemnum, mhd->activesubitemnum);

            if (mhd->firstmenupick == MENUNULL)
            {
                mhd->firstmenupick = men;
            }
            else if (men != mhd->lastmenupick)
            {
                struct MenuItem *checkitem, *prevcheckitem = NULL;
                UWORD              checkmen = mhd->firstmenupick;

                /* Remove men from pick queue, if it was already in there
                   and then add it at the end of the pick queue */

                while(checkmen != MENUNULL)
                {
                    checkitem = ItemAddress(mhd->menu, checkmen);

                    if (checkmen == men)
                    {
                        if (prevcheckitem == NULL)
                        {
                            mhd->firstmenupick = checkitem->NextSelect;
                        }
                        else
                        {
                            prevcheckitem->NextSelect = checkitem->NextSelect;
                        }
                    }

                    checkmen = checkitem->NextSelect;
                    prevcheckitem = checkitem;

                } /* while(checkmen != MENUNULL) */

                checkitem->NextSelect = men;

            } /* else if (men != mhd->lastmenupick) */

            mhd->lastmenupick = men;
            item->NextSelect = MENUNULL;

        } /* if (item) */

    } /* if ((mhd->activemenunum != -1) && (mhd->activeitemnum != -1)) */
}
