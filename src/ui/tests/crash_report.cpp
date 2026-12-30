// Prints a symbolised stack trace when a test process crashes (no debugger needed).
#include <windows.h>

#include <dbghelp.h>

#include <cstdio>

namespace {

LONG WINAPI on_crash(EXCEPTION_POINTERS* ep) {
    std::printf("\n*** crash: exception 0x%08lX at %p\n", ep->ExceptionRecord->ExceptionCode,
                ep->ExceptionRecord->ExceptionAddress);
    HANDLE process = GetCurrentProcess();
    HANDLE thread = GetCurrentThread();
    SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES);
    SymInitialize(process, nullptr, TRUE);
    CONTEXT ctx = *ep->ContextRecord;
    STACKFRAME64 frame{};
    frame.AddrPC.Offset = ctx.Rip;
    frame.AddrPC.Mode = AddrModeFlat;
    frame.AddrFrame.Offset = ctx.Rbp;
    frame.AddrFrame.Mode = AddrModeFlat;
    frame.AddrStack.Offset = ctx.Rsp;
    frame.AddrStack.Mode = AddrModeFlat;
    for (int i = 0; i < 40; ++i) {
        if (!StackWalk64(IMAGE_FILE_MACHINE_AMD64, process, thread, &frame, &ctx, nullptr, SymFunctionTableAccess64,
                         SymGetModuleBase64, nullptr))
            break;
        alignas(SYMBOL_INFO) char buf[sizeof(SYMBOL_INFO) + 512];
        auto* sym = reinterpret_cast<SYMBOL_INFO*>(buf);
        sym->SizeOfStruct = sizeof(SYMBOL_INFO);
        sym->MaxNameLen = 511;
        DWORD64 disp = 0;
        IMAGEHLP_LINE64 line{sizeof line};
        DWORD ldisp = 0;
        const bool have_sym = SymFromAddr(process, frame.AddrPC.Offset, &disp, sym);
        const bool have_line = SymGetLineFromAddr64(process, frame.AddrPC.Offset, &ldisp, &line);
        std::printf("  #%02d %s", i, have_sym ? sym->Name : "?");
        if (have_line) std::printf("  %s:%lu", line.FileName, line.LineNumber);
        std::printf("\n");
    }
    std::fflush(stdout);
    return EXCEPTION_CONTINUE_SEARCH;
}

const bool installed = (SetUnhandledExceptionFilter(on_crash), true);

} // namespace
