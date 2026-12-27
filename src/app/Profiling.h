#pragma once

#include <QList>
#include <QPair>
#include <QString>

namespace r6::profiling {

/// Lightweight startup timeline (milliseconds since main() was entered).
void startClock();
void mark(const QString &name);
QList<QPair<QString, double>> marks();
/// Milliseconds between process creation (as reported by Windows) and main().
double processToMainMs();
/// Working set and private bytes in MB.
QPair<double, double> memoryMb();

} // namespace r6::profiling
