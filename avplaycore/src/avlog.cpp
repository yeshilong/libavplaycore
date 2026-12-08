#include "avlog.h"

#include <atomic>
#include <cstdarg>
#include <cstdio>

namespace AVLOG {

std::atomic<FuncAVLog> g_handler{nullptr};

const char *levelTag(int level)
{
    switch (level) {
    case AVLOG_DEBUG: return "D";
    case AVLOG_INFO:  return "I";
    case AVLOG_WARN:  return "W";
    case AVLOG_ERROR: return "E";
    default:          return "?";
    }
}

void setLogHandler(FuncAVLog fu)
{
    g_handler.store(fu, std::memory_order_relaxed);
}

void write(int level, const char *fmt, ...)
{
    char buf[2048];

    if (!fmt)
        buf[0] = '\0';
    else {
        va_list ap;
        va_start(ap, fmt);
        std::vsnprintf(buf, sizeof(buf), fmt, ap);
        va_end(ap);
    }

    FuncAVLog h = g_handler.load(std::memory_order_relaxed);
    if (h)
        h(buf);
    else{
        std::fprintf(stderr, "[%s] %s\n", levelTag(level), buf);
        std::fflush(stderr);
    }
}

std::string format(const char *fmt, ...)
{
    char buf[1024];
    if (!fmt)
        return std::string();

    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    return std::string(buf);
}

}
