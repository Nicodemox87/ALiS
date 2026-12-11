// SPDX-License-Identifier: GPL-2.0-or-later
#include "ProcessMemoryLimit.h"
#include <QCoreApplication>
#include <vector>
#include <iostream>
int main(int argc,char** argv){QCoreApplication app(argc,argv);if(!alis::ProcessMemoryLimit::supported()){std::cout<<"OS_MEMORY_LIMIT_NOT_SUPPORTED_ON_THIS_PLATFORM"<<std::endl;return 0;}
    alis::ProcessMemoryLimit limit;if(!limit.apply(128*1024*1024)){std::cerr<<"Cannot enforce isolated process limit";return 1;}
    std::vector<char> probeAllocation(1024*1024,1);bool refused=false;try{std::vector<char> tooLarge(512*1024*1024,1);}catch(const std::bad_alloc&){refused=true;}
    if(!refused||probeAllocation[0]!=1){std::cerr<<"Hard process allocation limit not enforced";return 1;}
    std::cout<<"PROCESS_MEMORY_LIMIT_PASS commit_ceiling=134217728 oversized_allocation_refused=true"<<std::endl;return 0;
}
