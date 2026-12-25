#pragma once

#include <lib/log/svc_logger.hpp>

// Reference 24.1
#ifdef XC3FSR_DEBUG
inline exl::log::LoggerMgr<
    exl::log::SvcLogger
> Logging;
#else
inline exl::log::LoggerMgr<> Logging;
#endif