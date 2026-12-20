"""Materialize a project-local FreeRTOS component from the audited IDF tree."""
import difflib
from pathlib import Path
import subprocess
import sys

# The ESP32-S3 sources patched below are identical in both tags. v6.1.1 only changes
# the RISC-V port and one delete call in idf_additions.c.
AUDITED = {
    "fff9895c82d744c7237be8847347bdd1b07c6643": "v6.1",
    "051e4c4eb20346e043cdd47bc388fde75ff8af63": "v6.1.1",
}
HERE = Path(__file__).resolve().parent
WITH_CAPS = {"esp_additions/idf_additions.c", "esp_additions/idf_additions_event_groups.c"}
PATCHED = WITH_CAPS | {"CMakeLists.txt", "Kconfig", "heap_idf.c", "FreeRTOS-Kernel/tasks.c",
                       "FreeRTOS-Kernel/include/freertos/FreeRTOS.h", "FreeRTOS-Kernel/include/freertos/task.h"}


def replace_once(source, anchor, replacement):
    if source.count(anchor) != 1:
        raise RuntimeError(f"Unexpected SDK source at {anchor!r}")
    return source.replace(anchor, replacement)


def extend_struct(source, name, fields):
    anchor = "} " + name + ";"
    return replace_once(source, anchor, "#if CONFIG_FREERTOS_MEMDOM\n" + fields + "#endif\n" + anchor)


def patch(path, source):
    if path == "Kconfig":
        return source + "\n" + (HERE / "Kconfig").read_text(encoding="utf-8")
    if path == "CMakeLists.txt":
        return replace_once(source, '    "heap_idf.c")',
                            '    "heap_idf.c")\nif(CONFIG_FREERTOS_MEMDOM)\n    list(APPEND srcs "memdom.c")\nendif()')
    if path == "FreeRTOS-Kernel/include/freertos/FreeRTOS.h":
        return extend_struct(source, "StaticTask_t",
                             "    UBaseType_t uxDummyDomain, uxDummyCharge;\n    uint8_t ucDummyWait;\n"
                             "#if CONFIG_FREERTOS_MEMDOM_MODE >= 6\n"
                             "    uint8_t ucDummyBudget;\n    void *pxDummyDomain[2];\n#endif\n")
    if path == "FreeRTOS-Kernel/include/freertos/task.h":
        return extend_struct(source, "TaskStatus_t",
                             "    UBaseType_t uxMemDomain;\n    uint8_t ucMemWaitReason;\n")
    if path == "FreeRTOS-Kernel/tasks.c":
        anchor = "#define prvAddTaskToReadyList( pxTCB )"
        source = replace_once(source, anchor, """#if CONFIG_FREERTOS_MEMDOM
    #define memdomClearWait(tcb) ( (tcb)->ucMemWaitReason = 0 )
#else
    #define memdomClearWait(tcb) ( (void) 0 )
    #define prvMemDomainTaskAdded(tcb) ( (void) 0 )
    #define prvMemDomainTaskRemoved(tcb) ( (void) 0 )
    #define prvMemDomainTaskSuspended(tcb) ( (void) 0 )
#endif
/* Giving back a mutex must not cancel a priority lent for memory budget. */
#if CONFIG_FREERTOS_MEMDOM && CONFIG_FREERTOS_MEMDOM_MODE >= 6
    #define memdomBasePriority(tcb, base) ( (tcb)->ucBudgetPriority > (base) ? (tcb)->ucBudgetPriority : (base) )
#else
    #define memdomBasePriority(tcb, base) ( base )
#endif
""" + anchor)
        source = replace_once(source, "    traceMOVED_TASK_TO_READY_STATE( pxTCB );",
                              "    memdomClearWait( pxTCB ); \\\n    traceMOVED_TASK_TO_READY_STATE( pxTCB );")
        source = extend_struct(source, "tskTCB",
                               "    UBaseType_t uxMemDomain, uxChargeTo;\n    uint8_t ucMemWaitReason;\n"
                               "#if CONFIG_FREERTOS_MEMDOM_MODE >= 6\n"
                               "    uint8_t ucBudgetPriority;\n"
                               "    struct tskTaskControlBlock *pxDomainNext, *pxDomainPrev;\n#endif\n")
        source = replace_once(source, "typedef tskTCB TCB_t;", """typedef tskTCB TCB_t;
#if CONFIG_FREERTOS_MEMDOM
    #include "freertos/memdom.h"
    _Static_assert(sizeof(StaticTask_t) == sizeof(TCB_t), "Static TCB layout mismatch");
    static void prvMemDomainTaskAdded(TCB_t *task);
    static void prvMemDomainTaskRemoved(TCB_t *task);
    static void prvMemDomainTaskSuspended(TCB_t *task);
#endif""")
        anchor = "    /* Avoid dependency on memset() if it is not required. */"
        source = replace_once(source, anchor, """    #if CONFIG_FREERTOS_MEMDOM
        pxNewTCB->uxMemDomain = uxMemDomainChargeTarget();
        pxNewTCB->uxChargeTo = pxNewTCB->uxMemDomain;
        pxNewTCB->ucMemWaitReason = MEMWAIT_NONE;
        #if MEMDOM_MODE >= 6
            pxNewTCB->ucBudgetPriority = 0;
        #endif
    #endif

""" + anchor)
        anchor = "uxCurrentNumberOfTasks++;"
        source = replace_once(source, anchor, anchor + "\n        prvMemDomainTaskAdded( pxNewTCB );")
        anchor = "            /* Increment the uxTaskNumber also so kernel aware debuggers can"
        source = replace_once(source, anchor, "            prvMemDomainTaskRemoved( pxTCB );\n\n" + anchor)
        anchor = "            vListInsertEnd( &xSuspendedTaskList, &( pxTCB->xStateListItem ) );"
        source = replace_once(source, anchor, anchor + "\n            prvMemDomainTaskSuspended( pxTCB );")
        source = replace_once(source, "pxTCB->uxPriority = pxTCB->uxBasePriority;",
                              "pxTCB->uxPriority = memdomBasePriority( pxTCB, pxTCB->uxBasePriority );")
        anchor = "                /* Does the priority need to change? */"
        source = replace_once(source, anchor,
                              "                uxPriorityToUse = memdomBasePriority( pxTCB, uxPriorityToUse );\n\n" + anchor)
        anchor = "            pxTaskStatus->xHandle = ( TaskHandle_t ) pxTCB;"
        source = replace_once(source, anchor, anchor + """
            #if CONFIG_FREERTOS_MEMDOM
                pxTaskStatus->uxMemDomain = pxTCB->uxMemDomain;
                pxTaskStatus->ucMemWaitReason = pxTCB->ucMemWaitReason;
            #endif""")
        return source + '\n#if CONFIG_FREERTOS_MEMDOM\n    #include "memdom_tasks.inc"\n#endif\n'
    if path == "heap_idf.c":
        source = replace_once(source, '#include "esp_heap_caps.h"', """#include "esp_heap_caps.h"
#if CONFIG_FREERTOS_MEMDOM
    #include "freertos/memdom.h"
#endif""")
        source = replace_once(source, "    pvReturn = heap_caps_malloc(xWantedSize, portFREERTOS_HEAP_CAPS);",
                              """#if CONFIG_FREERTOS_MEMDOM
    pvReturn = pvMemDomainAlloc(xWantedSize, portFREERTOS_HEAP_CAPS, 0);
#else
    pvReturn = heap_caps_malloc(xWantedSize, portFREERTOS_HEAP_CAPS);
#endif""")
        return replace_once(source, "    heap_caps_free(pv);", """#if CONFIG_FREERTOS_MEMDOM
    vMemDomainFree(pv);
#else
    heap_caps_free(pv);
#endif""")
    if path in WITH_CAPS:
        # These helpers allocate below pvPortMalloc. Keep the caller's caps, add the domain charge.
        source = replace_once(source, '#include "esp_heap_caps.h"', """#include "esp_heap_caps.h"
#if CONFIG_FREERTOS_MEMDOM
    #include "freertos/memdom.h"
    #define memdomCapsMalloc pvMemDomainAllocCaps
    #define memdomCapsFree vMemDomainFree
#else
    #define memdomCapsMalloc heap_caps_malloc
    #define memdomCapsFree heap_caps_free
#endif""")
        source = source.replace("= heap_caps_malloc(", "= memdomCapsMalloc(")
        source = source.replace(" heap_caps_free( ", " memdomCapsFree( ")
        if path.endswith("idf_additions.c"):
            # A full domain could not pay for this clean-up task. The SDK compares the result
            # with pdFAIL (0) but gets -1, so the caller would suspend itself and keep its TCB
            # and stack forever. SYSTEM pays instead. The caller never returns from here.
            anchor = "            if( xTaskCreatePinnedToCore( ( TaskFunction_t ) prvTaskDeleteWithCapsTask,"
            source = replace_once(source, anchor, """            #if CONFIG_FREERTOS_MEMDOM
                ( void ) uxMemDomainSetChargeTarget( DOMAIN_SYSTEM );
            #endif
""" + anchor)
        return source
    return source


def write_if_changed(path, data):
    if not path.exists() or path.read_bytes() != data:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)


def prepare(idf, output):
    sdk = idf / "components" / "freertos"
    rev = subprocess.check_output(["git", "-C", str(idf), "rev-parse", "HEAD"], text=True).strip()
    if rev not in AUDITED:
        raise RuntimeError(f"Expected one of {AUDITED}, got {rev}. Audit the port before adding a revision.")
    if subprocess.check_output(["git", "-C", str(idf), "status", "--porcelain", "--", "components/freertos"]):
        raise RuntimeError("Use an unmodified ESP-IDF FreeRTOS component.")
    patch_lines = []
    # WindowsPath compares names case-insensitively. The reviewed diff uses
    # case-sensitive POSIX paths, independent of the checkout location.
    for file in sorted(sdk.rglob("*"), key=lambda p: p.relative_to(sdk).as_posix()):
        relative = file.relative_to(sdk)
        if not file.is_file() or relative.parts[0] in {"test_apps", "FreeRTOS-Kernel-SMP"}:
            continue
        data = file.read_bytes()
        name = relative.as_posix()
        if name in PATCHED:
            original = file.read_text(encoding="utf-8")
            updated = patch(name, original)
            patch_lines.extend(difflib.unified_diff(original.splitlines(True), updated.splitlines(True),
                                                   "a/" + name, "b/" + name))
            data = updated.encode()
        write_if_changed(output / relative, data)
    for name in ["memdom_tasks.inc", "memdom.c", "memdom.h"]:
        relative = "esp_additions/include/freertos/memdom.h" if name == "memdom.h" else name
        data = (HERE / name).read_text(encoding="utf-8").encode("utf-8")
        write_if_changed(output / relative, data)
        patch_lines.extend(difflib.unified_diff([], data.decode().splitlines(True), "/dev/null", "b/" + relative))
    write_if_changed(output.parent / "freertos.patch", "".join(patch_lines).encode())
    write_if_changed(output.parent / "idf-revision.txt", (rev + "\n").encode())


if __name__ == "__main__":
    prepare(Path(sys.argv[1]), Path(sys.argv[2]))
