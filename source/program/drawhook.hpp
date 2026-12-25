#pragma once
#include "nvn/nvn.h"

// Reference 6.1
namespace drawhook {
    PFNNVNGENERICFUNCPTRPROC Wrap(const char* name, PFNNVNGENERICFUNCPTRPROC real);
}
