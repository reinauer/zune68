/* Show an MCP's settings page the way Zune Prefs does, then leave it.
 *
 * Usage: mcppage <name> [hold]   opens LIBS:MUI/<name>.mcp; hold keeps
 *                                 the page up for a minute first
 *
 * The page is created, given settings, added to an open window, its
 * Popfrimage popups are opened and closed, its settings are read back,
 * and it is removed again before everything is disposed. Exec's free
 * memory lists are checked after leaving the page and at the end.
 *
 * This is the path that failed on an A4000 with MUI 5's .mui files left in
 * LIBS:MUI: TheBar.mcp 26.22 creates Popfrimage.mui objects when it sees
 * MUI 4 or later, and leaving its page corrupted memory (8100 0005). */
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/execbase.h>
#include <libraries/mui.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/muimaster.h>
#include <clib/alib_protos.h>
#include <intuition/screens.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef MUIM_Settingsgroup_ConfigToGadgets
#define MUIM_Settingsgroup_ConfigToGadgets 0x80427043
#define MUIM_Settingsgroup_GadgetsToConfig 0x80425242
#endif
#define IMAGESPEC 0x8042a547    /* MUIA_Imagedisplay_Spec */
#define FRAMESPEC 0x80421794    /* MUIA_Framedisplay_Spec */
#define TBP 0xF76B0164          /* TheBar_mcp.h TBPTAGBASE */

struct Library *MUIMasterBase;
extern struct ExecBase *SysBase;
ULONG __stack = 65536;

static struct Library *mcclib;

static struct MUI_CustomClass *mcc_query(LONG which)
{
    register struct Library *base __asm("a6") = mcclib;
    register LONG result __asm("d0") = which;
    __asm volatile("jsr a6@(-30:W)" : "+r"(result) : "r"(base)
        : "d1", "a0", "a1", "cc", "memory");
    return (struct MUI_CustomClass *)result;
}

/* The free lists must be ordered, inside their header, and add up. */
static const char *memcheck(void)
{
    struct MemHeader *mh;
    const char *bad = "ok";

    Forbid();
    for (mh = (struct MemHeader *)SysBase->MemList.lh_Head;
         mh->mh_Node.ln_Succ; mh = (struct MemHeader *)mh->mh_Node.ln_Succ)
    {
        struct MemChunk *mc;
        UBYTE *last = NULL;
        ULONG free = 0;

        for (mc = mh->mh_First; mc; mc = mc->mc_Next)
        {
            if ((APTR)mc < mh->mh_Lower || (UBYTE *)mc + mc->mc_Bytes > (UBYTE *)mh->mh_Upper
                || (UBYTE *)mc < last || ((ULONG)mc & 7) || !mc->mc_Bytes
                || (mc->mc_Bytes & 7))
            {
                bad = "corrupt";
                break;
            }
            last = (UBYTE *)mc + mc->mc_Bytes;
            free += mc->mc_Bytes;
        }
        if (free != mh->mh_Free)
            bad = "corrupt";
    }
    Permit();
    return bad;
}

static Object *found[8];
static int nfound;

static void find_popfrimage(Object *obj, int depth)
{
    struct List *children = NULL;
    Object *state, *child;
    const char *id = OCLASS(obj)->cl_ID;

    if (id && !strcmp(id, "Popfrimage.mui") && nfound < 8)
        found[nfound++] = obj;
    if (depth > 30 || !get(obj, MUIA_Group_ChildList, &children) || !children)
        return;
    state = (Object *)children->lh_Head;
    while ((child = NextObject(&state)))
        find_popfrimage(child, depth + 1);
}

static void settle(Object *app, int ticks)
{
    ULONG sigs = 0;
    while (ticks-- > 0)
    {
        DoMethod(app, MUIM_Application_NewInput, (IPTR)&sigs);
        Delay(1);
    }
}

/* a window of the application other than the probe's own */
static Object *new_window(Object *app, Object *own)
{
    struct MinList *list = NULL;
    Object *state, *w;

    get(app, MUIA_Application_WindowList, &list);
    if (!list)
        return NULL;
    state = (Object *)list->mlh_Head;
    while ((w = NextObject(&state)))
        if (w != own)
            return w;
    return NULL;
}

static void add_spec(Object *cfg, const char *spec, ULONG id)
{
    DoMethod(cfg, MUIM_Dataspace_Add, (IPTR)spec, strlen(spec) + 1, id);
}

static void show_spec(Object *cfg, const char *what, ULONG id)
{
    const char *s = (const char *)DoMethod(cfg, MUIM_Dataspace_Find, id);
    printf("%s=%s\n", what, s ? s : "(none)");
}

int main(int argc, char **argv)
{
    char path[80];
    struct MUI_CustomClass *mcp;
    Object *app, *win, *space, *page, *in, *out;
    BOOL thebar;
    int i;

    if (argc < 2) return 20;
    MUIMasterBase = OpenLibrary("muimaster.library", 19);
    if (!MUIMasterBase) return 20;
    thebar = !strcmp(argv[1], "TheBar");
    printf("mcppage=1 %s\n", argv[1]);

    app = ApplicationObject,
        MUIA_Application_Base, (IPTR)"MCPPAGE",
        SubWindow, win = WindowObject,
            MUIA_Window_Title, (IPTR)"mcppage",
            WindowContents, VGroup,
                Child, space = HVSpace,
            End,
        End,
    End;
    if (!app) { puts("app=null"); return 20; }

    snprintf(path, sizeof(path), "MUI/%s.mcp", argv[1]);
    mcclib = OpenLibrary(path, 0);
    printf("library=%s\n", mcclib ? "set" : "null");
    if (!mcclib) { MUI_DisposeObject(app); puts("result=0"); return 0; }
    mcp = mcc_query(1);
    page = mcp ? NewObject(mcp->mcc_Class, NULL, TAG_DONE) : NULL;
    printf("page=%s\n", page ? "set" : "null");
    fflush(stdout);

    if (page)
    {
        find_popfrimage(page, 0);
        printf("popfrimage=%d\n", nfound);
        if (nfound)
        {
            struct IClass *c;
            printf("class chain:");
            for (c = OCLASS(found[0]); c; c = c->cl_Super)
                printf(" %s", c->cl_ID ? (char *)c->cl_ID : "(private)");
            printf("\n");
        }

        in = MUI_NewObject(MUIC_Dataspace, TAG_DONE);
        if (thebar)
        {
            add_spec(in, "2:m3", TBP + 0);           /* GroupBack */
            add_spec(in, "0:131", TBP + 2);          /* ButtonBack */
            add_spec(in, "202211", TBP + 84);        /* Frame */
            add_spec(in, "412222", TBP + 85);        /* ButtonFrame */
        }
        DoMethod(page, MUIM_Settingsgroup_ConfigToGadgets, (IPTR)in);

        set(win, MUIA_Window_Open, TRUE);
        {
            Object *root = (Object *)XGET(win, MUIA_Window_RootObject);
            DoMethod(root, MUIM_Group_InitChange);
            DoMethod(root, OM_REMMEMBER, (IPTR)space);
            DoMethod(root, OM_ADDMEMBER, (IPTR)page);
            DoMethod(root, MUIM_Group_ExitChange);
            printf("shown window=%s\n", XGET(win, MUIA_Window_Open) ? "open" : "closed");
            fflush(stdout);
            settle(app, 25);
            if (argc > 2)
                for (i = 0; i < nfound; i++)
                    printf("popfrimage %d at screen %ld,%ld\n", i,
                        (long)(_window(found[i])->LeftEdge + _mleft(found[i])),
                        (long)(_window(found[i])->TopEdge + _mtop(found[i])));
            for (i = 0; i < nfound; i++)
                printf("popfrimage %d box=%ld,%ld %ldx%ld min=%ldx%ld max=%ldx%ld\n", i,
                    (long)_mleft(found[i]) - _mleft(page), (long)_mtop(found[i]) - _mtop(page),
                    (long)_width(found[i]), (long)_height(found[i]),
                    (long)_minwidth(found[i]), (long)_minheight(found[i]),
                    (long)_maxwidth(found[i]), (long)_maxheight(found[i]));
            fflush(stdout);
            /* "mcppage <name> hold": keep the page up for a minute */
            if (argc > 2 && !strcmp(argv[2], "hold"))
            {
                puts("holding");
                fflush(stdout);
                settle(app, 3000);
            }

            for (i = 0; i < nfound; i++)
            {
                /* a release opens the editor, as a click does */
                Object *popup;
                SetAttrs(found[i], MUIA_Pressed, TRUE, TAG_DONE);
                SetAttrs(found[i], MUIA_Pressed, FALSE, TAG_DONE);
                settle(app, 25);
                popup = new_window(app, win);
                if (popup)
                {
                    char *title = NULL;
                    IPTR pw = 0, ph = 0;
                    get(popup, MUIA_Window_Title, &title);
                    get(popup, MUIA_Window_Width, &pw);
                    get(popup, MUIA_Window_Height, &ph);
                    printf("popup %d opened=yes title=%s size=%ldx%ld\n", i,
                        title ? title : "(none)", (long)pw, (long)ph);
                    SetAttrs(popup, MUIA_Window_CloseRequest, TRUE, TAG_DONE);
                    settle(app, 10);
                    printf("popup %d closed=%s\n", i,
                        new_window(app, win) ? "no" : "yes");
                }
                else
                    printf("popup %d opened=no\n", i);
                fflush(stdout);
            }

            out = MUI_NewObject(MUIC_Dataspace, TAG_DONE);
            DoMethod(page, MUIM_Settingsgroup_GadgetsToConfig, (IPTR)out);
            if (thebar)
            {
                show_spec(out, "groupback", TBP + 0);
                show_spec(out, "buttonback", TBP + 2);
                show_spec(out, "frame", TBP + 84);
                show_spec(out, "buttonframe", TBP + 85);
            }

            /* Leave the page, as Prefs does when another one is selected */
            DoMethod(root, MUIM_Group_InitChange);
            DoMethod(root, OM_REMMEMBER, (IPTR)page);
            DoMethod(root, OM_ADDMEMBER, (IPTR)space);
            DoMethod(root, MUIM_Group_ExitChange);
            settle(app, 10);
            printf("left memory=%s\n", memcheck());
            fflush(stdout);
            MUI_DisposeObject(out);
        }
        set(win, MUIA_Window_Open, FALSE);
        MUI_DisposeObject(page);
        MUI_DisposeObject(in);
    }
    CloseLibrary(mcclib);
    MUI_DisposeObject(app);

    /* Allocate and free a lot, so a damaged list shows up */
    for (i = 0; i < 200; i++)
    {
        APTR a = AllocVec(16 + i * 24, MEMF_ANY), b = AllocVec(4000, MEMF_ANY);
        FreeVec(a);
        FreeVec(b);
    }
    printf("end memory=%s\n", memcheck());
    CloseLibrary(MUIMasterBase);
    puts("result=0");
    return 0;
}
