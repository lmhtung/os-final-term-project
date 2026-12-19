/* Compiled inside tasks.c. The same kernel lock protects admission and the
 * event lists that timeout, deletion and resume can mutate on either core. */
typedef struct {
    List_t waiters[MEM_BANKS];
    UBaseType_t count;
#if MEMDOM_MODE >= 6
    TCB_t *tasks;
    bool boosted;
#endif
} DomainTasks;

static DomainTasks domain_tasks[DOMAIN_COUNT];
static bool domain_lists_ready;

size_t xMemDomainSchedulerBytes(void)
{
    return sizeof(domain_tasks) + sizeof(domain_lists_ready);
}

UBaseType_t uxMemDomainChargeTarget(void)
{
    if (!xSchedulerRunning || portCHECK_IF_IN_ISR()) return DOMAIN_SYSTEM;
    TCB_t *current = xTaskGetCurrentTaskHandle();
    return current ? current->uxChargeTo : DOMAIN_SYSTEM;
}

/* Only the running task changes its own field, so no lock is needed. */
UBaseType_t uxMemDomainSetChargeTarget(UBaseType_t domain)
{
    TCB_t *current = xTaskGetCurrentTaskHandle();
    const UBaseType_t saved = current->uxChargeTo;
    current->uxChargeTo = domain;
    return saved;
}

UBaseType_t xTaskGetMemoryDomain(TaskHandle_t task)
{
    TCB_t *tcb = task ? task : xTaskGetCurrentTaskHandle();
    return tcb ? tcb->uxMemDomain : DOMAIN_SYSTEM;
}

BaseType_t xTaskCreatePinnedToCoreInDomain(TaskFunction_t fn, const char *name, uint32_t stack,
                                          void *arg, UBaseType_t priority, TaskHandle_t *handle,
                                          BaseType_t core, UBaseType_t domain)
{
    if (domain >= DOMAIN_COUNT || portCHECK_IF_IN_ISR() || !xSchedulerRunning) return pdFAIL;
    TCB_t *creator = xTaskGetCurrentTaskHandle();
    if (creator->uxMemDomain != DOMAIN_SYSTEM && domain != creator->uxMemDomain) return pdFAIL;
    const UBaseType_t saved = uxMemDomainSetChargeTarget(domain);
    BaseType_t result = xTaskCreatePinnedToCore(fn, name, stack, arg, priority, handle, core);
    uxMemDomainSetChargeTarget(saved);
    return result;
}

void vMemDomainLock(void)
{
    taskENTER_CRITICAL(&xKernelLock);
}

void vMemDomainUnlock(void)
{
    taskEXIT_CRITICAL(&xKernelLock);
}

/* Every function below runs with xKernelLock held. */
UBaseType_t uxMemDomainWaiters(UBaseType_t domain)
{
    if (!domain_lists_ready) return 0;
    return listCURRENT_LIST_LENGTH(&domain_tasks[domain].waiters[MEM_SRAM]) +
           listCURRENT_LIST_LENGTH(&domain_tasks[domain].waiters[MEM_PSRAM]);
}

/* Nobody inside the domain can release budget when all its tasks wait for it.
 * Finite timeouts still break the cycle, so the event is recorded, not fatal. */
static void detect_stall(UBaseType_t domain)
{
    const UBaseType_t waiting = uxMemDomainWaiters(domain);
    if (waiting && waiting == domain_tasks[domain].count) vMemDomainRecordStall(domain);
}

#if MEMDOM_MODE >= 6
static bool is_waiting(const TCB_t *task)
{
    const List_t *list = listLIST_ITEM_CONTAINER(&task->xEventListItem);
    const DomainTasks *domain = &domain_tasks[task->uxMemDomain];
    return list && (list == &domain->waiters[MEM_SRAM] || list == &domain->waiters[MEM_PSRAM]);
}

/* Same steps as xTaskPriorityInherit/vTaskPrioritySet, for any task and core. */
static void change_priority(TCB_t *task, UBaseType_t priority)
{
    const UBaseType_t old = task->uxPriority;
    const BaseType_t core = portGET_CORE_ID();
    if (old == priority) return;
    if (!(listGET_LIST_ITEM_VALUE(&task->xEventListItem) & taskEVENT_LIST_ITEM_VALUE_IN_USE)) {
        listSET_LIST_ITEM_VALUE(&task->xEventListItem, (TickType_t)configMAX_PRIORITIES - priority);
    }
    const bool ready = listIS_CONTAINED_WITHIN(&pxReadyTasksLists[old], &task->xStateListItem);
    if (ready && uxListRemove(&task->xStateListItem) == 0) {
        taskRESET_READY_PRIORITY(old);
    }
    task->uxPriority = priority;
    if (!ready) return;
    prvAddTaskToReadyList(task);
    if (taskIS_CURRENTLY_RUNNING_ON_CORE(task, core)) {
        if (priority < old) portYIELD_WITHIN_API();
    } else if (taskIS_CURRENTLY_RUNNING_ON_CORE(task, !core)) {
        if (priority < old) taskYIELD_CORE(!core);
    } else if (priority > old && taskIS_YIELD_REQUIRED(task, pdFALSE)) {
        portYIELD_WITHIN_API();
    }
}

/* Mutex inheritance uses uxPriority too. While a mutex is held the current value is
 * kept, as FreeRTOS does, and the final give drops to memdomBasePriority. */
static void lend_priority(TCB_t *task, UBaseType_t ceiling)
{
    UBaseType_t priority = task->uxMutexesHeld ? task->uxPriority : task->uxBasePriority;
    task->ucBudgetPriority = ceiling;
    change_priority(task, ceiling > priority ? ceiling : priority);
}

/* The kernel cannot know which task will release a block: a producer allocates what
 * a consumer frees. Every task of the domain that does not wait for budget therefore
 * runs at the priority of the highest waiter. Cost is linear in the domain's tasks. */
static void refresh_inheritance(UBaseType_t id)
{
    DomainTasks *domain = &domain_tasks[id];
    if (!domain->boosted && uxMemDomainWaiters(id) == 0) return;
    UBaseType_t ceiling = 0;
    for (TCB_t *task = domain->tasks; task; task = task->pxDomainNext) {
        if (!is_waiting(task)) continue;
        lend_priority(task, 0);
        if (task->uxPriority > ceiling) ceiling = task->uxPriority;
    }
    for (TCB_t *task = domain->tasks; task; task = task->pxDomainNext) {
        if (!is_waiting(task)) lend_priority(task, ceiling);
    }
    domain->boosted = ceiling != 0;
}
#else
static inline void refresh_inheritance(UBaseType_t id)
{
    (void)id;
}
#endif

static void prvMemDomainTaskAdded(TCB_t *task)
{
    if (!domain_lists_ready) {
        for (unsigned id = 0; id < DOMAIN_COUNT; ++id) {
            for (unsigned bank = 0; bank < MEM_BANKS; ++bank) vListInitialise(&domain_tasks[id].waiters[bank]);
        }
        domain_lists_ready = true;
    }
    if (task->uxMemDomain == DOMAIN_SYSTEM) return;
    DomainTasks *domain = &domain_tasks[task->uxMemDomain];
    ++domain->count;
#if MEMDOM_MODE >= 6
    task->pxDomainPrev = NULL;
    task->pxDomainNext = domain->tasks;
    if (domain->tasks) domain->tasks->pxDomainPrev = task;
    domain->tasks = task;
#endif
    refresh_inheritance(task->uxMemDomain);
}

/* vTaskDelete has already taken the task off its event list. */
static void prvMemDomainTaskRemoved(TCB_t *task)
{
    if (task->uxMemDomain == DOMAIN_SYSTEM) return;
    DomainTasks *domain = &domain_tasks[task->uxMemDomain];
    --domain->count;
#if MEMDOM_MODE >= 6
    if (task->pxDomainPrev) task->pxDomainPrev->pxDomainNext = task->pxDomainNext;
    else domain->tasks = task->pxDomainNext;
    if (task->pxDomainNext) task->pxDomainNext->pxDomainPrev = task->pxDomainPrev;
#endif
    refresh_inheritance(task->uxMemDomain);
    detect_stall(task->uxMemDomain);
}

/* A suspended waiter no longer waits, so it must stop lending its priority. */
static void prvMemDomainTaskSuspended(TCB_t *task)
{
    task->ucMemWaitReason = MEMWAIT_NONE;
    if (task->uxMemDomain != DOMAIN_SYSTEM) refresh_inheritance(task->uxMemDomain);
}

/* The IDF Xtensa port defers the yield until the outer critical section exits. */
void vMemDomainBlock(UBaseType_t domain, unsigned bank, TickType_t ticks)
{
    TCB_t *current = pxCurrentTCBs[portGET_CORE_ID()];
    /* The other core may have deleted this task a moment ago. Blocking now would take it
     * off the termination list and Idle would never free it. Leave the CPU instead. */
    if (listIS_CONTAINED_WITHIN(&xTasksWaitingTermination, &current->xStateListItem)) {
        portYIELD_WITHIN_API();
        return;
    }
#if MEMDOM_MODE >= 6
    lend_priority(current, 0); /* The event list is sorted by the waiter's own priority. */
#endif
    current->ucMemWaitReason = MEMWAIT_QUOTA;
    vTaskPlaceOnEventList(&domain_tasks[domain].waiters[bank], ticks);
    refresh_inheritance(domain);
    detect_stall(domain);
    portYIELD_WITHIN_API();
}

/* Timeout, abort and resume leave the list without passing through a release. */
void vMemDomainUnblocked(UBaseType_t domain)
{
    refresh_inheritance(domain);
}

void vMemDomainWake(UBaseType_t domain, unsigned bank)
{
    List_t *list = &domain_tasks[domain].waiters[bank];
    if (!domain_lists_ready || listLIST_IS_EMPTY(list)) return;
    BaseType_t yield = pdFALSE;
    while (!listLIST_IS_EMPTY(list)) {
        if (xTaskRemoveFromEventList(list)) yield = pdTRUE;
    }
    refresh_inheritance(domain);
    if (yield) portYIELD_WITHIN_API();
}
