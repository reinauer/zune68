/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.
*/

#define MUIMASTER_YES_INLINE_STDARG

#include <exec/lists.h>
#include <exec/semaphores.h>
#include <clib/alib_protos.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/muimaster.h>
#include <proto/utility.h>

#include "debug.h"
#include "mui.h"
#include "muimaster_intern.h"
#include "support.h"
#include "support_classes.h"
#include "slave.h"

/****** Slave.mui/MUIC_Slave ************
*
*   NAME
*       MUIC_Slave
*
*   SUPERCLASS
*       Process.mui
*
*   DESCRIPTION
*       Runs methods of one object (MUIA_Slave_Object, required) on a
*       thread of its own, as MUI 5 does. Any method sent to the Slave
*       other than those of rootclass, Semaphore, Process and Slave is
*       queued with its MethodID and the 16 words after it and returns
*       TRUE, or FALSE if it could not be queued; the caller then still
*       owns what the arguments point to. The methods run in order and
*       asynchronously, with CoerceMethod() on MUIA_Slave_Class when it
*       was given, else with DoMethod().
*
*       A method sent from the slave thread runs on the main thread
*       instead, from the application's input loop (MUIM_Application_
*       PushMethod), unless MUIM_Slave_Dispatch gets MUIF_Slave_Delegate_
*       ForceSlave. The application is MUIA_Slave_Application, else the
*       object's application at its first dispatch.
*
*       The thread starts with the first dispatch. It calls the object's
*       MUIM_Slave_Setup, whose result is a mask of signals that make it
*       call MUIM_Slave_SignalsReceived, and calls MUIM_Slave_Cleanup
*       before it ends. Ctrl-C is reserved for stopping the thread.
*
*       Disposal stops the thread after the method it is running and
*       sends each method that has not run to the object as the
*       FailedDispatch of MUIM_Slave_Error, so that it can free the
*       arguments. Of the Process attributes, only MUIA_Process_Name,
*       MUIA_Process_StackSize and MUIA_Process_Priority are used.
*
*/

extern struct Library *MUIMasterBase;

#define SLAVE_WORDS 17  /* MethodID and 16 arguments */

struct SlaveMsg
{
    struct MinNode node;
    IPTR words[1];
};

struct Slave_DATA
{
    struct SignalSemaphore lock;
    struct MinList work;        /* for the slave thread */
    struct MinList main;        /* for the main thread */
    Object *target, *app;
    struct IClass *target_class;
    struct Task * volatile thread;
    BYTE wake;                  /* the thread's signal for new work */
    BOOL pushed;                /* a MUIM_Slave_RunMain is queued */
};

static IPTR call_target(struct Slave_DATA *data, Msg msg)
{
    if (data->target_class)
        return CoerceMethodA(data->target_class, data->target, msg);
    return DoMethodA(data->target, msg);
}

static struct SlaveMsg *take(struct Slave_DATA *data, struct MinList *list)
{
    struct SlaveMsg *m;

    ObtainSemaphore(&data->lock);
    m = (struct SlaveMsg *)RemHead((struct List *)list);
    ReleaseSemaphore(&data->lock);
    return m;
}

/* Take m back if it has not been run yet */
static BOOL unqueue(struct Slave_DATA *data, struct MinList *list, struct SlaveMsg *m)
{
    struct MinNode *n;
    BOOL found = FALSE;

    ObtainSemaphore(&data->lock);
    for (n = list->mlh_Head; n->mln_Succ; n = n->mln_Succ)
        if (n == &m->node)
        {
            Remove((struct Node *)m);
            found = TRUE;
            break;
        }
    ReleaseSemaphore(&data->lock);
    if (found)
        FreeVec(m);
    return found;
}

/* Run queued methods in order, until kill is set */
static void run_all(struct Slave_DATA *data, struct MinList *list, ULONG *kill)
{
    struct SlaveMsg *m;

    while (!(kill && *(volatile ULONG *)kill) && (m = take(data, list)))
    {
        call_target(data, (Msg)m->words);
        FreeVec(m);
    }
}

static IPTR Slave__OM_NEW(struct IClass *cl, Object *obj, struct opSet *msg)
{
    struct TagItem *tags = msg->ops_AttrList, *tag;
    struct Slave_DATA *data;
    Object *target = (Object *)GetTagData(MUIA_Slave_Object, 0, tags);
    IPTR name = 0, stack = 0, pri = 0;
    BOOL has_name = FALSE, has_stack = FALSE, has_pri = FALSE;

    if (!target)
        return 0;
    if ((tag = FindTagItem(MUIA_Process_Name, tags)))
        has_name = TRUE, name = tag->ti_Data;
    if ((tag = FindTagItem(MUIA_Process_StackSize, tags)))
        has_stack = TRUE, stack = tag->ti_Data;
    if ((tag = FindTagItem(MUIA_Process_Priority, tags)))
        has_pri = TRUE, pri = tag->ti_Data;
    obj = (Object *)DoSuperNewTags(cl, obj, NULL,
        MUIA_Process_AutoLaunch, FALSE,
        has_name ? MUIA_Process_Name : TAG_IGNORE, name,
        has_stack ? MUIA_Process_StackSize : TAG_IGNORE, stack,
        has_pri ? MUIA_Process_Priority : TAG_IGNORE, pri,
        TAG_DONE);
    if (!obj)
        return 0;
    data = INST_DATA(cl, obj);
    InitSemaphore(&data->lock);
    NewList((struct List *)&data->work);
    NewList((struct List *)&data->main);
    data->target = target;
    data->target_class = (struct IClass *)GetTagData(MUIA_Slave_Class, 0, tags);
    data->app = (Object *)GetTagData(MUIA_Slave_Application, 0, tags);
    data->wake = -1;
    return (IPTR)obj;
}

static void fail_all(struct Slave_DATA *data, struct MinList *list)
{
    struct SlaveMsg *m;

    while ((m = take(data, list)))
    {
        if (data->target_class)
            CoerceMethod(data->target_class, data->target, MUIM_Slave_Error,
                (IPTR)m->words);
        else
            DoMethod(data->target, MUIM_Slave_Error, (IPTR)m->words);
        FreeVec(m);
    }
}

static IPTR Slave__OM_DISPOSE(struct IClass *cl, Object *obj, Msg msg)
{
    struct Slave_DATA *data = INST_DATA(cl, obj);

    if (data->app)
        DoMethod(data->app, MUIM_Application_UnpushMethod, (IPTR)obj, 0, 0);
    DoMethod(obj, MUIM_Process_Kill, 0);
    fail_all(data, &data->work);
    fail_all(data, &data->main);
    return DoSuperMethodA(cl, obj, msg);
}

/* The slave thread: Process calls this on the Slave itself */
static IPTR Slave__MUIM_Process_Process(struct IClass *cl, Object *obj,
    struct MUIP_Process_Process *msg)
{
    struct Slave_DATA *data = INST_DATA(cl, obj);
    BYTE wake = AllocSignal(-1);
    ULONG user = 0, got;

    if (wake < 0)
        return 0;
    user = call_target(data, (Msg)&(ULONG){MUIM_Slave_Setup})
        & ~(SIGBREAKF_CTRL_C | SIGBREAKF_CTRL_D | SIGBREAKF_CTRL_E
            | SIGBREAKF_CTRL_F | (1UL << wake));
    ObtainSemaphore(&data->lock);
    data->wake = wake;
    data->thread = FindTask(NULL);
    ReleaseSemaphore(&data->lock);

    while (!*(volatile ULONG *)msg->kill)
    {
        run_all(data, &data->work, msg->kill);
        if (*(volatile ULONG *)msg->kill)
            break;
        got = Wait(SIGBREAKF_CTRL_C | (1UL << wake) | user);
        if ((got & user) && !*(volatile ULONG *)msg->kill)
        {
            struct MUIP_Slave_SignalsReceived sr =
                { MUIM_Slave_SignalsReceived, got & user };
            call_target(data, (Msg)&sr);
        }
    }

    call_target(data, (Msg)&(ULONG){MUIM_Slave_Cleanup});
    ObtainSemaphore(&data->lock);
    data->thread = NULL;
    data->wake = -1;
    ReleaseSemaphore(&data->lock);
    FreeSignal(wake);
    return 0;
}

static IPTR Slave__MUIM_Slave_Dispatch(struct IClass *cl, Object *obj,
    struct MUIP_Slave_Dispatch *msg)
{
    struct Slave_DATA *data = INST_DATA(cl, obj);
    IPTR *words = (IPTR *)(msg + 1);
    struct Task *me = FindTask(NULL), *thread;
    struct SlaveMsg *m;
    BOOL to_main;
    LONG count = msg->count, i;
    BYTE wake;

    if (count < 1)
        return 0;
    ObtainSemaphore(&data->lock);
    to_main = me == data->thread
        && !(msg->flags & MUIF_Slave_Delegate_ForceSlave);
    ReleaseSemaphore(&data->lock);

    if (!data->app && !to_main)
        get(data->target, MUIA_ApplicationObject, &data->app);
    if (to_main && !data->app)
        return 0;
    m = AllocVec(sizeof(struct SlaveMsg) + (count - 1) * sizeof(IPTR),
        MEMF_PUBLIC);
    if (!m)
        return 0;
    for (i = 0; i < count; i++)
        m->words[i] = words[i];

    if (to_main)
    {
        BOOL push;

        ObtainSemaphore(&data->lock);
        AddTail((struct List *)&data->main, (struct Node *)m);
        push = !data->pushed;
        data->pushed = TRUE;
        ReleaseSemaphore(&data->lock);
        if (push && !DoMethod(data->app, MUIM_Application_PushMethod,
                (IPTR)obj, 1, MUIM_Slave_RunMain))
        {
            ObtainSemaphore(&data->lock);
            data->pushed = FALSE;
            ReleaseSemaphore(&data->lock);
            if (unqueue(data, &data->main, m))
                return 0;
        }
        return TRUE;
    }

    ObtainSemaphore(&data->lock);
    AddTail((struct List *)&data->work, (struct Node *)m);
    thread = data->thread;
    wake = data->wake;
    ReleaseSemaphore(&data->lock);
    if (thread)
        Signal(thread, 1UL << wake);
    else if (!DoMethod(obj, MUIM_Process_Launch) && unqueue(data, &data->work, m))
        return 0;
    return TRUE;
}

/* Methods of the classes Slave is made of; anything else is dispatched */
static BOOL own_method(ULONG id)
{
    switch (id)
    {
    case MUIM_Semaphore_Attempt:
    case MUIM_Semaphore_AttemptShared:
    case MUIM_Semaphore_Obtain:
    case MUIM_Semaphore_ObtainShared:
    case MUIM_Semaphore_Release:
    case MUIM_Process_Kill:
    case MUIM_Process_Launch:
    case MUIM_Process_Signal:
    case MUIM_Slave_Cleanup:
    case MUIM_Slave_Error:
    case MUIM_Slave_Setup:
    case MUIM_Slave_SignalsReceived:
        return TRUE;
    }
    return id < TAG_USER;
}

BOOPSI_DISPATCHER(IPTR, Slave_Dispatcher, cl, obj, msg)
{
    switch (msg->MethodID)
    {
    case OM_NEW:
        return Slave__OM_NEW(cl, obj, (struct opSet *)msg);
    case OM_DISPOSE:
        return Slave__OM_DISPOSE(cl, obj, msg);
    case MUIM_Process_Process:
        return Slave__MUIM_Process_Process(cl, obj, (APTR)msg);
    case MUIM_Slave_Dispatch:
        return Slave__MUIM_Slave_Dispatch(cl, obj, (APTR)msg);
    case MUIM_Slave_RunMain:
    {
        struct Slave_DATA *data = INST_DATA(cl, obj);

        ObtainSemaphore(&data->lock);
        data->pushed = FALSE;
        ReleaseSemaphore(&data->lock);
        run_all(data, &data->main, NULL);
        return 0;
    }
    }
    if (!own_method(msg->MethodID))
    {
        /* MethodID and 16 words, as MUI 5 */
        IPTR words[3 + SLAVE_WORDS];
        IPTR *src = (IPTR *)msg;
        LONG i;

        words[0] = MUIM_Slave_Dispatch;
        words[1] = 0;
        words[2] = SLAVE_WORDS;
        for (i = 0; i < SLAVE_WORDS; i++)
            words[3 + i] = src[i];
        return Slave__MUIM_Slave_Dispatch(cl, obj, (APTR)words);
    }
    return DoSuperMethodA(cl, obj, msg);
}
BOOPSI_DISPATCHER_END

const struct __MUIBuiltinClass _MUI_Slave_desc = {
    MUIC_Slave, MUIC_Process, sizeof(struct Slave_DATA),
    (void *)Slave_Dispatcher
};
