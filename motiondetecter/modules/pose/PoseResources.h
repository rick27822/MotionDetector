#pragma once
#include <QString>
namespace pose {
// Explicit paths are authoritative. Defaults work from source builds and app bundles.
QString modelResourcePath(const QString &configured = {});
QString runtimeResourcePath(const QString &configured = {}, const QString &model = {});
}
