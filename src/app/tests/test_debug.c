#include "../definc.h"
#include "../application_windows.h"
#include "../test_context.h"
#include "../util.h"
#include "../stubs.h"

#include <windows.h>
#include <dbghelp.h>
#include <tlhelp32.h>

/* ====================================================================================
 * Test/debug runtime helpers (written by a human -- NO UNSOLICITED EDITS)
 * ==================================================================================== */

#pragma comment(lib, "dbghelp")

static void safe_print(const char *s)
{
    if (!s) s = "(null)";
    DWORD written;
    WriteFile(GetStdHandle(STD_ERROR_HANDLE), s, (DWORD)lstrlenA(s), &written, NULL);
    OutputDebugStringA(s);
}

/* Minimal unsigned-to-hex for the safe printer */
static void safe_print_x(unsigned long long v)
{
    char buf[sizeof("FFFFFFFFFFFFFFFF")];
    int i = (int)sizeof(buf) - 1;
    buf[i--] = '\0';
    do {
        int nibble = (v % 16);
        buf[i--] = nibble < 10 ? (char)('0' + nibble) : (char)('A' + nibble - 10);
        v /= 16;
    } while (v);
    safe_print(&buf[i + 1]);
}

static void safe_print_u(unsigned long long v)
{
    char buf[sizeof("18446744073709551615")];
    int i = (int)sizeof(buf) - 1;
    buf[i--] = '\0';
    do {
        int nibble = (v % 10);
        buf[i--] = (char)('0' + nibble);
        v /= 10;
    } while (v);
    safe_print(&buf[i + 1]);
}

static void safe_print_d(long long v)
{
    if (v < 0) { safe_print("-"); v = -v; }
    safe_print_u((unsigned long long)v);
}


static void print_stack(PCONTEXT ctx)
{
    HANDLE process = GetCurrentProcess();
    HANDLE thread  = GetCurrentThread();

    SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES);
    if (!SymInitialize(process, NULL, TRUE)) {
        safe_print("  (SymInitialize failed - no symbols available)\n");
        return;
    }

    STACKFRAME64 frame;
    ZeroMemory(&frame, sizeof(frame));
    DWORD machine;
#ifdef _WIN64
    machine = IMAGE_FILE_MACHINE_AMD64;
    frame.AddrPC.Offset    = ctx->Rip;
    frame.AddrFrame.Offset = ctx->Rbp;
    frame.AddrStack.Offset = ctx->Rsp;
#else
    machine = IMAGE_FILE_MACHINE_I386;
    frame.AddrPC.Offset    = ctx->Eip;
    frame.AddrFrame.Offset = ctx->Ebp;
    frame.AddrStack.Offset = ctx->Esp;
#endif
    frame.AddrPC.Mode    = AddrModeFlat;
    frame.AddrFrame.Mode = AddrModeFlat;
    frame.AddrStack.Mode = AddrModeFlat;

    for (int i = 0; i < 62; i++) {
        if (!StackWalk64(machine, process, thread, &frame, ctx,
                         NULL, SymFunctionTableAccess64, SymGetModuleBase64, NULL))
            break;
        DWORD64 pc = frame.AddrPC.Offset;
        if (pc == 0) break;

        char line[512];
        DWORD64 base = SymGetModuleBase64(process, pc);
        char modname[MAX_PATH] = "?";
        if (base != 0 &&
            GetModuleFileNameA((HMODULE)(uintptr_t)base, modname, MAX_PATH) == 0)
            lstrcpyA(modname, "?");

        char symbuf[sizeof(SYMBOL_INFO) + 256];
        SYMBOL_INFO *sym = (SYMBOL_INFO *)symbuf;
        sym->SizeOfStruct = sizeof(SYMBOL_INFO);
        sym->MaxNameLen   = 255;
        DWORD64 disp64 = 0;
        const char *func = "(no symbol)";
        DWORD64 funcdisp = 0;
        if (SymFromAddr(process, pc, &disp64, sym)) {
            func     = sym->Name;
            funcdisp = disp64;
        }

        IMAGEHLP_LINE64 il;
        ZeroMemory(&il, sizeof(il));
        il.SizeOfStruct = sizeof(il);
        DWORD disp32 = 0;
        if (SymGetLineFromAddr64(process, pc, &disp32, &il))
            _snprintf(line, sizeof(line), "  #%-2d 0x%016llX  %s!%s+0x%llX  (%hs:%lu)\n",
                      i, pc, test_simplify_file(modname), func, funcdisp, test_simplify_file(il.FileName), il.LineNumber);
        else
            _snprintf(line, sizeof(line), "  #%-2d 0x%016llX  %s!%s+0x%llX\n",
                      i, pc, test_simplify_file(modname), func, funcdisp);
        safe_print(line);
    }
    SymCleanup(process);
}

static void _test_report_context(PCONTEXT context)
{
    const TestContext* ctx = test_try_getcontext();
    if (ctx && ctx->failure_pred && ctx->failure_thread == GetCurrentThreadId()) {
        /* In case the assertion failure happened while trying to evaluate the message-
         * arguments of an `expect()` -- since evaluation of those arguments is a rarely
         * traveled code-path (after all: tests don't usually fail, and even if they do:
         * most expect()-expression have never failed), we explicitly include information
         * about the context of the failing expect()-call here. That way, even if failure
         * messages cannot be constructed, we still print as much information as we have,
         * to make debugging as straight-format as possible. */
        const char *id = ctx->current_id ? ctx->current_id : "<unknown>";
        safe_print("  FAIL  ");
        safe_print(id);
        static const char pad[] = "        "; // 8 spaces
        size_t id_len = strlen(id);
        if (id_len < 8) safe_print((pad + 8) - id_len);
        safe_print(" <unable to construct message>\n");
        safe_print(ctx->failure_file);
        safe_print("(");
        safe_print_d(ctx->failure_line);
        safe_print("): while evaluating message arguments of `expect(");
        safe_print(ctx->failure_pred);
        safe_print(", ...)`:\n");
    }
    if (context)
        print_stack(context);
}

/* Windows exception codes named in the crash report. */
static const char* exception_name(DWORD code)
{
    switch (code) {
        case EXCEPTION_ACCESS_VIOLATION:         return "ACCESS_VIOLATION";
        case EXCEPTION_DATATYPE_MISALIGNMENT:    return "DATATYPE_MISALIGNMENT";
        case EXCEPTION_BREAKPOINT:               return "BREAKPOINT";
        case EXCEPTION_SINGLE_STEP:              return "SINGLE_STEP";
        case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:    return "ARRAY_BOUNDS_EXCEEDED";
        case EXCEPTION_FLT_DENORMAL_OPERAND:     return "FLT_DENORMAL_OPERAND";
        case EXCEPTION_FLT_DIVIDE_BY_ZERO:       return "FLT_DIVIDE_BY_ZERO";
        case EXCEPTION_FLT_INEXACT_RESULT:       return "FLT_INEXACT_RESULT";
        case EXCEPTION_FLT_INVALID_OPERATION:    return "FLT_INVALID_OPERATION";
        case EXCEPTION_FLT_OVERFLOW:             return "FLT_OVERFLOW";
        case EXCEPTION_FLT_STACK_CHECK:          return "FLT_STACK_CHECK";
        case EXCEPTION_FLT_UNDERFLOW:            return "FLT_UNDERFLOW";
        case EXCEPTION_INT_DIVIDE_BY_ZERO:       return "INT_DIVIDE_BY_ZERO";
        case EXCEPTION_INT_OVERFLOW:             return "INT_OVERFLOW";
        case EXCEPTION_PRIV_INSTRUCTION:         return "PRIV_INSTRUCTION";
        case EXCEPTION_IN_PAGE_ERROR:            return "IN_PAGE_ERROR";
        case EXCEPTION_ILLEGAL_INSTRUCTION:      return "ILLEGAL_INSTRUCTION";
        case EXCEPTION_NONCONTINUABLE_EXCEPTION: return "NONCONTINUABLE_EXCEPTION";
        case EXCEPTION_STACK_OVERFLOW:           return "STACK_OVERFLOW";
        case EXCEPTION_INVALID_DISPOSITION:      return "INVALID_DISPOSITION";
        case EXCEPTION_GUARD_PAGE:               return "GUARD_PAGE";
        case EXCEPTION_INVALID_HANDLE:           return "INVALID_HANDLE";
        case CONTROL_C_EXIT:                     return "CONTROL_C_EXIT";
        default:                                 return "UNKNOWN_EXCEPTION";
    }
}

void _test_context_flush_safe(TestContext* ctx)
{
    if (!ctx->_out.len) return;
    (void)WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), ctx->_out.data,
                    (DWORD)ctx->_out.len, NULL, NULL);
    ctx->_out.data[ctx->_out.len] = '\0';
    OutputDebugStringA(ctx->_out.data);
}

int _test_exception_filter(const char* thread_name, /*DWORD*/unsigned long code, void *info)
{
    PEXCEPTION_POINTERS ptrs = (PEXCEPTION_POINTERS)info;
    TestContext* ctx = test_try_getcontext();
    _test_subsystem_output_lock(); /* Prevent other test reports. */
    if (ctx)
        _test_context_flush_safe(ctx); /* Print any partial output of failing test */
    _test_report_context(ptrs->ContextRecord);
    /* For access violations, show whether it was a bad read/write and where */
    if (code == EXCEPTION_ACCESS_VIOLATION && ptrs && ptrs->ExceptionRecord &&
        ptrs->ExceptionRecord->NumberParameters >= 2) {
        safe_print(ptrs->ExceptionRecord->ExceptionInformation[0] ? "Attempted to WRITE to address 0x"
                                                                  : "Attempted to READ address 0x");
        safe_print_x((unsigned long long)ptrs->ExceptionRecord->ExceptionInformation[1]);
        safe_print("\n");
    }

    if (stubs_active()) {
        if (!thread_name) { /* Main thread... */
           const char* last_test = ctx ? ctx->current_id : NULL;
           if (last_test && !*last_test) last_test = NULL;
           if (!last_test) last_test = "before first test / after last test";
            safe_print("self-test aborted at <");
            safe_print(last_test);
        } else {
            safe_print("self-test aborted due to crash in thread <");
            safe_print(thread_name);
        }
    } else {
        if (!thread_name) thread_name = "main thread";
        safe_print("Unhandled exception in thread <");
        safe_print(thread_name);
    }
    safe_print(">: exception 0x");
    safe_print_x(code);
    safe_print(" (");
    safe_print(exception_name(code));
    safe_print(")\n");
    if (stubs_active()) {
        safe_print("subsequent tests are skipped.\n");
        if (!IsDebuggerPresent())
            ExitProcess(3);
    }

    if (!IsDebuggerPresent())
        gle_warnif(!app_MessageBoxW(test_app(), NULL, L"Attach debugger", L"Media viewer (CRASH)", MB_OK | MB_ICONERROR));
    _test_subsystem_output_unlock();
    return EXCEPTION_CONTINUE_SEARCH;
}

/* Invariant check (app_assert): prints the failing expression, the source
 * location and the test that was running. In self-test mode the run stops
 * there; otherwise the message goes to a dialog and the process breaks
 * into the debugger. */
__declspec(noreturn) void _app_assert(const char* expr, const char* file, int line, const char* func)
{
    CONTEXT ctx;
    RtlCaptureContext(&ctx);
    const char* last_test = NULL;
    if (stubs_active()) {
        TestContext* ctx = test_try_getcontext();
        const char* last_test = ctx ? ctx->current_id : NULL;
        if (!last_test) last_test = "before first test / after last test / in other thread";
        _test_subsystem_output_lock(); /* Prevent other test reports. */
        if (ctx)
            _test_context_flush_safe(ctx); /* Print any partial output of failing test */
    }
restart:
    _test_report_context(&ctx);
    safe_print(file);
    safe_print("(");
    safe_print_d(line);
    safe_print("): ");
    safe_print(func);
    safe_print(": assertion failure");
    if (last_test) {
        safe_print(" during test <");
        safe_print(last_test);
        safe_print(">");
    }
    safe_print(": ");
    safe_print(expr);
    safe_print("\n");
    if (stubs_active()) {
        safe_print("subsequent tests were skipped\n");
        if (!IsDebuggerPresent())
            ExitProcess(6);
    }
    if (!IsDebuggerPresent()) {
        show_messagebox("%s(%d): %s: assertion failure%s%s%s: %s\n",
                        file, line, func,
                        last_test ? " during test <" : "",
                        last_test ? last_test : "",
                        last_test ? ">" : "", expr);
    }
    __debugbreak(); /* Let a human attach a debugger */
    goto restart; /* Re-print message (now presumably piped to debugger stdout) */
#undef MSG_FMT
#undef MSG_ARGS
}


#ifdef _DEBUG
static void gle_output_string(const char* s)
{
    if (!s) return;
    OutputDebugStringA(s);
    if (stubs_active()) test_context_printf("%s", s);
}

static void gle_output_int(int v)
{
    char buf[128]; // Enough for any sizeof(int)
    sprintf(buf, "%d", v);
    gle_output_string(buf);
}

void _gle_emit_warning(const char* expr, const char* file, int line, const char* func)
{
    DWORD err = GetLastError();
    if (err == 0)
        return; /* Deal with functions that return error-values but don't set errors. */
    if (!stubs_active() && !IsDebuggerPresent())
        return;
    if (stubs_active()) _test_subsystem_output_lock();
    gle_output_string("[warn:");
    const TestContext* ctx = test_try_getcontext();
    if (ctx) {
        gle_output_string(ctx->current_id);
        gle_output_string(":");
    }
    gle_output_string(test_simplify_file(file));
    gle_output_string(":");
    gle_output_int(line);
    if (func) {
        gle_output_string(":");
        gle_output_string(func);
    }
    gle_output_string("]: unexpected error in 'gle_warnif(");
    gle_output_string(expr);
    gle_output_string(")': ");
    char *gle_message = win_error_text(err);
    gle_output_string(gle_message);
    free(gle_message);
    gle_output_string("\n");
    if (stubs_active()) _test_subsystem_output_unlock();
}


void test_dump_thread_stacks(void)
{
    DWORD pid = GetCurrentProcessId();
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, pid);
    if (snap == INVALID_HANDLE_VALUE) {
        char* why = win_error_text(GetLastError());
        safe_print("snapshot failed: ");
        safe_print(why);
        safe_print("\n");
        free(why);
        return;
    }

    THREADENTRY32 te;
    te.dwSize = sizeof te;
    if (Thread32First(snap, &te)) {
        do {
            if (te.th32OwnerProcessID == pid && te.th32ThreadID != GetCurrentThreadId()) {
                HANDLE th = OpenThread(THREAD_GET_CONTEXT | THREAD_SUSPEND_RESUME, FALSE, te.th32ThreadID);
                if (!th) {
                    char* why = win_error_text(GetLastError());
                    safe_print("  OpenThread(");
                    safe_print_u(te.th32ThreadID);
                    safe_print(") failed: ");
                    safe_print(why);
                    safe_print("\n");
                    free(why);
                } else {
                    safe_print("Thread ");
                    safe_print_u(te.th32ThreadID);
                    safe_print(" (0x");
                    safe_print_x(te.th32ThreadID);
                    safe_print("):\n");
                    CONTEXT c;
                    memset(&c, 0, sizeof c);
                    c.ContextFlags = CONTEXT_FULL;
                    (void)SuspendThread(th);
                    if (GetThreadContext(th, &c)) {
                        print_stack(&c);
                    } else {
                        char *why = win_error_text(GetLastError());
                        safe_print("  Unable to query context: ");
                        safe_print(why);
                        safe_print("\n");
                        free(why);
                    }
                    (void)ResumeThread(th);
                    (void)CloseHandle(th);
                }
            }
            te.dwSize = sizeof te;
        } while (Thread32Next(snap, &te));
    }
    (void)CloseHandle(snap);
}
#endif // _DEBUG
