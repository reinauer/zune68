/*
    Copyright  2002-2026, The AROS Development Team.
    All rights reserved.

*/

#include <string.h>
#include <stdio.h>

#include <exec/memory.h>

#include <libraries/asl.h>
#include <libraries/gadtools.h>
#include <libraries/mui.h>
#include <prefs/prefhdr.h>

#include <clib/alib_protos.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/utility.h>
#include <proto/iffparse.h>
#include <proto/muimaster.h>

#include <zune/prefswindow.h>

#include "systemp.h"
#include "buttonsp.h"
#include "groupsp.h"
#include "windowp.h"
#include "cyclesp.h"
#include "slidersp.h"
#include "scrollbarsp.h"
#include "listviewsp.h"
#include "stringsp.h"
#include "specialp.h"
#include "navigationp.h"
#include "framesp.h"
#include "zunestuff.h"
#include "mui38import.h"

#define DEBUG 0
#include <aros/debug.h>

/************************************************************************/

#ifndef MAXFILENAMELENGTH
#define MAXFILENAMELENGTH 255
#endif

/************************************************************************/

#define MCC_Query(which) ({ \
    register struct Library *base __asm("a6") = mcclib; \
    register ULONG result __asm("d0") = (which); \
    __asm volatile("jsr a6@(-30:W)" : "+r"(result) : "r"(base) \
        : "d1", "a0", "a1", "cc", "memory"); \
    (struct MUI_CustomClass *)result; \
})


#define ZUNEVERSION "$VER: Zune 0.2 (22.02.2006) AROS Dev Team"

ULONG __stack = 65536;
struct Library *MUIMasterBase, *LocaleBase, *MUIScreenBase;
APTR *appaddr;
static int open_libs(void)
{
    MUIMasterBase = OpenLibrary("muimaster.library", 19);
    if (!MUIMasterBase) return 0;
    LocaleBase = OpenLibrary("locale.library", 38);
    MUIScreenBase = OpenLibrary("muiscreen.library", 0);
    return LocaleBase != NULL;
}
static void close_libs(void)
{
    if (MUIScreenBase) CloseLibrary(MUIScreenBase);
    if (LocaleBase) CloseLibrary(LocaleBase);
    if (MUIMasterBase) CloseLibrary(MUIMasterBase);
}


struct TagItem prefstags[] =
        {
        { ASLFR_DoPatterns,         (IPTR)TRUE       },
        { ASLFR_InitialPattern,     (IPTR)"#?.prefs" },
        { TAG_DONE,                 0                },
        };

/************************************************************************/

void load_prefs(CONST_STRPTR name);
void save_prefs(CONST_STRPTR name, BOOL envarc);
void test_prefs(void);
void main_open_menu(void);
void main_saveas_menu(void);
void main_import_menu(void);
void restore_prefs(CONST_STRPTR name);
static void load_mcp(struct page_entry *p);

/************************************************************************/


static struct Hook main_open_menu_hook;
static struct Hook main_saveas_menu_hook;
static struct Hook main_import_menu_hook;
static struct Hook main_page_active_hook;
static struct Hook page_display_hook;

static Object *app;
static Object *open_menuitem;
static Object *append_menuitem;
static Object *saveas_menuitem;
static Object *import_menuitem;
static Object *aboutzune_menuitem;
static Object *quit_menuitem;
static Object *LastSavedConfigdata = NULL;
/* Only Test (including file import) changes the application's live prefs. */
static BOOL LiveTestActive = FALSE;
static STRPTR appname = NULL;

static Object *main_wnd;
static Object *main_page_list;
static Object *main_page_group; /* contains the selelected group */
static Object *main_page_group_displayed; /* The current displayed group */
static Object *main_page_space; /* a space object */

char titlebuf[255];

void close_classes(void)
{
    delete_prefswindow_class();
    delete_listview_class();
}

int open_classes(void)
{
    if ((ClassListview_CLASS = create_listview_class()) != NULL)
    {
        if ((ClassPrefsWindow_CLASS = create_prefswindow_class()) != NULL)
            return 1;
    }

    close_classes();
    return 0;
}


#define MAX_PAGE_ENTRIES 100

/* the name field is set in init_gui() */
struct page_entry main_page_entries[MAX_PAGE_ENTRIES + 1] =
{
/*  {"Info", NULL, NULL, NULL, NULL, NULL}, */
    { "",   NULL, NULL, NULL, NULL, &_MUIP_System_desc     },
    { "",   NULL, NULL, NULL, NULL, &_MUIP_Windows_desc    },
    { "",   NULL, NULL, NULL, NULL, &_MUIP_Groups_desc     },
    { "",   NULL, NULL, NULL, NULL, &_MUIP_Buttons_desc    },
    { "",   NULL, NULL, NULL, NULL, &_MUIP_Cycles_desc     },
    { "",   NULL, NULL, NULL, NULL, &_MUIP_Sliders_desc    },
    { "",   NULL, NULL, NULL, NULL, &_MUIP_Scrollbars_desc },
    { "",   NULL, NULL, NULL, NULL, &_MUIP_Listviews_desc  },
    { "",   NULL, NULL, NULL, NULL, &_MUIP_Strings_desc    },
    { "",   NULL, NULL, NULL, NULL, &_MUIP_Navigation_desc },
    { "",   NULL, NULL, NULL, NULL, &_MUIP_Special_desc    },
    { "",   NULL, NULL, NULL, NULL, &_MUIP_Frames_desc     },
    { NULL, NULL, NULL, NULL, NULL, NULL                   },
};

struct MUI_CustomClass *create_class(const struct __MUIBuiltinClass *desc)
{
    return MUI_CreateCustomClass(NULL,MUIC_Settingsgroup,NULL,desc->datasize,desc->dispatcher);
}


/****************************************************************
 The display function for the page listview
*****************************************************************/
static void main_page_list_display(struct Hook *h, char **strings, struct page_entry *entry)
{
    if (entry)
    {
        sprintf(entry->mcp_imagespec, "\33O[%p]", (void *)entry->mcp_listimage);
        *strings++ = entry->mcp_imagespec;
        *strings   = entry->name;
    }
}


/****************************************************************
 A new entry has been selected
*****************************************************************/
void main_page_active(void)
{
    int new_active = XGET(main_page_list,MUIA_List_Active);
    Object *new_group;

    if (new_active == -1)
        new_group = main_page_space;
    else
    {
        struct page_entry *p = &main_page_entries[new_active];

        if (!p->group && p->mcp_drawer)
            load_mcp(p);
        new_group = p->group;
        if (!new_group)
            new_group = main_page_space;
    }

    if (new_group == main_page_group_displayed)
        return;

    DoMethod(main_page_group, MUIM_Group_InitChange);
    DoMethod(main_page_group, OM_REMMEMBER, (IPTR)main_page_group_displayed);
    DoMethod(main_page_group, OM_ADDMEMBER, (IPTR)new_group);
    DoMethod(main_page_group, MUIM_Group_ExitChange);
    main_page_group_displayed = new_group;
}

/****************************************************************
 Look for MCPs. Only their names are noted: load_mcp() opens one
 when its page is first shown.
*****************************************************************/
static BOOL known_mcp(CONST_STRPTR name)
{
    struct page_entry *entry;

    for (entry = main_page_entries; entry->name; entry++)
    {
        if (!entry->desc && Stricmp(entry->name, name) == 0)
            return TRUE;
    }
    return FALSE;
}

void find_mcps(void)
{
    static CONST_STRPTR const drawers[] =
    {
        "Zune/",
        "Classes/Zune/",
        "MUI/",
        NULL,
    };
    CONST_STRPTR const *drawer;
    struct DevProc *dp = NULL;
    struct page_entry *pe;
    WORD   num_page_entries = 0;
    BPTR olddir;
    
    for(pe = main_page_entries; pe->name; pe++)
    {
        num_page_entries++;
    }
    
    olddir = CurrentDir(BNULL);
    
    while((dp = GetDeviceProc("LIBS:", dp)))
    {
        CurrentDir(dp->dvp_Lock);
        
        for(drawer = drawers; *drawer; drawer++)
        {
            struct AnchorPath *ap;
            LONG               match;
            char               pattern[24];
            
            ap = (struct AnchorPath *)AllocVec(sizeof(struct AnchorPath) + 256, MEMF_CLEAR);
            if (ap)
            {
                ap->ap_Strlen = 256;
                snprintf(pattern, sizeof(pattern), "%s#?.mcp", *drawer);
                
                for(match = MatchFirst((STRPTR)pattern, ap);
                    match == 0;
                    match = MatchNext(ap))
                {
                    /* The page is named after its file, without ".mcp" */
                    CONST_STRPTR file = FilePart(ap->ap_Buf);
                    LONG len = strlen(file) - 4;
                    
                    if (num_page_entries < MAX_PAGE_ENTRIES &&
                        ap->ap_Info.fib_DirEntryType < 0 &&
                        len > 0 && len < sizeof(pe->mcp_namebuffer))
                    {
                        memcpy(pe->mcp_namebuffer, file, len);
                        pe->mcp_namebuffer[len] = '\0';

                        if (!known_mcp(pe->mcp_namebuffer))
                        {
                            pe->name = pe->mcp_namebuffer;
                            pe->mcp_drawer = *drawer;
                            
                            pe++;
                            num_page_entries++;
                        }
                    }
                    
                } /* for(match = ... */
                
                MatchEnd(ap);
                
                FreeVec(ap);
                
            } /* if (ap) */
            
        } /* for(drawer = drawers; *drawer; drawer++) */
        
        if (!(dp->dvp_Flags & DVPF_ASSIGN)) break;
        
    } /* while((dp = GetDeviceProc("LIBS:", dp))) */
    
    FreeDeviceProc(dp);
    
    CurrentDir(olddir);
}

/****************************************************************
 Open the library of an external page and create the page.
 This runs the class's own code, which can open requesters or
 fail in the class, so it happens for the page that is shown and
 not for every class at start-up. MUI does the same.
*****************************************************************/
static void load_mcp(struct page_entry *p)
{
    char path[MAXFILENAMELENGTH + 24];
    struct Library *mcclib;
    struct MUI_CustomClass *mcp;
    Object *configdata;

    snprintf(path, sizeof(path), "%s%s.mcp", p->mcp_drawer, p->name);
    p->mcp_drawer = NULL;   /* a class that does not open is not tried again */

    set(app, MUIA_Application_Sleep, TRUE);

    if ((mcclib = OpenLibrary(path, 0)))
    {
        if ((mcp = MCC_Query(1)) && mcp->mcc_Class &&
            (p->group = NewObject(mcp->mcc_Class, NULL, TAG_DONE)))
        {
            p->cl = mcp;
            p->mcp_library = mcclib;

            if ((p->mcp_icon = (Object *)MCC_Query(2))) /* Get MCP image */
            {
                p->mcp_listimage = (APTR)DoMethod(main_page_list,
                    MUIM_List_CreateImage, (IPTR)p->mcp_icon, 0);
                DoMethod(main_page_list, MUIM_List_Redraw,
                         MUIV_List_Redraw_Active);
            }

            /* The settings in use: as saved, or as tested since */
            configdata = MUI_NewObject(MUIC_Configdata,
                                       MUIA_Configdata_ApplicationBase, (IPTR)appname,
                                       TAG_DONE);
            if (configdata != NULL)
            {
                DoMethod(p->group, MUIM_Settingsgroup_ConfigToGadgets,
                         (IPTR)configdata);
                MUI_DisposeObject(configdata);
            }
        }
        else
            CloseLibrary(mcclib);
    }

    set(app, MUIA_Application_Sleep, FALSE);
}

/****************************************************************
 Deallocates all gui resources
*****************************************************************/
void deinit_gui(void)
{
    int i;

    if (app)
        MUI_DisposeObject(app);

    for (i = 0; main_page_entries[i].name; i++)
    {
        if ((main_page_entries[i].group != NULL) &&
            (main_page_entries[i].group != main_page_group_displayed))
        {
            DisposeObject(main_page_entries[i].group);
        }

        if (main_page_entries[i].mcp_library)
        {
            main_page_entries[i].cl = NULL; /* Prevent MUI_DeleteCustomClass call below */
           
            if ((main_page_entries[i].group == NULL) ||
                (main_page_entries[i].group != main_page_group_displayed))
            {
                /* Only close library if main_page_group_displayed is not this page,
                   because in that case the object got automatically killed through
                   MUI_DisposeObject(app) which also does the CloseLibrary()!! */
                   
                CloseLibrary(main_page_entries[i].mcp_library);
                main_page_entries[i].mcp_library = NULL;
            }
        }
        
        main_page_entries[i].group = NULL;
        
        if (main_page_entries[i].cl != NULL)
        {
            MUI_DeleteCustomClass(main_page_entries[i].cl);
            main_page_entries[i].cl = NULL;
        }
        /* Dispose the icons which were created by MUI_Query for extenal classes
           and xxxclass_get_icon() for internal classes */
        DisposeObject(main_page_entries[i].mcp_icon);
    }

    if (main_page_group_displayed != main_page_space)
        MUI_DisposeObject(main_page_space);
}

/****************************************************************
 Allocate resources for gui
*****************************************************************/
int init_gui(void)
{
    STRPTR wintitle;
    
    main_page_entries[ 0].name = (char *)_(MSG_DSC_SYSTEM);
    main_page_entries[ 0].mcp_icon = systemclass_get_icon();
    main_page_entries[ 1].name = (char *)_(MSG_DSC_WINDOWS);
    main_page_entries[ 1].mcp_icon = windowsclass_get_icon();
    main_page_entries[ 2].name = (char *)_(MSG_DSC_GROUPS);
    main_page_entries[ 2].mcp_icon = groupsclass_get_icon();
    main_page_entries[ 3].name = (char *)_(MSG_DSC_BUTTONS);
    main_page_entries[ 3].mcp_icon = buttonsclass_get_icon();
    main_page_entries[ 4].name = (char *)_(MSG_DSC_CYCLES);
    main_page_entries[ 4].mcp_icon = cyclesclass_get_icon();
    main_page_entries[ 5].name = (char *)_(MSG_DSC_SLIDERS);
    main_page_entries[ 5].mcp_icon = slidersclass_get_icon();
    main_page_entries[ 6].name = (char *)_(MSG_DSC_SCROLLBARS);
    main_page_entries[ 6].mcp_icon = scrollbarsclass_get_icon();
    main_page_entries[ 7].name = (char *)_(MSG_DSC_LISTVIEWS);
    main_page_entries[ 7].mcp_icon = listviewsclass_get_icon();
    main_page_entries[ 8].name = (char *)_(MSG_DSC_STRINGS);
    main_page_entries[ 8].mcp_icon = stringsclass_get_icon();
    main_page_entries[ 9].name = (char *)_(MSG_DSC_NAVIGATION);
    main_page_entries[ 9].mcp_icon = navigationclass_get_icon();
    main_page_entries[10].name = (char *)_(MSG_DSC_SPECIAL);
    main_page_entries[10].mcp_icon = specialclass_get_icon();
    main_page_entries[11].name = (char *)_(MSG_DSC_FRAMES);
    main_page_entries[11].mcp_icon = framesclass_get_icon();

    main_open_menu_hook.h_Entry = HookEntry;
    main_open_menu_hook.h_SubEntry = (HOOKFUNC)main_open_menu;

    main_saveas_menu_hook.h_Entry = HookEntry;
    main_saveas_menu_hook.h_SubEntry = (HOOKFUNC)main_saveas_menu;
    main_import_menu_hook.h_Entry = HookEntry;
    main_import_menu_hook.h_SubEntry = (HOOKFUNC)main_import_menu;

    main_page_active_hook.h_Entry = HookEntry;
    main_page_active_hook.h_SubEntry = (HOOKFUNC)main_page_active;

    page_display_hook.h_Entry = HookEntry;
    page_display_hook.h_SubEntry = (APTR)main_page_list_display;

    if (!strcmp(appname, "global"))
        wintitle = (STRPTR) _(MSG_WINTITLE1);
    else
    {
        snprintf(titlebuf, 255, _(MSG_WINTITLE2), appname);
        wintitle = titlebuf;
    }

    app = ApplicationObject,
        MUIA_Application_Title, (IPTR) "Zune",
        MUIA_Application_Version, (IPTR) ZUNEVERSION,
        MUIA_Application_Copyright, (IPTR) " 2006, The AROS Development Team",
        MUIA_Application_Description, wintitle,
        MUIA_Application_SingleTask, TRUE,
        MUIA_Application_Base, "ZUNEPREF",
        MUIA_Application_Menustrip, MenustripObject,
            MUIA_Family_Child, MenuObject,
                MUIA_Menu_Title, _(MSG_MEN_PROJECT),
                MUIA_Family_Child, open_menuitem = MenuitemObject,
                    MUIA_Menuitem_Title, _(MSG_MEN_OPEN), MUIA_Menuitem_Shortcut, _(MSG_MEN_OPEN_SC),
                End,
                MUIA_Family_Child, append_menuitem = MenuitemObject, MUIA_Menuitem_Title, _(MSG_MEN_APPEND), End,
                MUIA_Family_Child, saveas_menuitem = MenuitemObject,
                    MUIA_Menuitem_Title, _(MSG_MEN_SAVEAS), MUIA_Menuitem_Shortcut, _(MSG_MEN_SAVEAS_SC),
                End,
                MUIA_Family_Child, import_menuitem = MenuitemObject,
                    MUIA_Menuitem_Title, "Import MUI 3.8 settings...",
                End,
                MUIA_Family_Child, MenuitemObject, MUIA_Menuitem_Title, NM_BARLABEL, End,
                MUIA_Family_Child, aboutzune_menuitem = MenuitemObject,
                    MUIA_Menuitem_Title, _(MSG_MEN_ABOUT), MUIA_Menuitem_Shortcut, _(MSG_MEN_ABOUT_SC),
                End,
                MUIA_Family_Child, MenuitemObject, MUIA_Menuitem_Title, NM_BARLABEL, End,
                MUIA_Family_Child, quit_menuitem = MenuitemObject,
                    MUIA_Menuitem_Title, _(MSG_MEN_QUIT), MUIA_Menuitem_Shortcut, _(MSG_MEN_QUIT_SC),
                End,
            End,
        End,
        SubWindow, main_wnd = NewObject(ClassPrefsWindow_CLASS->mcc_Class, NULL,
            MUIA_Window_Title, (IPTR)wintitle,
            MUIA_Window_Activate, TRUE,
            MUIA_Window_ID, MAKE_ID('Z','W','I','N'),

            WindowContents, VGroup,
                MUIA_Group_VertSpacing, 10,
                Child, HGroup,
                  Child, VGroup,
                    Child, (NewObject(ClassListview_CLASS->mcc_Class, NULL,
                        MUIA_CycleChain, 1,
                        MUIA_Listview_List, main_page_list = ListObject,
                            InputListFrame,
                            MUIA_List_AdjustWidth, TRUE,
                            MUIA_List_Format, ",",
                            MUIA_List_DisplayHook, &page_display_hook,
                            End,
                        TAG_DONE)),
                    Child, HGroup,
                        Child, MUI_NewObject(MUIC_Popframe,
                                             MUIA_FixHeight, 20,
                                             MUIA_Window_Title, (IPTR) _(MSG_FRAME_CLIPBOARD),
                                             TAG_DONE),
                        Child, MUI_NewObject(MUIC_Popimage,
                                             MUIA_FixHeight, 20,
                                             MUIA_Imageadjust_Type, MUIV_Imageadjust_Type_All,
                                             MUIA_Window_Title, (IPTR) _(MSG_IMAGE_CLIPBOARD),
                                             TAG_DONE),
                        End, /* HGroup */
                    End,
                    Child, VGroup,
                        TextFrame,
                        InnerSpacing(6,6),
                        MUIA_Background, MUII_PageBack,
                        Child, main_page_group = VGroup,
                            Child, main_page_group_displayed = main_page_space = HVSpace,
                            End,
                        End,
                    End,
                End,
            End,
        End;

    if (app)
    {
        int i;

        DoMethod(quit_menuitem, MUIM_Notify, MUIA_Menuitem_Trigger,
                 MUIV_EveryTime, (IPTR)main_wnd, 1,
                 MUIM_PrefsWindow_Cancel);
        DoMethod(open_menuitem, MUIM_Notify, MUIA_Menuitem_Trigger,
                 MUIV_EveryTime, (IPTR)app, 2, MUIM_CallHook,
                 (IPTR)&main_open_menu_hook);
        DoMethod(saveas_menuitem, MUIM_Notify, MUIA_Menuitem_Trigger,
                 MUIV_EveryTime, (IPTR)app, 2, MUIM_CallHook,
                 (IPTR)&main_saveas_menu_hook);
        DoMethod(import_menuitem, MUIM_Notify, MUIA_Menuitem_Trigger,
                 MUIV_EveryTime, (IPTR)app, 2, MUIM_CallHook,
                 (IPTR)&main_import_menu_hook);
        DoMethod(aboutzune_menuitem, MUIM_Notify, MUIA_Menuitem_Trigger,
                 MUIV_EveryTime, (IPTR)app, 2, MUIM_Application_AboutMUI,
                 (IPTR)main_wnd);

        for (i = 0; main_page_entries[i].name != NULL; i++)
        {
            struct page_entry *p = &main_page_entries[i];

            /* An external page is created when it is first shown */
            if (p->desc)
            {
                if (!p->cl) p->cl = create_class(p->desc);

                if (!(p->cl && (p->group = NewObject(p->cl->mcc_Class, NULL, TAG_DONE))))
                {
                    deinit_gui();
                    return 0;
                }
            }

            DoMethod(main_page_list, MUIM_List_InsertSingle, (IPTR)p,
                     MUIV_List_Insert_Bottom);
        }

        DoMethod(main_page_list, MUIM_Notify, MUIA_List_Active, MUIV_EveryTime,
                 (IPTR)app, 3, MUIM_CallHook, (IPTR)&main_page_active_hook);

        /* Activate first entry */
        set(main_page_list,MUIA_List_Active,0);

        return 1;
    }
    return 0;
}

/****************************************************************
 Load the given prefs
*****************************************************************/
void load_prefs(CONST_STRPTR name)
{
    Object *configdata;

    configdata = MUI_NewObject(MUIC_Configdata,
                               MUIA_Configdata_ApplicationBase, (IPTR)name,
                               TAG_DONE);
    if (configdata != NULL)
    {
        int i;

/*      D(bug("zune::load_prefs: created configdata %p\n", configdata)); */
        LastSavedConfigdata = configdata;
        LiveTestActive = FALSE;

        /* Call MUIM_Settingsgroup_ConfigToGadgets for every group */
        for (i=0;main_page_entries[i].name;i++)
        {
            struct page_entry *p = &main_page_entries[i];
            if (p->group)
                DoMethod(p->group, MUIM_Settingsgroup_ConfigToGadgets,
                         (IPTR)configdata);
        }

/*      D(bug("zune::save_prefs: disposed configdata %p\n", configdata)); */
    }
}

/* write prefs to env: */
void test_prefs(void)
{
    Object *cfg;

    /* Configdata_Save has no success result. Conservatively remember the
     * write attempt so Cancel can restore even after a partial write. */
    LiveTestActive = TRUE;
    save_prefs(appname, FALSE);
/*      load_prefs(); */
    cfg = MUI_NewObject(MUIC_Configdata, MUIA_Configdata_Application, (IPTR)app, TAG_DONE);
    set(app, MUIA_Application_Configdata, (IPTR)cfg);
}

void restore_prefs(CONST_STRPTR name)
{
    Object *cfg;
    char buf[255];
    int i;

    if (!LastSavedConfigdata)
        return;

    /* Restore the preferences which were active when the window opened. */
    for (i = 0; main_page_entries[i].name; i++)
    {
        struct page_entry *p = &main_page_entries[i];

        if (p->group)
            DoMethod(p->group, MUIM_Settingsgroup_ConfigToGadgets,
                     (IPTR)LastSavedConfigdata);
    }

    /* Revert still resets edited gadgets. Untested edits never reached
     * ENV, so writing here would needlessly reopen the target's windows. */
    if (!LiveTestActive)
        return;

    snprintf(buf, 255, "ENV:zune/%s.prefs", name);
    DoMethod(LastSavedConfigdata, MUIM_Configdata_Save, (IPTR)buf);
    LiveTestActive = FALSE;

    /*
     * MUIA_Application_Configdata transfers ownership to Application,
     * therefore never pass LastSavedConfigdata itself here.
     */
    cfg = MUI_NewObject(MUIC_Configdata,
                        MUIA_Configdata_Application, (IPTR)app,
                        TAG_DONE);
    if (cfg)
        set(app, MUIA_Application_Configdata, (IPTR)cfg);
}


void main_test_pressed(void)
{
    test_prefs();
}

void main_revert_pressed(void)
{
    restore_prefs(appname);
}

void main_save_pressed(void)
{
    save_prefs(appname, TRUE);
    SystemP_SaveMUIVersion(TRUE);
    DoMethod(app, MUIM_Application_ReturnID, MUIV_Application_ReturnID_Quit);
}

void main_use_pressed(void)
{
    save_prefs(appname, FALSE);
    SystemP_SaveMUIVersion(FALSE);
    DoMethod(app, MUIM_Application_ReturnID, MUIV_Application_ReturnID_Quit);
}

void main_cancel_pressed(void)
{
    restore_prefs(appname);
    DoMethod(app, MUIM_Application_ReturnID, MUIV_Application_ReturnID_Quit);
}


/****************************************************************
 open given prefs file from menue
*****************************************************************/

/* Show a Configdata object's settings in every page and test them (Save
 * or Use keeps them, Cancel goes back) */
static void show_configdata(Object *configdata)
{
    char buf[255];
    int i;

    /* Call MUIM_Settingsgroup_ConfigToGadgets for every group */
    for (i=0;main_page_entries[i].name;i++)
    {
        struct page_entry *p = &main_page_entries[i];

        if (p->group) DoMethod(p->group, MUIM_Settingsgroup_ConfigToGadgets, (IPTR)configdata);
    }

    /* Pages not loaded yet have no gadgets: they take the settings from
     * ENV when they are shown, and saving starts from ENV too */
    snprintf(buf, 255, "ENV:zune/%s.prefs", appname);
    DoMethod(configdata, MUIM_Configdata_Save, (IPTR)buf);

    /* activate prefs in test mode */
    test_prefs();
}

void main_open_menu(void)
{
    static char dirpart[500]="ENVARC:Zune",filepart[500],filename[1000];

    if (aslfilerequest ("Load a Zune Prefs File", (char *)&dirpart, (char *)&filepart, (char *)&filename, prefstags))
    {
        Object *configdata;

        configdata = MUI_NewObject(MUIC_Configdata,
                     MUIA_Configdata_ApplicationBase,appname,
                     TAG_DONE);

        if (configdata != NULL)
        {
            DoMethod(configdata, MUIM_Configdata_Load,filename);
            show_configdata(configdata);
            MUI_DisposeObject(configdata);
        }
    }
}

/****************************************************************
 Import a MUI 3.8 settings file (MUI's files are only read). The
 file's settings are shown and tested as Open does. MUI 3.8's global
 file imported into the global settings also brings along every
 program's own MUI 3.8 file from its drawer that Zune has none of.
*****************************************************************/

static void import_file(CONST_STRPTR filename)
{
    Object *configdata;
    LONG programs = -1;
    BOOL ok = FALSE;

    configdata = MUI_NewObject(MUIC_Configdata,
                 MUIA_Configdata_ApplicationBase, appname,
                 TAG_DONE);
    if (configdata != NULL)
    {
        if ((ok = mui38_load(filename, configdata)))
            show_configdata(configdata);
        MUI_DisposeObject(configdata);
    }
    if (ok && !strcmp(appname, "global")
        && mui38_is_global_name(FilePart((STRPTR)filename)))
    {
        char drawer[300];

        snprintf(drawer, sizeof(drawer), "%.*s",
                 (int)(PathPart((STRPTR)filename) - (STRPTR)filename), filename);
        programs = mui38_import_programs(drawer);
    }

    if (!ok)
        MUI_Request(app, main_wnd, 0, "Zune", "*_OK",
                    "%s\ncould not be read as a MUI settings file.",
                    (IPTR)filename);
    else if (programs >= 0)
        MUI_Request(app, main_wnd, 0, "Zune", "*_OK",
                    "MUI 3.8's settings are shown and in use for a test:\n"
                    "Save or Use keeps them, Cancel goes back.\n"
                    "Programs' own MUI 3.8 settings copied: %ld.", programs);
}

void main_import_menu(void)
{
    static char dirpart[500]=MUI38_DRAWER,filepart[500],filename[1000];

    if (aslfilerequest ("Import MUI 3.8 settings", (char *)&dirpart, (char *)&filepart, (char *)&filename, prefstags))
        import_file(filename);
}

/****************************************************************
 Saves the done prefs
*****************************************************************/
void save_prefs(CONST_STRPTR name, BOOL envarc)
{
    Object *configdata;

    configdata = MUI_NewObject(MUIC_Configdata,
                    //MUIA_Configdata_ApplicationBase, name,
                               MUIA_Configdata_Application,appaddr,
                               TAG_DONE);
    if (configdata != NULL)
    {
        int i;
        char buf[255];

/*      D(bug("zune::save_prefs: created configdata %p\n", configdata)); */

        /* Call MUIM_Settingsgroup_GadgetsToConfig for every group */
        for (i=0;main_page_entries[i].name;i++)
        {
            struct page_entry *p = &main_page_entries[i];
            if (p->group)
                DoMethod(p->group, MUIM_Settingsgroup_GadgetsToConfig,
                         (IPTR)configdata);
        }

        if (envarc)
        {
            snprintf(buf, 255, "ENVARC:zune/%s.prefs", name);
            DoMethod(configdata, MUIM_Configdata_Save, (IPTR)buf);
        }
        snprintf(buf, 255, "ENV:zune/%s.prefs", name);
        DoMethod(configdata, MUIM_Configdata_Save, (IPTR)buf);

        MUI_DisposeObject(configdata);
/*      D(bug("zune::save_prefs: disposed configdata %p\n", configdata)); */
    }
}


/****************************************************************
 SaveAS the done prefs from menu
*****************************************************************/

void main_saveas_menu(void)
{
    static char dirpart[500]="ENVARC:Zune",filepart[500],filename[1000];

    if (aslfilerequest("Save a Zune Prefs File", (char *)&dirpart, (char *)&filepart, (char *)&filename, prefstags))
    {
        Object *configdata;

        /* The settings in use, as Save starts from: pages not loaded
         * yet keep them */
        configdata = MUI_NewObject(MUIC_Configdata,
                     MUIA_Configdata_Application, appaddr,
                     TAG_DONE);

        /* check for ".prefs" suffix in filename, add if not existing */
        if ( !strstr( filename, ".prefs") ) strcat(filename, ".prefs");

        if (configdata != NULL)
        {
            int i;

            /*      D(bug("zune::save_prefs: created configdata %p\n", configdata)); */

            /* Call MUIM_Settingsgroup_GadgetsToConfig for every group */
            for (i=0;main_page_entries[i].name;i++)
            {
                struct page_entry *p = &main_page_entries[i];
        
                if (p->group) DoMethod(p->group, MUIM_Settingsgroup_GadgetsToConfig, (IPTR)configdata);
            }

            DoMethod(configdata, MUIM_Configdata_Save, filename);

            MUI_DisposeObject(configdata);
            /*      D(bug("zune::save_prefs: disposed configdata %p\n", configdata)); */
        }

    }

}


/****************************************************************
 The message loop
*****************************************************************/
void loop(void)
{
    ULONG sigs = 0;

    while((LONG) DoMethod(app, MUIM_Application_NewInput, (IPTR)&sigs)
          != MUIV_Application_ReturnID_Quit)
    {
        if (sigs)
        {
            sigs = Wait(sigs | SIGBREAKF_CTRL_C | SIGBREAKF_CTRL_D);
            if (sigs & SIGBREAKF_CTRL_C) break;
            if (sigs & SIGBREAKF_CTRL_D) break;
        }
    }
}

/****************************************************************
 The main entry point
*****************************************************************/

int main(void)
{
    BPTR OldDir = BNULL, NewDir;
    int  retval = RETURN_OK;
    struct RDArgs *rda = NULL;
//    APTR *proc=0;
    IPTR args[] = { 0,0 };
    enum { ARG_APPNAME = 0,ARG_APPADDR=1 };

    if (!open_libs()) { close_libs(); return RETURN_FAIL; }
    Locale_Initialize();

    if (Cli())
    {
        rda = ReadArgs("/A,/N", args, NULL);
        appname=(STRPTR)args[ARG_APPNAME];
        appaddr=(APTR)args[ARG_APPADDR];
        if (appaddr)appaddr=*(appaddr);
    }
    else
    {
        appname = 0;
    }

    if (retval == RETURN_OK)
    {
        if (!appname)
            appname = "global";

        if (open_classes())
        {
            find_mcps();
            NewDir = Lock("RAM:", SHARED_LOCK);
            if (NewDir)
                OldDir = CurrentDir(NewDir);
            if (init_gui())
            {
                load_prefs((STRPTR)args[ARG_APPNAME]);
                set(main_wnd, MUIA_Window_Open, TRUE);
                if (XGET(main_wnd,MUIA_Window_Open))
                {
                    char global38[300];

                    /* First run: no Zune settings yet, MUI 3.8's there */
                    if (!strcmp(appname, "global") && mui38_first_run()
                        && mui38_global_file(global38, sizeof(global38))
                        && MUI_Request(app, main_wnd, 0, "Zune",
                                       "_Import|_Not now",
                                       "Zune has no settings yet, and MUI 3.8's\n"
                                       "settings were found. Import them?") == 1)
                        import_file(global38);
                    loop();
                }
                if (LastSavedConfigdata)
                    MUI_DisposeObject(LastSavedConfigdata);
                deinit_gui();
            }
            if (NewDir) {
                CurrentDir(OldDir);
                UnLock(NewDir);
            }
            close_classes();
        }
    }
    
    if (rda) FreeArgs(rda);

    Locale_Deinitialize();
    close_libs();
    return retval;
}
