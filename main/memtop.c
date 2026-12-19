/* One line per task, read from the kernel with uxTaskGetSystemState. */
#include "demo.h"
#include <stdio.h>

enum { MAX_TASKS = 32 };

void print_memtop(void)
{
    static TaskStatus_t tasks[MAX_TASKS];
    static const char *const states[] = {"Running", "Ready", "Blocked", "Suspended", "Deleted", "Invalid"};
    const UBaseType_t count = uxTaskGetSystemState(tasks, MAX_TASKS, NULL);
    for (UBaseType_t i = 0; i < count; ++i) {
        const TaskStatus_t *task = &tasks[i];
        const unsigned state = task->eCurrentState <= eInvalid ? task->eCurrentState : eInvalid;
#if CONFIG_FREERTOS_MEMDOM
        static const char *const domains[] = {"SYSTEM", "A", "B"};
        const char *domain = domains[task->uxMemDomain];
        const char *reason = task->ucMemWaitReason == MEMWAIT_QUOTA ? "MEMWAIT_QUOTA" : "-";
#else
        const char *domain = "-", *reason = "-";
#endif
        printf("TASK,name=%s,domain=%s,state=%s,prio=%u,base=%u,reason=%s\n", task->pcTaskName, domain,
               states[state], (unsigned)task->uxCurrentPriority, (unsigned)task->uxBasePriority, reason);
    }
}
