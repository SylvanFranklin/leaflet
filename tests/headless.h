#pragma once
#include <QByteArray>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>

inline void defaultToOffscreen() {
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
}

// Checks also run inside Qt callbacks, where exceptions cannot propagate to main.
[[noreturn]] inline void failTest(const char *format, ...) {
    va_list args;
    va_start(args, format);
    std::vfprintf(stderr, format, args);
    va_end(args);
    std::fputc('\n', stderr);
    std::exit(EXIT_FAILURE);
}
