/* Slave: methods run in order on a thread of their own, calls from that
 * thread run on the main task, Setup/SignalsReceived/Cleanup, and methods
 * not run at disposal reach MUIM_Slave_Error. */
#define NO_INLINE_STDARG
#include <stdio.h>
#include <string.h>
#include <libraries/mui.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/muimaster.h>
#include <clib/alib_protos.h>

#ifndef MUIC_Slave
#define MUIC_Slave "Slave.mui"
#define MUIM_Slave_Cleanup 0x80425e72
#define MUIM_Slave_Dispatch 0x8042361f
#define MUIM_Slave_Error 0x8042e544
#define MUIM_Slave_Setup 0x80429faa
#define MUIM_Slave_SignalsReceived 0x8042d21a
#define MUIF_Slave_Delegate_ForceSlave (1<<0)
#define MUIA_Slave_Application 0x80427767
#define MUIA_Slave_Class 0x80420f8c
#define MUIA_Slave_Object 0x804202ab
#endif

#define MUIM_Work     0xfec10001  /* n: record order and task */
#define MUIM_Feedback 0xfec10002  /* n: on the main task */
#define MUIM_Force    0xfec10003  /* n: ForceSlave from the thread */
#define MUIM_Block    0xfec10004  /* until the thread is told to stop */
#define MUIM_Sum      0xfec10005  /* 16 arguments */

struct Library *MUIMasterBase;
ULONG __stack = 65536;

static Object *slave;
static struct Task *main_task;
static volatile struct Task *setup_task, *work_task, *feedback_task, *force_task,
    *signal_task, *cleanup_task;
static volatile ULONG setups, cleanups, signals_got, work_count, sum, blocked;
static volatile ULONG order[8], errors, error_ids[8], feedback_value;
static volatile BYTE user_signal = -1;
static int failures;

static ULONG worker(struct IClass *cl __asm("a0"), Object *obj __asm("a2"),
    Msg msg __asm("a1"))
{
    ULONG *m = (ULONG *)msg;

    switch (msg->MethodID)
    {
    case MUIM_Slave_Setup:
        setups++;
        setup_task = FindTask(NULL);
        user_signal = AllocSignal(-1);
        return user_signal >= 0 ? 1UL << user_signal : 0;
    case MUIM_Slave_SignalsReceived:
        signals_got = m[1];
        signal_task = FindTask(NULL);
        return 0;
    case MUIM_Slave_Cleanup:
        cleanups++;
        cleanup_task = FindTask(NULL);
        if (user_signal >= 0)
            FreeSignal(user_signal);
        return 0;
    case MUIM_Slave_Error:
        if (errors < 8)
            error_ids[errors] = ((Msg)m[1])->MethodID;
        errors++;
        return 0;
    case MUIM_Work:
        work_task = FindTask(NULL);
        if (work_count < 8)
            order[work_count] = m[1];
        work_count++;
        if (m[1] == 100)
            DoMethod(slave, MUIM_Feedback, 42);
        return 0;
    case MUIM_Feedback:
        feedback_task = FindTask(NULL);
        feedback_value = m[1];
        return 0;
    case MUIM_Force:
        if (m[1])
            DoMethod(slave, MUIM_Slave_Dispatch, MUIF_Slave_Delegate_ForceSlave,
                2, MUIM_Force, 0);
        else
            force_task = FindTask(NULL);
        return 0;
    case MUIM_Block:
        blocked = 1;
        while (!(SetSignal(0, 0) & SIGBREAKF_CTRL_C))
            Delay(1);
        blocked = 2;
        return 0;
    case MUIM_Sum:
    {
        ULONG i, s = 0;
        for (i = 1; i <= 16; i++)
            s += m[i];
        sum = s;
        return 0;
    }
    }
    return DoSuperMethodA(cl, obj, msg);
}

static void check(BOOL ok, const char *s)
{
    if (!ok)
    {
        printf("FAIL %s\n", s);
        failures++;
    }
}

static ULONG attr(Object *o, ULONG id)
{
    ULONG v = 0;
    GetAttr(id, o, &v);
    return v;
}

/* wait for *flag to become non-zero, handling application input */
static BOOL wait_for(Object *app, volatile ULONG *flag)
{
    int i;

    for (i = 0; i < 250 && !*flag; i++)
    {
        ULONG sigs = 0;

        if (app)
            DoMethod(app, MUIM_Application_NewInput, (ULONG)&sigs);
        Delay(1);
    }
    return *flag != 0;
}

static const char *where(volatile struct Task *t)
{
    if (!t)
        return "none";
    if (t == main_task)
        return "main";
    if (slave && t == (struct Task *)attr(slave, MUIA_Process_Task))
        return "slave";
    return "other";
}

int main(void)
{
    struct MUI_CustomClass *cl;
    struct TagItem empty[] = {{TAG_DONE, 0}};
    Object *app, *target;
    struct Task *thread;
    ULONG r;
    int i;

    setvbuf(stdout, NULL, _IONBF, 0);
    MUIMasterBase = OpenLibrary("muimaster.library", 0);
    if (!MUIMasterBase)
        return 20;
    main_task = FindTask(NULL);
    cl = MUI_CreateCustomClass(NULL, MUIC_Notify, NULL, 0, (APTR)worker);
    app = MUI_NewObject(MUIC_Application, MUIA_Application_Base, (ULONG)"SLAVEPROBE",
        TAG_DONE);
    target = cl ? NewObjectA(cl->mcc_Class, NULL, empty) : NULL;
    check(cl && app && target, "setup");
    if (!cl || !app || !target)
        return 20;

    slave = MUI_NewObject(MUIC_Slave, TAG_DONE);
    printf("without object=%s\n", slave ? "object" : "null");
    if (slave)
        MUI_DisposeObject(slave);

    slave = MUI_NewObject(MUIC_Slave, MUIA_Slave_Object, (ULONG)target,
        MUIA_Slave_Class, (ULONG)cl->mcc_Class, MUIA_Slave_Application, (ULONG)app,
        MUIA_Process_Name, (ULONG)"slave probe",
        TAG_DONE);
    check(slave != NULL, "construction");
    if (!slave)
        return 20;
    Delay(5);
    printf("thread before dispatch=%s setups=%lu\n",
        attr(slave, MUIA_Process_Task) ? "yes" : "no", setups);

    r = DoMethod(slave, MUIM_Work, 1);
    printf("dispatch result=%s\n", r ? "nonzero" : "zero");
    check(r != 0, "dispatch result");
    check(wait_for(NULL, &work_count), "first method ran");
    thread = (struct Task *)attr(slave, MUIA_Process_Task);
    printf("work on=%s setup on=%s setups=%lu\n", where(work_task), where(setup_task),
        setups);
    check(work_task && work_task != main_task, "method on another task");
    check(setups == 1 && setup_task == work_task, "setup on the thread first");
    printf("thread name=%s\n", thread ? thread->tc_Node.ln_Name : "(none)");

    for (i = 2; i <= 6; i++)
        DoMethod(slave, MUIM_Work, i);
    for (i = 0; i < 250 && work_count < 6; i++)
        Delay(1);
    printf("order=");
    for (i = 0; i < 6; i++)
        printf("%lu%s", order[i], i < 5 ? "," : "\n");
    for (i = 0; i < 6; i++)
        check(order[i] == (ULONG)i + 1, "methods run in order");

    DoMethod(slave, MUIM_Sum, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16);
    wait_for(NULL, &sum);
    printf("sixteen arguments sum=%lu\n", sum);
    check(sum == 136, "sixteen arguments");

    DoMethod(slave, MUIM_Work, 100);
    check(wait_for(app, &feedback_value), "call from the thread ran");
    printf("feedback on=%s value=%lu\n", where(feedback_task), feedback_value);
    check(feedback_task == main_task && feedback_value == 42, "call from the thread on main");

    DoMethod(slave, MUIM_Force, 1);
    for (i = 0; i < 250 && !force_task; i++)
        Delay(1);
    printf("forced on=%s\n", where(force_task));
    check(force_task && force_task != main_task, "ForceSlave stays on the thread");

    if (thread && user_signal >= 0)
    {
        Signal(thread, 1UL << user_signal);
        wait_for(NULL, &signals_got);
    }
    printf("signals received=%s on=%s\n",
        signals_got == (1UL << user_signal) ? "mask" : signals_got ? "other" : "none",
        where(signal_task));
    check(signals_got == (1UL << user_signal) && signal_task == work_task,
        "SignalsReceived on the thread");

    /* methods queued behind a running one when the Slave is disposed */
    DoMethod(slave, MUIM_Block);
    wait_for(NULL, &blocked);
    DoMethod(slave, MUIM_Work, 7);
    DoMethod(slave, MUIM_Work, 8);
    MUI_DisposeObject(slave);
    printf("dispose: blocked=%lu cleanups=%lu cleanup on=%s errors=%lu",
        blocked, cleanups, cleanup_task == main_task ? "main" :
        cleanup_task ? "thread" : "none", errors);
    for (i = 0; i < (int)errors && i < 8; i++)
        printf(" %s", error_ids[i] == MUIM_Work ? "Work" : "other");
    printf(" work=%lu\n", work_count);
    check(cleanups == 1 && cleanup_task && cleanup_task != main_task,
        "cleanup once on the thread");
    check(errors + work_count == 9, "every queued method ran or failed");
    slave = NULL;

    DisposeObject(target);
    MUI_DisposeObject(app);
    MUI_DeleteCustomClass(cl);
    CloseLibrary(MUIMasterBase);
    printf("%s failures=%d\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 20 : 0;
}
