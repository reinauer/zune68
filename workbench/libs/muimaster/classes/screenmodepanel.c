/* Screen mode selection from the graphics display database, as MUI 5. */
#define MUIMASTER_YES_INLINE_STDARG
#include <string.h>
#include <stdio.h>
#include <libraries/asl.h>
#include <graphics/displayinfo.h>
#include <graphics/modeid.h>
#include <graphics/monitor.h>
#include <clib/alib_protos.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/utility.h>
#include <proto/muimaster.h>
#include "mui.h"
#include "muimaster_intern.h"
#include "support.h"
#include "selectorpanel.h"

/****** Screenmodepanel.mui/MUIC_Screenmodepanel ************
*
*   NAME
*       MUIC_Screenmodepanel
*
*   SUPERCLASS
*       Panel.mui
*
*   DESCRIPTION
*       Selects a screen mode like an ASL screen mode requester, from the
*       ASLSM_ tags it understands: the initial display ID, size, depth,
*       overscan type and autoscroll; DoWidth, DoHeight, DoDepth,
*       DoOverscanType and DoAutoScroll, which show the controls for
*       them; and the mode filters PropertyFlags/PropertyMask, the
*       minimum and maximum width, height and depth, and FilterFunc
*       (called with a ScreenModeRequester holding ASLSM_UserData).
*
*       The list shows the available modes of the display database by
*       name, colors and frequency. Getting and setting the Initial tags
*       reads and changes the selection. A display ID of the default
*       monitor selects the same mode of the PAL or NTSC monitor, and is
*       reported unchanged until the panel is set up; setting 0 leaves the
*       selection, as in MUI 5. Depth, overscan type and autoscroll can be got only
*       while their control is shown. As in MUI 5 the panel has no
*       buttons: double-clicking a mode accepts it during MUIM_Panel_Run,
*       Escape and the close gadget cancel.
*
*/

extern struct Library *MUIMasterBase;
extern struct GfxBase *GfxBase;

#define SM_PICK    1
#define SM_OPEN    2
#define SM_SIZE    3
#define SM_DEFAULT 4
#define SM_DEPTH   5

struct ModeEntry
{
    ULONG id;
    UWORD maxdepth, minwidth, minheight, maxwidth, maxheight;
    WORD textwidth, textheight;     /* text overscan size */
    char name[DISPLAYNAMELEN];
    char colors[12], frequency[24];
};

struct ScreenmodepanelData
{
    Object *list, *width, *height, *depth, *overscan, *autoscroll;
    Object *size_label, *size_group, *depth_label, *overscan_label, *autoscroll_label;
    struct ModeEntry *modes;
    ULONG count, id;
    LONG cur_width, cur_height, cur_depth, min_depth, max_depth;
    BOOL dowidth, doheight, dodepth, dooverscan, doautoscroll;
    struct Hook display;
    char depth_text[32];
    CONST_STRPTR overscan_names[5];
};

static Object *sm_add(Object *parent, Object *child)
{
    if (child)
        DoMethod(parent, OM_ADDMEMBER, child);
    return child;
}

static void sm_action(Object *source, ULONG attr, IPTR value, Object *panel, LONG act)
{
    DoMethod(source, MUIM_Notify, attr, value, panel, 2, MUIM_Zune_PanelAction, act);
}

static Object *sm_label(CONST_STRPTR text)
{
    return MUI_NewObject(MUIC_Text, MUIA_Text_Contents, text,
        MUIA_Text_PreParse, "\33r", MUIA_HorizWeight, 0, TAG_DONE);
}

static Object *sm_number(void)
{
    return MUI_NewObject(MUIC_String, MUIA_Frame, MUIV_Frame_String,
        MUIA_CycleChain, TRUE, MUIA_String_Accept, "0123456789",
        MUIA_String_MaxLen, 6, MUIA_String_Format, MUIV_String_Format_Right,
        MUIA_FixWidthTxt, "000000", TAG_DONE);
}

AROS_UFH3S(IPTR, sm_display,
    AROS_UFHA(struct Hook *, hook, A0),
    AROS_UFHA(STRPTR *, strings, A2),
    AROS_UFHA(struct ModeEntry *, mode, A1))
{
    AROS_USERFUNC_INIT
    if (mode)
    {
        strings[0] = mode->name;
        strings[1] = mode->colors;
        strings[2] = mode->frequency;
    }
    else
    {
        strings[0] = "Mode";
        strings[1] = "Colors";
        strings[2] = "Frequency";
    }
    return 0;
    AROS_USERFUNC_EXIT
}

static BOOL wanted(struct TagItem *tags, struct ModeEntry *m, struct DisplayInfo *disp,
    struct Hook *filter, struct ScreenModeRequester *request)
{
    ULONG flags = GetTagData(ASLSM_PropertyFlags, DIPF_IS_WB, tags);
    ULONG mask = GetTagData(ASLSM_PropertyMask, DIPF_IS_WB, tags);

    if ((disp->PropertyFlags & mask) != (flags & mask))
        return FALSE;
    if (m->maxwidth < GetTagData(ASLSM_MinWidth, 0, tags)
        || m->minwidth > GetTagData(ASLSM_MaxWidth, 0xffff, tags)
        || m->maxheight < GetTagData(ASLSM_MinHeight, 0, tags)
        || m->minheight > GetTagData(ASLSM_MaxHeight, 0xffff, tags)
        || m->maxdepth < GetTagData(ASLSM_MinDepth, 1, tags))
        return FALSE;
    if (filter && !CallHookPkt(filter, request, (APTR)m->id))
        return FALSE;
    return TRUE;
}

/* A name for a mode the database has none for (no monitor driver),
 * from its monitor and nominal size: "PAL:640x256" */
static void name_mode(struct ModeEntry *m, DisplayInfoHandle h, struct DimensionInfo *dims)
{
    struct MonitorInfo mntr;
    char monitor[16] = "";
    ULONG i;

    if (GetDisplayInfoData(h, (UBYTE *)&mntr, sizeof(mntr), DTAG_MNTR, 0)
        && mntr.Mspc && mntr.Mspc->ms_Node.xln_Name)
    {
        const char *src = mntr.Mspc->ms_Node.xln_Name;
        for (i = 0; i < sizeof(monitor) - 1 && src[i] && src[i] != '.'; i++)
            monitor[i] = src[i] >= 'a' && src[i] <= 'z' ? src[i] - 32 : src[i];
        monitor[i] = 0;
    }
    if (!monitor[0])
        snprintf(monitor, sizeof(monitor), "0x%lx", (unsigned long)(m->id & MONITOR_ID_MASK));
    snprintf(m->name, sizeof(m->name), "%s:%dx%d", monitor,
        dims->Nominal.MaxX - dims->Nominal.MinX + 1,
        dims->Nominal.MaxY - dims->Nominal.MinY + 1);
}

/* The available modes of the display database, without the duplicates of
 * the default monitor */
static void build_modes(struct ScreenmodepanelData *d, struct TagItem *tags)
{
    struct Hook *filter = (APTR)GetTagData(ASLSM_FilterFunc, 0, tags);
    struct ScreenModeRequester request;
    ULONG id = INVALID_ID, n = 0, pass;

    memset(&request, 0, sizeof(request));
    request.sm_UserData = (APTR)GetTagData(ASLSM_UserData, 0, tags);
    for (pass = 0; pass < 2; pass++)
    {
        id = INVALID_ID;
        n = 0;
        while ((id = NextDisplayInfo(id)) != INVALID_ID)
        {
            DisplayInfoHandle h;
            struct DisplayInfo disp;
            struct DimensionInfo dims;
            struct NameInfo name;
            struct MonitorInfo mntr;
            struct ModeEntry m;

            if (!(id & MONITOR_ID_MASK) || !(h = FindDisplayInfo(id)))
                continue;
            if (!GetDisplayInfoData(h, (UBYTE *)&disp, sizeof(disp), DTAG_DISP, 0)
                || disp.NotAvailable
                || !GetDisplayInfoData(h, (UBYTE *)&dims, sizeof(dims), DTAG_DIMS, 0))
                continue;
            memset(&m, 0, sizeof(m));
            m.id = id;
            m.maxdepth = dims.MaxDepth;
            m.minwidth = dims.MinRasterWidth;
            m.minheight = dims.MinRasterHeight;
            m.maxwidth = dims.MaxRasterWidth;
            m.maxheight = dims.MaxRasterHeight;
            m.textwidth = dims.TxtOScan.MaxX - dims.TxtOScan.MinX + 1;
            m.textheight = dims.TxtOScan.MaxY - dims.TxtOScan.MinY + 1;
            if (GetDisplayInfoData(h, (UBYTE *)&name, sizeof(name), DTAG_NAME, 0)
                && name.Name[0])
                strncpy(m.name, (char *)name.Name, sizeof(m.name) - 1);
            else
                name_mode(&m, h, &dims);
            if (m.maxdepth > 24)
                strcpy(m.colors, "16M");
            else
                snprintf(m.colors, sizeof(m.colors), "%lu", 1UL << m.maxdepth);
            if (GetDisplayInfoData(h, (UBYTE *)&mntr, sizeof(mntr), DTAG_MNTR, 0)
                && mntr.TotalColorClocks && mntr.TotalRows)
            {
                /* a colour clock is 280 ns */
                ULONG line = mntr.TotalColorClocks * 280;
                ULONG khz10 = 100000000UL / line;
                ULONG hz = 1000000000UL / line / mntr.TotalRows;
                snprintf(m.frequency, sizeof(m.frequency), "%lu.%02lu kHz, %lu Hz",
                    khz10 / 100, khz10 % 100, hz);
            }
            if (!wanted(tags, &m, &disp, filter, &request))
                continue;
            if (pass)
                d->modes[n] = m;
            n++;
        }
        if (!pass)
        {
            if (!n || !(d->modes = AllocVec(n * sizeof(struct ModeEntry), MEMF_ANY)))
                return;
        }
    }
    d->count = n;
}

static LONG find_mode(struct ScreenmodepanelData *d, ULONG id)
{
    ULONG i, alt;

    for (i = 0; i < d->count; i++)
        if (d->modes[i].id == id)
            return i;
    if (id & MONITOR_ID_MASK)
        return -1;
    alt = id | ((GfxBase->DisplayFlags & PAL) ? PAL_MONITOR_ID : NTSC_MONITOR_ID);
    for (i = 0; i < d->count; i++)
        if (d->modes[i].id == alt)
            return i;
    return -1;
}

static struct ModeEntry *active_mode(struct ScreenmodepanelData *d)
{
    struct ModeEntry *m = NULL;

    DoMethod(d->list, MUIM_List_GetEntry, MUIV_List_GetEntry_Active, &m);
    return m;
}

static void show_depth(struct ScreenmodepanelData *d)
{
    LONG depth = XGET(d->depth, MUIA_Numeric_Value);

    snprintf(d->depth_text, sizeof(d->depth_text), "%ld bit (%lu colors)",
        (long)depth, depth > 24 ? 16777216UL : 1UL << depth);
    set(d->depth, MUIA_Numeric_Format, d->depth_text);
}

/* Fit the depth slider and an unset size to the chosen mode */
static void mode_changed(struct ScreenmodepanelData *d, BOOL reset_size)
{
    struct ModeEntry *m = active_mode(d);
    LONG max;

    if (!m)
        return;
    d->id = m->id;
    max = m->maxdepth < d->max_depth ? m->maxdepth : d->max_depth;
    if (max < d->min_depth)
        max = d->min_depth;
    nnset(d->depth, MUIA_Numeric_Min, d->min_depth);
    nnset(d->depth, MUIA_Numeric_Max, max);
    if (d->cur_depth > max || d->cur_depth < d->min_depth)
        d->cur_depth = max;
    nnset(d->depth, MUIA_Numeric_Value, d->cur_depth);
    show_depth(d);
    if (reset_size || !d->cur_width)
        d->cur_width = m->textwidth;
    if (reset_size || !d->cur_height)
        d->cur_height = m->textheight;
    nnset(d->width, MUIA_String_Integer, d->cur_width);
    nnset(d->height, MUIA_String_Integer, d->cur_height);
}

static BOOL select_mode(struct ScreenmodepanelData *d, ULONG id)
{
    LONG i = find_mode(d, id);

    if (i < 0)
        return FALSE;
    nnset(d->list, MUIA_List_Active, i);
    mode_changed(d, FALSE);
    return TRUE;
}

static IPTR Screenmodepanel_Action(Object *obj, struct ScreenmodepanelData *d, LONG act)
{
    switch (act)
    {
    case SM_PICK:
        mode_changed(d, FALSE);
        break;
    case SM_OPEN:
        if (active_mode(d))
            return DoMethod(obj, MUIM_Zune_PanelFinish, TRUE);
        break;
    case SM_SIZE:
        d->cur_width = XGET(d->width, MUIA_String_Integer);
        d->cur_height = XGET(d->height, MUIA_String_Integer);
        break;
    case SM_DEFAULT:
        mode_changed(d, TRUE);
        break;
    case SM_DEPTH:
        d->cur_depth = XGET(d->depth, MUIA_Numeric_Value);
        show_depth(d);
        break;
    }
    return TRUE;
}

BOOPSI_DISPATCHER(IPTR, Screenmodepanel_Dispatcher, cl, obj, msg)
{
    struct ScreenmodepanelData *d;

    if (msg->MethodID == OM_NEW)
    {
        struct TagItem *tags = ((struct opSet *)msg)->ops_AttrList;
        Object *view, *grid, *row, *def;
        LONG overscan;

        obj = (Object *)DoSuperMethodA(cl, obj, msg);
        if (!obj)
            return 0;
        d = INST_DATA(cl, obj);
        d->dowidth = GetTagData(ASLSM_DoWidth, FALSE, tags);
        d->doheight = GetTagData(ASLSM_DoHeight, FALSE, tags);
        d->dodepth = GetTagData(ASLSM_DoDepth, FALSE, tags);
        d->dooverscan = GetTagData(ASLSM_DoOverscanType, FALSE, tags);
        d->doautoscroll = GetTagData(ASLSM_DoAutoScroll, FALSE, tags);
        d->cur_width = GetTagData(ASLSM_InitialDisplayWidth, 0, tags);
        d->cur_height = GetTagData(ASLSM_InitialDisplayHeight, 0, tags);
        d->cur_depth = GetTagData(ASLSM_InitialDisplayDepth, 0, tags);
        d->min_depth = GetTagData(ASLSM_MinDepth, 1, tags);
        d->max_depth = GetTagData(ASLSM_MaxDepth, 24, tags);
        overscan = GetTagData(ASLSM_InitialOverscanType, OSCAN_TEXT, tags);
        d->overscan_names[0] = "Text";
        d->overscan_names[1] = "Standard";
        d->overscan_names[2] = "Maximum";
        d->overscan_names[3] = "Video";
        d->overscan_names[4] = NULL;
        build_modes(d, tags);

        d->display.h_Entry = (HOOKFUNC)sm_display;
        d->list = MUI_NewObject(MUIC_List, MUIA_Frame, MUIV_Frame_InputList,
            MUIA_List_Format, "BAR,BAR,", MUIA_List_Title, TRUE,
            MUIA_List_DisplayHook, &d->display, TAG_DONE);
        if (!d->list)
            goto fail;
        view = MUI_NewObject(MUIC_Listview, MUIA_Listview_List, d->list,
            MUIA_CycleChain, TRUE, TAG_DONE);
        if (!view)
        {
            MUI_DisposeObject(d->list);
            d->list = NULL;
            goto fail;
        }
        sm_add(obj, view);
        for (ULONG i = 0; i < d->count; i++)
            DoMethod(d->list, MUIM_List_InsertSingle, &d->modes[i], MUIV_List_Insert_Bottom);

        grid = sm_add(obj, MUI_NewObject(MUIC_Group, MUIA_Group_Columns, 2, TAG_DONE));
        if (!grid)
            goto fail;
        d->size_label = sm_add(grid, sm_label("Size:"));
        d->size_group = sm_add(grid, MUI_NewObject(MUIC_Group, MUIA_Group_Horiz, TRUE, TAG_DONE));
        if (!d->size_label || !d->size_group)
            goto fail;
        row = d->size_group;
        d->width = sm_add(row, sm_number());
        sm_add(row, MUI_NewObject(MUIC_Text, MUIA_Text_Contents, "x",
            MUIA_HorizWeight, 0, TAG_DONE));
        d->height = sm_add(row, sm_number());
        def = sm_add(row, MUI_NewObject(MUIC_Text, MUIA_Frame, MUIV_Frame_Button,
            MUIA_Background, MUII_ButtonBack, MUIA_InputMode, MUIV_InputMode_RelVerify,
            MUIA_Text_Contents, "Default", MUIA_Text_PreParse, "\33c",
            MUIA_CycleChain, TRUE, TAG_DONE));
        d->depth_label = sm_add(grid, sm_label("Depth:"));
        d->depth = sm_add(grid, MUI_NewObject(MUIC_Slider, MUIA_Numeric_Min, 1,
            MUIA_Numeric_Max, 24, MUIA_Numeric_Value, 1, MUIA_CycleChain, TRUE, TAG_DONE));
        d->overscan_label = sm_add(grid, sm_label("Overscan:"));
        d->overscan = sm_add(grid, MUI_NewObject(MUIC_Cycle, MUIA_Cycle_Entries,
            d->overscan_names, MUIA_Cycle_Active,
            overscan >= OSCAN_TEXT && overscan <= OSCAN_VIDEO ? overscan - OSCAN_TEXT : 0,
            MUIA_CycleChain, TRUE, TAG_DONE));
        d->autoscroll_label = sm_add(grid, sm_label("Autoscroll:"));
        d->autoscroll = sm_add(grid, MUI_MakeObject(MUIO_Checkmark, NULL));
        if (!d->width || !d->height || !def || !d->depth_label || !d->depth
            || !d->overscan_label || !d->overscan || !d->autoscroll_label || !d->autoscroll)
            goto fail;
        set(d->autoscroll, MUIA_Selected, GetTagData(ASLSM_InitialAutoScroll, FALSE, tags));
        set(d->autoscroll, MUIA_CycleChain, TRUE);

        set(d->size_label, MUIA_ShowMe, d->dowidth || d->doheight);
        set(d->size_group, MUIA_ShowMe, d->dowidth || d->doheight);
        set(d->width, MUIA_Disabled, !d->dowidth);
        set(d->height, MUIA_Disabled, !d->doheight);
        set(d->depth_label, MUIA_ShowMe, d->dodepth);
        set(d->depth, MUIA_ShowMe, d->dodepth);
        set(d->overscan_label, MUIA_ShowMe, d->dooverscan);
        set(d->overscan, MUIA_ShowMe, d->dooverscan);
        set(d->autoscroll_label, MUIA_ShowMe, d->doautoscroll);
        set(d->autoscroll, MUIA_ShowMe, d->doautoscroll);

        sm_action(d->list, MUIA_List_Active, MUIV_EveryTime, obj, SM_PICK);
        sm_action(view, MUIA_Listview_DoubleClick, TRUE, obj, SM_OPEN);
        sm_action(d->width, MUIA_String_Acknowledge, MUIV_EveryTime, obj, SM_SIZE);
        sm_action(d->height, MUIA_String_Acknowledge, MUIV_EveryTime, obj, SM_SIZE);
        sm_action(def, MUIA_Pressed, FALSE, obj, SM_DEFAULT);
        sm_action(d->depth, MUIA_Numeric_Value, MUIV_EveryTime, obj, SM_DEPTH);

        /* As MUI 5, the initial ID is reported unchanged until setup */
        if (FindTagItem(ASLSM_InitialDisplayID, tags))
        {
            select_mode(d, GetTagData(ASLSM_InitialDisplayID, 0, tags));
            d->id = GetTagData(ASLSM_InitialDisplayID, 0, tags);
        }
        nnset(d->width, MUIA_String_Integer, d->cur_width);
        nnset(d->height, MUIA_String_Integer, d->cur_height);
        if (d->cur_depth)
            nnset(d->depth, MUIA_Numeric_Value, d->cur_depth);
        show_depth(d);
        return (IPTR)obj;
fail:
        CoerceMethod(cl, obj, OM_DISPOSE);
        return 0;
    }
    d = INST_DATA(cl, obj);
    switch (msg->MethodID)
    {
    case OM_DISPOSE:
    {
        IPTR result = DoSuperMethodA(cl, obj, msg);
        /* the list no longer refers to the entries */
        FreeVec(d->modes);
        return result;
    }
    case OM_GET:
    {
        struct opGet *get = (APTR)msg;
        IPTR value;

        switch (get->opg_AttrID)
        {
        case ASLSM_InitialDisplayID: value = d->id; break;
        case ASLSM_InitialDisplayWidth:
            if (d->dowidth) d->cur_width = XGET(d->width, MUIA_String_Integer);
            value = d->cur_width;
            break;
        case ASLSM_InitialDisplayHeight:
            if (d->doheight) d->cur_height = XGET(d->height, MUIA_String_Integer);
            value = d->cur_height;
            break;
        case ASLSM_InitialDisplayDepth:
            if (!d->dodepth) return DoSuperMethodA(cl, obj, msg);
            value = d->cur_depth;
            break;
        case ASLSM_InitialOverscanType:
            if (!d->dooverscan) return DoSuperMethodA(cl, obj, msg);
            value = XGET(d->overscan, MUIA_Cycle_Active) + OSCAN_TEXT;
            break;
        case ASLSM_InitialAutoScroll:
            if (!d->doautoscroll) return DoSuperMethodA(cl, obj, msg);
            value = XGET(d->autoscroll, MUIA_Selected);
            break;
        default:
            return DoSuperMethodA(cl, obj, msg);
        }
        *get->opg_Storage = value;
        return TRUE;
    }
    case OM_SET:
    {
        struct TagItem *state = ((struct opSet *)msg)->ops_AttrList, *tag;

        while ((tag = NextTagItem(&state)))
        {
            switch (tag->ti_Tag)
            {
            case ASLSM_InitialDisplayID:
                /* MUI 5 keeps the selection for 0 (LORES_KEY) */
                if (tag->ti_Data)
                    select_mode(d, tag->ti_Data);
                break;
            case ASLSM_InitialDisplayWidth:
                d->cur_width = tag->ti_Data;
                nnset(d->width, MUIA_String_Integer, d->cur_width);
                break;
            case ASLSM_InitialDisplayHeight:
                d->cur_height = tag->ti_Data;
                nnset(d->height, MUIA_String_Integer, d->cur_height);
                break;
            case ASLSM_InitialDisplayDepth:
                d->cur_depth = tag->ti_Data;
                nnset(d->depth, MUIA_Numeric_Value, d->cur_depth);
                show_depth(d);
                break;
            case ASLSM_InitialOverscanType:
                if (tag->ti_Data >= OSCAN_TEXT && tag->ti_Data <= OSCAN_VIDEO)
                    nnset(d->overscan, MUIA_Cycle_Active, tag->ti_Data - OSCAN_TEXT);
                break;
            case ASLSM_InitialAutoScroll:
                nnset(d->autoscroll, MUIA_Selected, tag->ti_Data);
                break;
            }
        }
        break;
    }
    case MUIM_Setup:
    {
        struct ModeEntry *m;

        if (!DoSuperMethodA(cl, obj, msg))
            return FALSE;
        if ((m = active_mode(d)))
            d->id = m->id;
        return TRUE;
    }
    case MUIM_Zune_PanelAction:
        return Screenmodepanel_Action(obj, d, ((IPTR *)msg)[1]);
    }
    return DoSuperMethodA(cl, obj, msg);
}
BOOPSI_DISPATCHER_END

const struct __MUIBuiltinClass _MUI_Screenmodepanel_desc = {
    MUIC_Screenmodepanel, MUIC_Panel, sizeof(struct ScreenmodepanelData),
    (void *)Screenmodepanel_Dispatcher
};
