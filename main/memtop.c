/* Like top: one line per task and one per domain and RAM bank. Every number comes from
 * the kernel (uxTaskGetSystemState and xMemDomainStats) or from the heap below it. */
#include "demo.h"
#include <stdio.h>
#include <unistd.h>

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
#if CONFIG_FREERTOS_MEMDOM
    for (unsigned bank = 0; bank < MEM_BANKS; ++bank) {
        static const char *const banks[] = {"SRAM", "PSRAM"};
        multi_heap_info_t heap;
        heap_caps_get_info(&heap, bank == MEM_SRAM ? INTERNAL_CAPS : EXTERNAL_CAPS);
        size_t charged = 0;
        for (unsigned id = DOMAIN_A; id <= DOMAIN_B; ++id) {
            MemDomainStats stats;
            xMemDomainStats(id, &stats);
            const MemBankStats *s = &stats.bank[bank];
            charged += s->used;
            printf("DOMAIN,id=%c,bank=%s,used=%u,limit=%u,peak=%u,quota=%lu,no_block=%lu,waits=%lu,wait_ticks=%lu\n",
                   'A' + id - DOMAIN_A, banks[bank], s->used, s->limit, s->peak, (unsigned long)s->quota,
                   (unsigned long)s->no_block, (unsigned long)s->waits, (unsigned long)s->wait_ticks);
        }
        /* SYSTEM has no account, and some code allocates below the kernel gate. Both are here. */
        const size_t total = heap.total_allocated_bytes;
        printf("DOMAIN,id=SYSTEM,bank=%s,used=%u,free=%u,largest=%u\n", banks[bank],
               total > charged ? total - charged : 0, heap.total_free_bytes, heap.largest_free_block);
    }
#endif
}

/* The console has no driver installed, so read() returns at once when no key was typed. */
void poll_memtop_key(void)
{
    char key;
    while (read(STDIN_FILENO, &key, 1) == 1) {
        if (key == 'm') {
            printf("KEY,m,uptime_ticks=%lu\n", (unsigned long)xTaskGetTickCount());
            print_memtop();
        }
    }
}
