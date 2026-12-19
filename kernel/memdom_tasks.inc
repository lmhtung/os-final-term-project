/* Compiled inside tasks.c. The same kernel lock protects admission and the
 * event lists that timeout, deletion and resume can mutate on either core. */
UBaseType_t uxMemDomainChargeTarget(void)
{
    if (!xSchedulerRunning || portCHECK_IF_IN_ISR()) return DOMAIN_SYSTEM;
    TCB_t *current = xTaskGetCurrentTaskHandle();
    return current ? current->uxChargeTo : DOMAIN_SYSTEM;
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
    const UBaseType_t saved = creator->uxChargeTo;
    creator->uxChargeTo = domain;
    BaseType_t result = xTaskCreatePinnedToCore(fn, name, stack, arg, priority, handle, core);
    creator->uxChargeTo = saved;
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

/* The IDF Xtensa port defers the yield until the outer critical section exits. */
void vMemDomainBlock(List_t *list, TickType_t ticks)
{
    TCB_t *current = pxCurrentTCBs[portGET_CORE_ID()];
    current->ucMemWaitReason = MEMWAIT_QUOTA;
    vTaskPlaceOnEventList(list, ticks);
    portYIELD_WITHIN_API();
}

void vMemDomainWake(List_t *list)
{
    BaseType_t yield = pdFALSE;
    while (!listLIST_IS_EMPTY(list)) {
        if (xTaskRemoveFromEventList(list)) yield = pdTRUE;
    }
    if (yield) portYIELD_WITHIN_API();
}
