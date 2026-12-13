/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.
*/

#define MUIMASTER_YES_INLINE_STDARG

#include <clib/alib_protos.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/muimaster.h>
#include <proto/utility.h>

#include "debug.h"
#include "locale.h"
#include "mui.h"
#include "muimaster_intern.h"
#include "support.h"
#include "support_classes.h"
#include "popfrimage.h"

/****** Popfrimage.mui/MUIC_Popfrimage ************
*
*   NAME
*       MUIC_Popfrimage
*
*   SUPERCLASS
*       Frimagedisplay.mui
*
*   DESCRIPTION
*       A button that previews a frame and its background and, when
*       released, opens a window to edit both: a Frame page with
*       Frameadjust and a Background page with Imageadjust of type
*       Background. Okay sets MUIA_Framedisplay_Spec and
*       MUIA_Imagedisplay_Spec from the editors in one OM_SET; Cancel and
*       the close gadget discard the edits.
*
*       The constructor defaults are ButtonFrame, inner spacing four, the
*       button background, RelVerify input and Draggable, followed by the
*       caller's tags. MUIA_Window_Title is read at construction and must
*       stay valid while the object exists. Other tags MUI 5 knows, such as
*       its private MUIA_Backgroundadjust_DoParent, are ignored.
*
*       The window is created when it opens and disposed when it closes.
*       It is cancelled when the object leaves its parent or is disposed.
*
*/

extern struct Library *MUIMasterBase;

struct Popfrimage_DATA
{
    Object *wnd, *frameadjust, *imageadjust;
    CONST_STRPTR wintitle;
};

static IPTR Popfrimage__OM_NEW(struct IClass *cl, Object *obj, struct opSet *msg)
{
    struct Popfrimage_DATA *data;

    obj = (Object *)DoSuperNewTags(cl, obj, NULL,
        ButtonFrame,
        InnerSpacing(4, 4),
        MUIA_Background, MUII_ButtonBack,
        MUIA_InputMode, MUIV_InputMode_RelVerify,
        MUIA_Draggable, TRUE,
        TAG_MORE, (IPTR)msg->ops_AttrList);
    if (!obj)
        return 0;
    data = INST_DATA(cl, obj);
    data->wintitle = (CONST_STRPTR)GetTagData(MUIA_Window_Title, 0, msg->ops_AttrList);
    DoMethod(obj, MUIM_Notify, MUIA_Pressed, FALSE, (IPTR)obj, 1,
        MUIM_Popfrimage_OpenWindow);
    return (IPTR)obj;
}

static void close_on(Object *obj, Object *source, ULONG attr, IPTR value, IPTR ok)
{
    DoMethod(source, MUIM_Notify, attr, value, (IPTR)_app(obj), 5,
        MUIM_Application_PushMethod, (IPTR)obj, 2, MUIM_Popfrimage_CloseWindow, ok);
}

static IPTR Popfrimage__MUIM_Popfrimage_OpenWindow(struct IClass *cl, Object *obj, Msg msg)
{
    struct Popfrimage_DATA *data = INST_DATA(cl, obj);
    static CONST_STRPTR titles[3];
    IPTR frame = 0, image = 0, opened = FALSE;
    ULONG x = 0, y = 0;
    Object *ok, *cancel;

    if (!data->wnd)
    {
        titles[0] = "Frame";
        titles[1] = _(MSG_PENADJUST_BACKGROUND);
        titles[2] = NULL;
        get(_win(obj), MUIA_Window_LeftEdge, &x);
        get(_win(obj), MUIA_Window_TopEdge, &y);
        get(obj, MUIA_Framedisplay_Spec, &frame);
        get(obj, MUIA_Imagedisplay_Spec, &image);

        data->wnd = (Object *)WindowObject,
            MUIA_Window_Title, (IPTR)data->wintitle,
            MUIA_Window_Activate, TRUE,
            MUIA_Window_IsSubWindow, TRUE,
            MUIA_Window_AppWindow, TRUE,
            MUIA_Window_LeftEdge, _left(obj) + x,
            MUIA_Window_TopEdge, _bottom(obj) + y + 1,
            WindowContents, (IPTR)VGroup,
                Child, (IPTR)RegisterGroup((IPTR)titles),
                    MUIA_CycleChain, 1,
                    /* Frameadjust is larger than a 640x256 screen */
                    Child, (IPTR)ScrollgroupObject,
                        MUIA_Scrollgroup_Contents, (IPTR)VirtgroupObject,
                            Child, (IPTR)(data->frameadjust = MUI_NewObject(MUIC_Frameadjust,
                                MUIA_CycleChain, 1,
                                MUIA_Frameadjust_Spec, frame,
                                TAG_DONE)),
                        End,
                    End,
                    Child, (IPTR)(data->imageadjust = MUI_NewObject(MUIC_Imageadjust,
                        MUIA_CycleChain, 1,
                        MUIA_Imageadjust_Spec, image,
                        MUIA_Imageadjust_Type, MUIV_Imageadjust_Type_Background,
                        MUIA_Imageadjust_Originator, (IPTR)obj,
                        TAG_DONE)),
                End,
                Child, (IPTR)HGroup,
                    MUIA_Group_SameWidth, TRUE,
                    Child, (IPTR)(ok = MUI_MakeObject(MUIO_Button, (IPTR)_(MSG_OK))),
                    Child, (IPTR)HVSpace,
                    Child, (IPTR)HVSpace,
                    Child, (IPTR)(cancel = MUI_MakeObject(MUIO_Button, (IPTR)_(MSG_CANCEL))),
                End,
            End,
        End;
        if (!data->wnd)
        {
            data->frameadjust = data->imageadjust = NULL;
            return 1;
        }
        set(ok, MUIA_CycleChain, 1);
        set(cancel, MUIA_CycleChain, 1);
        DoMethod(_app(obj), OM_ADDMEMBER, (IPTR)data->wnd);
        close_on(obj, ok, MUIA_Pressed, FALSE, TRUE);
        close_on(obj, cancel, MUIA_Pressed, FALSE, FALSE);
        close_on(obj, data->wnd, MUIA_Window_CloseRequest, TRUE, FALSE);
    }
    set(data->wnd, MUIA_Window_Open, TRUE);
    get(data->wnd, MUIA_Window_Open, &opened);
    if (!opened)
        DoMethod(obj, MUIM_Popfrimage_CloseWindow, FALSE);
    return 1;
}

/* Close (and with ok, apply) the window. A second queued close finds no
 * window and does nothing. */
static IPTR Popfrimage__MUIM_Popfrimage_CloseWindow(struct IClass *cl, Object *obj,
    struct MUIP_Popfrimage_CloseWindow *msg)
{
    struct Popfrimage_DATA *data = INST_DATA(cl, obj);
    Object *wnd = data->wnd;

    if (!wnd)
        return 1;
    set(wnd, MUIA_Window_Open, FALSE);
    if (msg->ok)
    {
        IPTR frame = 0, image = 0;

        get(data->frameadjust, MUIA_Frameadjust_Spec, &frame);
        get(data->imageadjust, MUIA_Imageadjust_Spec, &image);
        SetAttrs(obj, frame ? MUIA_Framedisplay_Spec : TAG_IGNORE, frame,
            image ? MUIA_Imagedisplay_Spec : TAG_IGNORE, image, TAG_DONE);
    }
    data->wnd = data->frameadjust = data->imageadjust = NULL;
    DoMethod(_app(obj), OM_REMMEMBER, (IPTR)wnd);
    MUI_DisposeObject(wnd);
    return 1;
}

BOOPSI_DISPATCHER(IPTR, Popfrimage_Dispatcher, cl, obj, msg)
{
    struct Popfrimage_DATA *data;

    switch (msg->MethodID)
    {
    case OM_NEW:
        return Popfrimage__OM_NEW(cl, obj, (struct opSet *)msg);
    case OM_DISPOSE:
        /* normally already closed when the object left its parent */
        data = INST_DATA(cl, obj);
        if (data->wnd)
        {
            MUI_DisposeObject(data->wnd);
            data->wnd = NULL;
        }
        break;
    case MUIM_DisconnectParent:
        data = INST_DATA(cl, obj);
        if (data->wnd)
            DoMethod(obj, MUIM_Popfrimage_CloseWindow, FALSE);
        break;
    case MUIM_Popfrimage_OpenWindow:
        return Popfrimage__MUIM_Popfrimage_OpenWindow(cl, obj, msg);
    case MUIM_Popfrimage_CloseWindow:
        return Popfrimage__MUIM_Popfrimage_CloseWindow(cl, obj, (APTR)msg);
    }
    return DoSuperMethodA(cl, obj, msg);
}
BOOPSI_DISPATCHER_END

const struct __MUIBuiltinClass _MUI_Popfrimage_desc = {
    MUIC_Popfrimage, MUIC_Frimagedisplay, sizeof(struct Popfrimage_DATA),
    (void *)Popfrimage_Dispatcher
};
