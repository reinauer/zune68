/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.
*/

#define MUIMASTER_YES_INLINE_STDARG

#include <clib/alib_protos.h>
#include <graphics/gfx.h>
#include <graphics/gfxmacros.h>
#include <intuition/imageclass.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/muimaster.h>
#include <proto/utility.h>
#include <string.h>

#include "datatypescache.h"
#include "debug.h"
#include "frame.h"
#include "imspec.h"
#include "mui.h"
#include "muimaster_intern.h"
#include "support.h"
#include "support_classes.h"
#include "popfrimage.h"

/****** Frimagedisplay.mui/MUIC_Frimagedisplay ************
*
*   NAME
*       MUIC_Frimagedisplay
*
*   SUPERCLASS
*       Area.mui
*
*   DESCRIPTION
*       Preview a frame specification together with the background inside
*       it, as MUI 4 and 5 do for settings that combine both. The frame
*       (MUIA_Framedisplay_Spec) is drawn over the content area, the
*       background (MUIA_Imagedisplay_Spec) fills the inside of the frame's
*       border, and a dotted rectangle marks where content starts after the
*       frame's inner spacing.
*
*       Both specifications are copied; a NULL one keeps the default, no
*       frame and the window background ("0:128"). Get returns the
*       library's copy, valid until the next Set or disposal.
*
*       The minimum and default content size is 24 by 24 pixels, the
*       maximum unlimited. DragDrop takes either specification from a
*       source that has it.
*
*/

extern struct Library *MUIMasterBase;

struct Frimagedisplay_DATA
{
    STRPTR image;
    struct MUI_ImageSpec_intern *img;
    struct MUI_FrameSpec_intern frame;
    char frame_spec[10];
};

static void set_image(Object *obj, struct Frimagedisplay_DATA *data, IPTR spec)
{
    STRPTR copy = zune_image_spec_duplicate(spec);

    if (!copy)
        return;
    if (_flags(obj) & MADF_CANDRAW)
        zune_imspec_hide(data->img);
    if (_flags(obj) & MADF_SETUP)
        zune_imspec_cleanup(data->img);
    zune_image_spec_free(data->image);
    data->image = copy;
    data->img = NULL;
    if (_flags(obj) & MADF_SETUP)
        data->img = zune_imspec_setup((IPTR)data->image, muiRenderInfo(obj));
    if (_flags(obj) & MADF_CANDRAW)
        zune_imspec_show(data->img, obj);
}

static IPTR Frimagedisplay__OM_NEW(struct IClass *cl, Object *obj, struct opSet *msg)
{
    struct Frimagedisplay_DATA *data;
    struct TagItem *tag, *tags;

    obj = (Object *)DoSuperMethodA(cl, obj, (Msg)msg);
    if (!obj)
        return 0;
    data = INST_DATA(cl, obj);

    for (tags = msg->ops_AttrList; (tag = NextTagItem(&tags));)
    {
        switch (tag->ti_Tag)
        {
        case MUIA_Imagedisplay_Spec:
            if (tag->ti_Data)
            {
                zune_image_spec_free(data->image);
                data->image = zune_image_spec_duplicate(tag->ti_Data);
            }
            break;
        case MUIA_Framedisplay_Spec:
            zune_frame_spec_to_intern((CONST_STRPTR)tag->ti_Data, &data->frame);
            break;
        }
    }
    if (!data->image)
        data->image = zune_image_spec_duplicate((IPTR)"0:128");
    if (!data->image)
    {
        CoerceMethod(cl, obj, OM_DISPOSE);
        return 0;
    }
    return (IPTR)obj;
}

static IPTR Frimagedisplay__OM_SET(struct IClass *cl, Object *obj, struct opSet *msg)
{
    struct Frimagedisplay_DATA *data = INST_DATA(cl, obj);
    struct TagItem *tag, *tags;
    BOOL redraw = FALSE;

    for (tags = msg->ops_AttrList; (tag = NextTagItem(&tags));)
    {
        switch (tag->ti_Tag)
        {
        case MUIA_Imagedisplay_Spec:
            if (tag->ti_Data)
            {
                set_image(obj, data, tag->ti_Data);
                redraw = TRUE;
            }
            break;
        case MUIA_Framedisplay_Spec:
            if (zune_frame_spec_to_intern((CONST_STRPTR)tag->ti_Data, &data->frame))
                redraw = TRUE;
            break;
        }
    }
    if (redraw)
        MUI_Redraw(obj, MADF_DRAWOBJECT);
    return DoSuperMethodA(cl, obj, (Msg)msg);
}

static IPTR Frimagedisplay__OM_GET(struct IClass *cl, Object *obj, struct opGet *msg)
{
    struct Frimagedisplay_DATA *data = INST_DATA(cl, obj);

    switch (msg->opg_AttrID)
    {
    case MUIA_Imagedisplay_Spec:
        *msg->opg_Storage = (IPTR)data->image;
        return TRUE;
    case MUIA_Framedisplay_Spec:
        zune_frame_intern_to_spec(&data->frame, data->frame_spec);
        *msg->opg_Storage = (IPTR)data->frame_spec;
        return TRUE;
    }
    return DoSuperMethodA(cl, obj, (Msg)msg);
}

static IPTR Frimagedisplay__MUIM_AskMinMax(struct IClass *cl, Object *obj,
    struct MUIP_AskMinMax *msg)
{
    DoSuperMethodA(cl, obj, (Msg)msg);
    msg->MinMaxInfo->MinWidth += 24;
    msg->MinMaxInfo->MinHeight += 24;
    msg->MinMaxInfo->DefWidth += 24;
    msg->MinMaxInfo->DefHeight += 24;
    msg->MinMaxInfo->MaxWidth = MUI_MAXMAX;
    msg->MinMaxInfo->MaxHeight = MUI_MAXMAX;
    return 1;
}

static IPTR Frimagedisplay__MUIM_Draw(struct IClass *cl, Object *obj, struct MUIP_Draw *msg)
{
    struct Frimagedisplay_DATA *data = INST_DATA(cl, obj);
    const struct ZuneFrameGfx *zframe;
    struct dt_frame_image temp, *frame_img;
    struct RastPort *rp = _rp(obj);
    WORD l, t, r, b;
    APTR clip;

    DoSuperMethodA(cl, obj, (Msg)msg);
    if (!(msg->flags & MADF_DRAWOBJECT))
        return 0;
    zframe = zune_zframe_get(obj, &data->frame);
    if (!zframe)
        return 0;

    /* the background inside the frame's border */
    l = _mleft(obj) + zframe->ileft;
    t = _mtop(obj) + zframe->itop;
    r = _mright(obj) - zframe->iright;
    b = _mbottom(obj) - zframe->ibottom;
    if (data->img && r >= l && b >= t)
    {
        clip = MUI_AddClipping(muiRenderInfo(obj), l, t, r - l + 1, b - t + 1);
        zune_imspec_draw(data->img, muiRenderInfo(obj), l, t, r - l + 1, b - t + 1,
            0, 0, IDS_NORMAL);
        MUI_RemoveClipping(muiRenderInfo(obj), clip);
    }

    /* the frame over the content area */
    frame_img = zune_frame_prepare_for_drawing(zframe, &data->frame, &temp);
    zframe->draw(frame_img, muiRenderInfo(obj), _mleft(obj), _mtop(obj),
        _mwidth(obj), _mheight(obj), _mleft(obj), _mtop(obj),
        _mwidth(obj), _mheight(obj));

    /* where content would start */
    l += data->frame.innerLeft;
    t += data->frame.innerTop;
    r -= data->frame.innerRight;
    b -= data->frame.innerBottom;
    if (r > l && b > t)
    {
        SetAPen(rp, _pens(obj)[MPEN_SHADOW]);
        SetDrMd(rp, JAM1);
        SetDrPt(rp, 0xaaaa);
        Move(rp, l, t);
        Draw(rp, r, t);
        Draw(rp, r, b);
        Draw(rp, l, b);
        Draw(rp, l, t);
        SetDrPt(rp, 0xffff);
    }
    return 1;
}

static IPTR Frimagedisplay__MUIM_DragQuery(struct IClass *cl, Object *obj,
    struct MUIP_DragQuery *msg)
{
    IPTR dummy = 0;

    if (msg->obj == obj)
        return MUIV_DragQuery_Refuse;
    if (get(msg->obj, MUIA_Imagedisplay_Spec, &dummy)
        || get(msg->obj, MUIA_Framedisplay_Spec, &dummy))
        return MUIV_DragQuery_Accept;
    return MUIV_DragQuery_Refuse;
}

static IPTR Frimagedisplay__MUIM_DragDrop(struct IClass *cl, Object *obj,
    struct MUIP_DragDrop *msg)
{
    IPTR spec = 0;

    if (get(msg->obj, MUIA_Framedisplay_Spec, &spec) && spec)
        set(obj, MUIA_Framedisplay_Spec, spec);
    spec = 0;
    if (get(msg->obj, MUIA_Imagedisplay_Spec, &spec) && spec)
        set(obj, MUIA_Imagedisplay_Spec, spec);
    return 0;
}

BOOPSI_DISPATCHER(IPTR, Frimagedisplay_Dispatcher, cl, obj, msg)
{
    struct Frimagedisplay_DATA *data;

    switch (msg->MethodID)
    {
    case OM_NEW:
        return Frimagedisplay__OM_NEW(cl, obj, (struct opSet *)msg);
    case OM_DISPOSE:
        data = INST_DATA(cl, obj);
        zune_image_spec_free(data->image);
        break;
    case OM_SET:
        return Frimagedisplay__OM_SET(cl, obj, (struct opSet *)msg);
    case OM_GET:
        return Frimagedisplay__OM_GET(cl, obj, (struct opGet *)msg);
    case MUIM_Setup:
        if (!DoSuperMethodA(cl, obj, msg))
            return 0;
        data = INST_DATA(cl, obj);
        data->img = zune_imspec_setup((IPTR)data->image, muiRenderInfo(obj));
        return 1;
    case MUIM_Cleanup:
        data = INST_DATA(cl, obj);
        zune_imspec_cleanup(data->img);
        data->img = NULL;
        break;
    case MUIM_Show:
        DoSuperMethodA(cl, obj, msg);
        data = INST_DATA(cl, obj);
        if (data->img)
            zune_imspec_show(data->img, obj);
        return 1;
    case MUIM_Hide:
        data = INST_DATA(cl, obj);
        if (data->img)
            zune_imspec_hide(data->img);
        break;
    case MUIM_AskMinMax:
        return Frimagedisplay__MUIM_AskMinMax(cl, obj, (APTR)msg);
    case MUIM_Draw:
        return Frimagedisplay__MUIM_Draw(cl, obj, (APTR)msg);
    case MUIM_DragQuery:
        return Frimagedisplay__MUIM_DragQuery(cl, obj, (APTR)msg);
    case MUIM_DragDrop:
        return Frimagedisplay__MUIM_DragDrop(cl, obj, (APTR)msg);
    }
    return DoSuperMethodA(cl, obj, msg);
}
BOOPSI_DISPATCHER_END

const struct __MUIBuiltinClass _MUI_Frimagedisplay_desc = {
    MUIC_Frimagedisplay, MUIC_Area, sizeof(struct Frimagedisplay_DATA),
    (void *)Frimagedisplay_Dispatcher
};
