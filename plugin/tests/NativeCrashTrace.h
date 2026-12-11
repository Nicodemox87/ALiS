// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// Test executable only: retain native crash evidence instead of a silent exit.
#ifdef _WIN32
#include <windows.h>
#include <dbghelp.h>
#include <cstdio>
inline LONG WINAPI alisTestCrashTrace(EXCEPTION_POINTERS* error){
    auto process=GetCurrentProcess();SymSetOptions(SYMOPT_LOAD_LINES|SYMOPT_DEFERRED_LOADS);
    SymInitialize(process,nullptr,TRUE);
    std::fprintf(stderr,"[native-test-crash] exception=0x%08lx address=%p\n",error->ExceptionRecord->ExceptionCode,error->ExceptionRecord->ExceptionAddress);
    CONTEXT context=*error->ContextRecord;STACKFRAME64 frame{};
    frame.AddrPC.Offset=context.Rip;frame.AddrPC.Mode=AddrModeFlat;
    frame.AddrFrame.Offset=context.Rbp;frame.AddrFrame.Mode=AddrModeFlat;
    frame.AddrStack.Offset=context.Rsp;frame.AddrStack.Mode=AddrModeFlat;
    for(unsigned i=0;i<32&&frame.AddrPC.Offset;++i){
        alignas(SYMBOL_INFO) char storage[sizeof(SYMBOL_INFO)+MAX_SYM_NAME]{};
        auto* symbol=reinterpret_cast<SYMBOL_INFO*>(storage);symbol->SizeOfStruct=sizeof(SYMBOL_INFO);symbol->MaxNameLen=MAX_SYM_NAME;
        DWORD64 offset=0;IMAGEHLP_LINE64 line{};line.SizeOfStruct=sizeof(line);DWORD displacement=0;
        if(SymFromAddr(process,frame.AddrPC.Offset,&offset,symbol))std::fprintf(stderr,"  %s + 0x%llx",symbol->Name,offset);
        else std::fprintf(stderr,"  0x%llx",frame.AddrPC.Offset);
        if(SymGetLineFromAddr64(process,frame.AddrPC.Offset,&displacement,&line))std::fprintf(stderr," %s:%lu",line.FileName,line.LineNumber);
        std::fprintf(stderr,"\n");
        if(!StackWalk64(IMAGE_FILE_MACHINE_AMD64,process,GetCurrentThread(),&frame,&context,nullptr,SymFunctionTableAccess64,SymGetModuleBase64,nullptr))break;
    }
    std::fflush(stderr);return EXCEPTION_EXECUTE_HANDLER;
}
inline void installAlisTestCrashTrace(){SetUnhandledExceptionFilter(alisTestCrashTrace);}
#else
inline void installAlisTestCrashTrace(){}
#endif
