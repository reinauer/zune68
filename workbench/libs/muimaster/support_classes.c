/*
    Copyright (C) 2002-2020, The AROS Development Team. All rights reserved.
*/

#include <string.h>
#include <stdio.h>

#include <intuition/classes.h>
#include <clib/alib_protos.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/utility.h>
#include <proto/muimaster.h>


#include "mui.h"
#include "support.h"
#include "support_classes.h"
#include "muimaster_intern.h"

/*#define MYDEBUG*/
#include "debug.h"

#if !defined(__AROS__) && !defined(__amigaos4__) && !defined(__MAXON__)
#include "classes/area.h"

/* Global and externally visible: only the trampoline's assembly below
 * refers to it by name, and link-time optimization would otherwise
 * rename a static function and leave _builtinDraw undefined. */
IPTR __attribute__((noinline, used, externally_visible))
builtinDraw(Class *cl __asm("a0"), Object *obj __asm("a2"),
    Msg msg __asm("a1"))
{
    typedef IPTR (*Dispatcher)(Class * __asm("a0"),
        Object * __asm("a2"), Msg __asm("a1"), APTR __asm("a6"));
    Dispatcher dispatch = (Dispatcher)cl->cl_Dispatcher.h_SubEntry;
    IPTR result = dispatch(cl, obj, msg, cl->cl_Dispatcher.h_Data);

    /* Enabled controls take no class walk. Only the outermost built-in
     * draws the pattern, after its inherited content has been painted. */
    if (muiAreaData(obj)->mad_DisableCount)
    {
        Class *derived = OCLASS(obj);

        while (derived && derived->cl_Dispatcher.h_Entry !=
                (HOOKFUNC)builtinDispatcher)
            derived = derived->cl_Super;
        /* MUI 3.8/3.9 Area and Rectangle draw no ghost pattern; custom
         * subclasses of them paint their own disabled appearance. For
         * programs that see MUI 5, MUI_Redraw ghosts those after their
         * whole Draw (ZuneDrawCentralDisabled). */
        if (derived == cl && !(cl->cl_ID &&
                (!strcmp((const char *)cl->cl_ID, MUIC_Area) ||
                !strcmp((const char *)cl->cl_ID, MUIC_Rectangle)))
            && !((muiAreaData(obj)->mad_Flags2 & MADF2_KNOWSDISABLED)
                && zune_identity_of(MUIMB(MUIMasterBase), FindTask(NULL))
                    == ZUNE_ID_MUI5))
            ZuneDrawDisabled(obj);
    }
    return result;
}

/* MUI 4 and later ghost a disabled object once it has drawn itself
 * completely, unless its class set MUIA_KnowsDisabled; MUI 3.8 leaves
 * Area and Rectangle objects alone. builtinDraw ghosts the other built-in
 * classes; this does Area and Rectangle and their custom subclasses, for
 * a program that sees MUI 5. BetterString.mcc draws its own pattern only
 * below MUI 4 and relies on it. */
void ZuneDrawCentralDisabled(Object *obj)
{
    Class *cl;

    if (!muiAreaData(obj)->mad_DisableCount
        || (muiAreaData(obj)->mad_Flags2 & MADF2_KNOWSDISABLED))
        return;
    /* Newstring.mcc draws its pattern at every version (MUI 5 exempts it
     * too); its phase need not match ours */
    for (cl = OCLASS(obj); cl && cl->cl_Dispatcher.h_Entry !=
            (HOOKFUNC)builtinDispatcher; cl = cl->cl_Super)
        if (cl->cl_ID && !strcmp((const char *)cl->cl_ID, "Newstring.mcc"))
            return;
    if (!cl || !cl->cl_ID
        || (strcmp((const char *)cl->cl_ID, MUIC_Area)
            && strcmp((const char *)cl->cl_ID, MUIC_Rectangle)))
        return;
    if (zune_identity_of(MUIMB(MUIMasterBase), FindTask(NULL))
        != ZUNE_ID_MUI5)
        return;
    ZuneDrawDisabled(obj);
}

/* Every method of a built-in class enters here. Only MUIM_Draw needs the
 * frame of builtinDraw; everything else continues into the class
 * dispatcher (cl_Dispatcher.h_SubEntry) with the registers untouched,
 * so the trampoline costs two instructions instead of saving and
 * restoring four registers around a call (perfbench create+dispose,
 * every method call). The dispatchers do not use a6. */
asm(
    "\t.text\n"
    "\t.align 2\n"
    "\t.globl _builtinDispatcher\n"
    "_builtinDispatcher:\n"
    "\tcmpi.l #0x80426f3f,(%a1)\n"      /* MUIM_Draw */
    "\tbeq.s 1f\n"
    "\tmove.l 12(%a0),-(%sp)\n"         /* cl_Dispatcher.h_SubEntry */
    "\trts\n"
    "1:\tjmp _builtinDraw\n"
);
#endif

extern const struct __MUIBuiltinClass _MUI_Settings_desc;

static const struct __MUIBuiltinClass *const builtins[] = {
    &_MUI_Notify_desc,
    &_MUI_Family_desc,
    &_MUI_Application_desc,
    &_MUI_Window_desc,
    &_MUI_Area_desc,
    &_MUI_Rectangle_desc,
    &_MUI_Group_desc,
    &_MUI_Selectgroup_desc,
    &_MUI_SelectorPanel_desc,
    &_MUI_Filepanel_desc,
    &_MUI_Fontpanel_desc,
    &_MUI_Fontdisplay_desc,
    &_MUI_Keyadjust_desc,
    &_MUI_Image_desc,
    &_MUI_Configdata_desc,
    &_MUI_Text_desc,
    &_MUI_Textdata_desc,
    &_MUI_Title_desc,
    &_MUI_Numeric_desc,
    &_MUI_Slider_desc,
    &_MUI_String_desc,
    ZUNE_BOOPSI_DESC & _MUI_Prop_desc,
    &_MUI_Scrollbar_desc,
    &_MUI_Register_desc,
    &_MUI_Menuitem_desc,
    &_MUI_Menu_desc,
    &_MUI_Menustrip_desc,
    ZUNE_VIRTGROUP_DESC ZUNE_SCROLLGROUP_DESC & _MUI_Scrollbutton_desc,
    &_MUI_Semaphore_desc,
#if ZUNE_BUILTIN_PROCESS
    &_MUI_Process_desc,
#endif
    &_MUI_Dataspace_desc,
    &_MUI_Datamap_desc,
    &_MUI_Objectmap_desc,
    &_MUI_Bitmap_desc,
    &_MUI_Bodychunk_desc,
    &_MUI_ChunkyImage_desc,
    &_MUI_Cycle_desc,
    &_MUI_Popstring_desc,
    &_MUI_Listview_desc,
    &_MUI_List_desc,
    ZUNE_FLOATTEXT_DESC
    ZUNE_POPASL_DESC & _MUI_Popobject_desc,
    ZUNE_GAUGE_DESC
        ZUNE_ABOUTMUI_DESC
        (&_MUI_Settings_desc),
        ZUNE_SETTINGSGROUP_DESC
        ZUNE_IMAGEADJUST_DESC
        ZUNE_POPIMAGE_DESC
        ZUNE_SCALE_DESC
        ZUNE_RADIO_DESC
        ZUNE_ICONLISTVIEW_DESC
        ZUNE_BALANCE_DESC
        ZUNE_COLORFIELD_DESC
        ZUNE_COLORADJUST_DESC
        ZUNE_IMAGEDISPLAY_DESC
        ZUNE_PENDISPLAY_DESC
        ZUNE_PENADJUST_DESC ZUNE_POPPEN_DESC & _MUI_Mccprefs_desc,
    ZUNE_FRAMEDISPLAY_DESC
        ZUNE_POPFRAME_DESC
        ZUNE_FRAMEADJUST_DESC
        ZUNE_VOLUMELIST_DESC
        ZUNE_DIRLIST_DESC
        ZUNE_NUMERICBUTTON_DESC
        ZUNE_POPLIST_DESC
        ZUNE_CRAWLING_DESC
        ZUNE_POPSCREEN_DESC
        ZUNE_LEVELMETER_DESC
        ZUNE_KNOB_DESC
        ZUNE_DTPIC_DESC
        ZUNE_PALETTE_DESC
        ZUNE_PANEL_DESC
        ZUNE_PANELGROUP_DESC
        ZUNE_DRAGHANDLE_DESC
        ZUNE_PANELTITLE_DESC
};

/* A class in a .mui file belongs to one muimaster.library and uses its
 * private interface. MUI 4 and 5 keep most of their classes in such files
 * in LIBS:MUI, where they stay when Zune68 is installed. A program that
 * asks for a class this library lacks would get MUI's file: TheBar.mcp
 * creates Popfrimage.mui objects from MUI 20.5500 on, and MUI 5's
 * Popfrimage.mui corrupts memory here. Only this library's own .mui file
 * is loaded. */
static BOOL foreign_mui_class(CONST_STRPTR classname)
{
    ULONG len = strlen(classname);

    return len > 4 && Stricmp(classname + len - 4, ".mui") == 0
        && Stricmp(classname, "Pixmap.mui") != 0;
}

Class *ZUNE_GetExternalClass(CONST_STRPTR classname,
    struct Library *MUIMasterBase)
{
    struct Library *mcclib = NULL;
    struct MUI_CustomClass *mcc = NULL;
    CONST_STRPTR const *pathptr;
    TEXT s[255];

    static CONST_STRPTR const searchpaths[] = {
        "Zune/%s",
        "Classes/Zune/%s",
        "MUI/%s",
        NULL,
    };

    if (foreign_mui_class(classname))
        return NULL;

    for (pathptr = searchpaths; *pathptr; pathptr++)
    {
        snprintf(s, 255, *pathptr, classname);

        D(bug("Trying opening of %s\n", s));

        /* ramlib's process opens this library for the class it loads:
         * that open gets the MUI version of this program (identity.c) */
        MUIMB(MUIMasterBase)->IdLoader =
            zune_identity_of(MUIMB(MUIMasterBase), FindTask(NULL)) + 1;
        mcclib = OpenLibrary(s, 0);
        MUIMB(MUIMasterBase)->IdLoader = 0;
        if (mcclib)
        {
            D(bug("Calling MCC Query. Librarybase at 0x%p\n", mcclib));

            mcc = MCC_Query(0);
            if (!mcc)
                mcc = MCC_Query(1);     /* MCP? */

            if (mcc)
            {
                if (mcc->mcc_Class)
                {
                    mcc->mcc_Module = mcclib;
                    D(bug("Successfully opened %s as external class\n",
                            classname));

                    return mcc->mcc_Class;
                }
            }

            CloseLibrary(mcclib);
        }
    }

    D(bug("Failed to open external class %s\n", classname));
    return NULL;
}

/* intuition.library/MakeClass(). On OS 3.1 a MakeClass whose own memory
 * allocation fails has already counted the new subclass in its superclass
 * and leaves the count raised. A built-in class with a subclass count is
 * never freed, so the library could not be expunged again after one class
 * failed for lack of memory. */
struct IClass *zune_make_class(CONST_STRPTR id, CONST_STRPTR superid,
    struct IClass *super, ULONG size)
{
    ULONG n = super ? super->cl_SubclassCount : 0;
    struct IClass *cl = MakeClass(id, superid, super, size, 0);

    if (!cl && super && super->cl_SubclassCount > n)
        super->cl_SubclassCount--;
    return cl;
}

/**************************************************************************/
static Class *ZUNE_FindBuiltinClass(CONST_STRPTR classid, struct Library *MUIMasterBase)
{
    struct MUIMasterBase_intern *intZuneBase = (struct MUIMasterBase_intern *)MUIMasterBase;
    Class *cl = NULL, *cl2;

    cl2 = intZuneBase->BuiltinClassCache[((UBYTE)classid[0] ^ (UBYTE)classid[1]) & 31];
    if (cl2 && (cl2->cl_ID == classid || !strcmp(cl2->cl_ID, classid)))
        return cl2;

    ForeachNode(&intZuneBase->BuiltinClasses, cl2)
    {
        if (cl2->cl_ID == classid ||
            (cl2->cl_ID[0] == classid[0] && !strcmp(cl2->cl_ID, classid)))
        {
            cl = cl2;
            break;
        }
    }

    return cl;
}

static Class *ZUNE_MakeBuiltinClass(CONST_STRPTR classid,
    struct Library *MUIMasterBase)
{
    int i;
    Class *cl = NULL;

    D(bug("Makeing Builtinclass %s\n", classid));

    for (i = 0; i < sizeof(builtins) / sizeof(builtins[0]); i++)
    {
        if (!strcmp(builtins[i]->name, classid))
        {
            Class *supercl;
            ClassID superclid;

            /* Cached classes do not own library opens. Expunge checks
               references, objects and subclasses before reclaiming them. */
            if (strcmp(builtins[i]->supername, ROOTCLASS) == 0)
            {
                superclid = ROOTCLASS;
                supercl = NULL;
            }
            else
            {
                superclid = NULL;
                supercl = MUI_GetClass(builtins[i]->supername);

                if (!supercl)
                    break;
            }

            cl = zune_make_class(builtins[i]->name, superclid, supercl,
                builtins[i]->datasize);
            /* MakeClass owns the subclass link on success. The temporary
               lookup reference is no longer needed, including on failure. */
            if (supercl)
                MUI_FreeClass(supercl);
            if (cl)
            {
#if defined(__MAXON__) || defined(__amigaos4__)
                cl->cl_Dispatcher.h_Entry = builtins[i]->dispatcher;
#else
#ifdef __AROS__
                cl->cl_Dispatcher.h_Entry = (HOOKFUNC) metaDispatcher;
#else
                cl->cl_Dispatcher.h_Entry = (HOOKFUNC) builtinDispatcher;
#endif
                cl->cl_Dispatcher.h_SubEntry = builtins[i]->dispatcher;
#endif
                /* Use this as a reference counter */
                cl->cl_Dispatcher.h_Data = MUIMasterBase;
                cl->cl_UserData = 0;
            }

            break;
        }
    }

    return cl;
}

/* Whether ID names a class built into the library */
BOOL ZUNE_IsBuiltinClass(CONST_STRPTR id)
{
    int i;

    for (i = 0; id && i < sizeof(builtins) / sizeof(builtins[0]); i++)
        if (!strcmp(builtins[i]->name, id))
            return TRUE;
    return FALSE;
}

Class *ZUNE_GetBuiltinClass(CONST_STRPTR id, struct Library *base)
{
    Class *cl;
    if (!id || !*id) return NULL;
    /* Cache hits need no semaphore: the class list only changes under
     * the semaphore inside Forbid (ZUNE_AddBuiltinClass, expunge), so a
     * Forbid section sees a consistent cache entry and reference count.
     * Two semaphore operations per object (here and in MUI_FreeClass)
     * would be a visible share of tree creation. */
    Forbid();
    cl = MUIMB(base)->BuiltinClassCache[((UBYTE)id[0] ^ (UBYTE)id[1]) & 31];
    if (cl && (cl->cl_ID == id || !strcmp(cl->cl_ID, id)))
    {
        ++cl->cl_UserData;
        Permit();
        return cl;
    }
    Permit();
    ObtainSemaphore(&MUIMB(base)->ZuneSemaphore);
    cl = ZUNE_FindBuiltinClass(id, base);
    if (!cl) {
        cl = ZUNE_MakeBuiltinClass(id, base);
        if (cl) ZUNE_AddBuiltinClass(cl, base);
    }
    if (cl)
    {
        MUIMB(base)->BuiltinClassCache[((UBYTE)id[0] ^ (UBYTE)id[1]) & 31] = cl;
        ++cl->cl_UserData;
    }
    ReleaseSemaphore(&MUIMB(base)->ZuneSemaphore);
    return cl;
}

/* Reclaim cached classes only at expunge, never from disposal callbacks.
 * Classes enter the list after their superclasses, so walk backwards.
 * Keep the library resident if any reference, object or subclass survives.
 */
BOOL ZUNE_FreeBuiltinClasses(struct Library *mb)
{
    struct MUIMasterBase_intern *base = (struct MUIMasterBase_intern *)mb;
    struct MinNode *node, *previous;
    BOOL empty;

    /* Expunge runs under Exec's Forbid. Do not wait and allow another
       task to reopen the library after LibExpunge checked its open count. */
    if (!AttemptSemaphore(&base->ZuneSemaphore))
        return FALSE;
    /* Some classes can be freed even if expunge later finds a live class.
       Drop all borrowed cache entries before walking the ownership list. */
    memset(base->BuiltinClassCache, 0, sizeof(base->BuiltinClassCache));
    node = base->BuiltinClasses.mlh_TailPred;
    while (node->mln_Pred)
    {
        Class *cl = (Class *)node;

        previous = node->mln_Pred;
        if (!cl->cl_UserData && !cl->cl_ObjectCount && !cl->cl_SubclassCount)
        {
            ZUNE_RemoveBuiltinClass(cl, mb);
            if (!FreeClass(cl))
            {
                /* Keep a refused class reachable in its original position. */
                Insert((struct List *)&base->BuiltinClasses,
                    (struct Node *)cl, (struct Node *)previous);
                cl->cl_Flags |= CLF_INLIST;
            }
        }
        node = previous;
    }
    empty = base->BuiltinClasses.mlh_Head->mln_Succ == NULL;
    ReleaseSemaphore(&base->ZuneSemaphore);
    return empty;
}

/*
 * metaDispatcher - puts h_Data in A6 and calls real dispatcher
 */

#ifdef __AROS__
AROS_UFH3(IPTR, metaDispatcher,
    AROS_UFHA(struct IClass *, cl, A0),
    AROS_UFHA(Object *, obj, A2),
    AROS_UFHA(Msg, msg, A1))
{
    AROS_USERFUNC_INIT

    return AROS_UFC4(IPTR, cl->cl_Dispatcher.h_SubEntry,
        AROS_UFPA(Class *, cl, A0),
        AROS_UFPA(Object *, obj, A2),
        AROS_UFPA(Msg, msg, A1),
        AROS_UFPA(APTR, cl->cl_Dispatcher.h_Data, A6));

    AROS_USERFUNC_EXIT
}

#else
IPTR metaDispatcher(Class *cl __asm("a0"), Object *obj __asm("a2"),
    Msg msg __asm("a1"))
{
    typedef IPTR (*Dispatcher)(Class * __asm("a0"),
        Object * __asm("a2"), Msg __asm("a1"), APTR __asm("a6"));
    Dispatcher dispatch = (Dispatcher)cl->cl_Dispatcher.h_SubEntry;
    return dispatch(cl, obj, msg, cl->cl_Dispatcher.h_Data);
}
#endif
