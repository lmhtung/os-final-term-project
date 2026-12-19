"""Materialize a project-local FreeRTOS component from the audited IDF tree."""
import difflib
from pathlib import Path
import subprocess
import sys

IDF_REV = "fff9895c82d744c7237be8847347bdd1b07c6643"
HERE = Path(__file__).resolve().parent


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
                             "    UBaseType_t uxDummyDomain, uxDummyCharge;\n    uint8_t ucDummyWait;\n")
    if path == "FreeRTOS-Kernel/include/freertos/task.h":
        return extend_struct(source, "TaskStatus_t",
                             "    UBaseType_t uxMemDomain;\n    uint8_t ucMemWaitReason;\n")
    if path == "FreeRTOS-Kernel/tasks.c":
        anchor = "#define prvAddTaskToReadyList( pxTCB )"
        source = replace_once(source, anchor, """#if CONFIG_FREERTOS_MEMDOM
    #define memdomClearWait(tcb) ( (tcb)->ucMemWaitReason = 0 )
#else
    #define memdomClearWait(tcb) ( (void) 0 )
#endif
""" + anchor)
        source = replace_once(source, "    traceMOVED_TASK_TO_READY_STATE( pxTCB );",
                              "    memdomClearWait( pxTCB ); \\\n    traceMOVED_TASK_TO_READY_STATE( pxTCB );")
        source = extend_struct(source, "tskTCB",
                               "    UBaseType_t uxMemDomain, uxChargeTo;\n    uint8_t ucMemWaitReason;\n")
        source = replace_once(source, "typedef tskTCB TCB_t;", """typedef tskTCB TCB_t;
#if CONFIG_FREERTOS_MEMDOM
    #include "freertos/memdom.h"
    _Static_assert(sizeof(StaticTask_t) == sizeof(TCB_t), "Static TCB layout mismatch");
#endif""")
        anchor = "    /* Avoid dependency on memset() if it is not required. */"
        source = replace_once(source, anchor, """    #if CONFIG_FREERTOS_MEMDOM
        pxNewTCB->uxMemDomain = uxMemDomainChargeTarget();
        pxNewTCB->uxChargeTo = pxNewTCB->uxMemDomain;
        pxNewTCB->ucMemWaitReason = MEMWAIT_NONE;
    #endif

""" + anchor)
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
    return source


def write_if_changed(path, data):
    if not path.exists() or path.read_bytes() != data:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)


def prepare(idf, output):
    sdk = idf / "components" / "freertos"
    rev = subprocess.check_output(["git", "-C", str(idf), "rev-parse", "HEAD"], text=True).strip()
    if rev != IDF_REV:
        raise RuntimeError(f"Expected ESP-IDF v6.1 {IDF_REV}, got {rev}. Audit the port before changing the pin.")
    if subprocess.check_output(["git", "-C", str(idf), "status", "--porcelain", "--", "components/freertos"]):
        raise RuntimeError("Use an unmodified ESP-IDF FreeRTOS component.")
    patch_lines = []
    for file in sorted(sdk.rglob("*")):
        relative = file.relative_to(sdk)
        if not file.is_file() or relative.parts[0] in {"test_apps", "FreeRTOS-Kernel-SMP"}:
            continue
        data = file.read_bytes()
        name = relative.as_posix()
        if name in {"CMakeLists.txt", "Kconfig", "heap_idf.c", "FreeRTOS-Kernel/tasks.c",
                    "FreeRTOS-Kernel/include/freertos/FreeRTOS.h", "FreeRTOS-Kernel/include/freertos/task.h"}:
            original = file.read_text(encoding="utf-8")
            updated = patch(name, original)
            patch_lines.extend(difflib.unified_diff(original.splitlines(True), updated.splitlines(True),
                                                   "a/" + name, "b/" + name))
            data = updated.encode()
        write_if_changed(output / relative, data)
    for name in ["memdom_tasks.inc", "memdom.c", "memdom.h"]:
        relative = "esp_additions/include/freertos/memdom.h" if name == "memdom.h" else name
        data = (HERE / name).read_bytes()
        write_if_changed(output / relative, data)
        patch_lines.extend(difflib.unified_diff([], data.decode().splitlines(True), "/dev/null", "b/" + relative))
    write_if_changed(output.parent / "freertos.patch", "".join(patch_lines).encode())
    write_if_changed(output.parent / "idf-revision.txt", (rev + "\n").encode())


if __name__ == "__main__":
    prepare(Path(sys.argv[1]), Path(sys.argv[2]))
