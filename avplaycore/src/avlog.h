#ifndef AVLOG_H
#define AVLOG_H

#include <string>

enum AvLogLevel {
    AVLOG_DEBUG = 0,
    AVLOG_INFO,
    AVLOG_WARN,
    AVLOG_ERROR
};

namespace AVLOG {

typedef void (*FuncAVLog)(const char *utf8Msg);
void setLogHandler(FuncAVLog fu);

void write(int level, const char *fmt, ...);

std::string format(const char *fmt, ...);

}

#define AV_DEBUG(...) ::AVLOG::write(AVLOG_DEBUG, __VA_ARGS__)
#define AV_INFO(...)  ::AVLOG::write(AVLOG_INFO,  __VA_ARGS__)
#define AV_WARN(...)  ::AVLOG::write(AVLOG_WARN,  __VA_ARGS__)
#define AV_ERROR(...) ::AVLOG::write(AVLOG_ERROR, __VA_ARGS__)

#endif // AVLOG_H
