#pragma once

#include <QString>
#include <functional>

class QWidget;

namespace ToolTask {
using Progress = std::function<void(int, const QString &)>;
using Job = std::function<bool(const Progress &)>;
enum Result { Succeeded, Failed, Cancelled };
Result run(QWidget *parent, const QString &title, const Job &job, bool cancellable = true);
}
