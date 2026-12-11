// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "MemorySafety.h"
#include <limits>
namespace alis {
// Hard limit for THIS isolated worker, never for CloudCompare or other apps.
// Windows supports nested jobs on the supported Windows 10/11 platforms.
class ProcessMemoryLimit {
#ifdef _WIN32
    HANDLE job=nullptr;
#endif
public:
    ProcessMemoryLimit()=default;
    ProcessMemoryLimit(const ProcessMemoryLimit&)=delete;
    ProcessMemoryLimit& operator=(const ProcessMemoryLimit&)=delete;
    static bool supported(){
#ifdef _WIN32
        return true;
#else
        return false;
#endif
    }
    bool apply(std::uint64_t bytes){
#ifdef _WIN32
        if(job||bytes<64*1024*1024||bytes>std::numeric_limits<SIZE_T>::max())return false;
        job=CreateJobObjectW(nullptr,nullptr);if(!job)return false;
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit={};limit.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_PROCESS_MEMORY;limit.ProcessMemoryLimit=SIZE_T(bytes);
        if(SetInformationJobObject(job,JobObjectExtendedLimitInformation,&limit,sizeof(limit))&&AssignProcessToJobObject(job,GetCurrentProcess()))return true;
        CloseHandle(job);job=nullptr;return false;
#else
        (void)bytes;return false;
#endif
    }
    ~ProcessMemoryLimit(){
#ifdef _WIN32
        if(job)CloseHandle(job);
#endif
    }
};
}
