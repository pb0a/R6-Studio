#include "app/Profiling.h"

#include <QElapsedTimer>

#ifdef Q_OS_WIN
#include <windows.h>
#include <psapi.h>
#endif

namespace r6::profiling {

namespace {
QElapsedTimer &clock()
{
    static QElapsedTimer t;
    return t;
}
QList<QPair<QString, double>> &store()
{
    static QList<QPair<QString, double>> s;
    return s;
}
double g_processToMain = -1;
} // namespace

void startClock()
{
    clock().start();
#ifdef Q_OS_WIN
    FILETIME creation, exitT, kernel, user, now;
    if (GetProcessTimes(GetCurrentProcess(), &creation, &exitT, &kernel, &user)) {
        GetSystemTimeAsFileTime(&now);
        const auto toU = [](const FILETIME &f) { return (quint64(f.dwHighDateTime) << 32) | f.dwLowDateTime; };
        g_processToMain = double(toU(now) - toU(creation)) / 10000.0;
    }
#endif
}

void mark(const QString &name)
{
    if (clock().isValid())
        store().append({name, clock().nsecsElapsed() / 1e6});
}

QList<QPair<QString, double>> marks() { return store(); }

double processToMainMs() { return g_processToMain; }

QPair<double, double> memoryMb()
{
#ifdef Q_OS_WIN
    PROCESS_MEMORY_COUNTERS_EX pmc{};
    pmc.cb = sizeof(pmc);
    if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&pmc), sizeof(pmc)))
        return {pmc.WorkingSetSize / (1024.0 * 1024.0), pmc.PrivateUsage / (1024.0 * 1024.0)};
#endif
    return {0, 0};
}

} // namespace r6::profiling
