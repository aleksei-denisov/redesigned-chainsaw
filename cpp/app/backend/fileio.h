#pragma once
// Reading and writing files for the core's path-based functions (`loadConfig`, `saveExperiments`,
// `exportCsv` …), also for Android's storage picker, which returns content:// documents that
// std::ofstream cannot open. A local file is handled in place; any other address is staged
// through a temporary local file and copied with QFile (Qt opens content:// itself).
#include <QString>
#include <QUrl>
#include <functional>
#include <string>

namespace app::fileio {

/// What to show the user: the file name without folders or the document's tree prefix.
QString displayName(const QUrl& url);

/// Calls `use(local path)` with the data at `url`. Returns false and sets `error` when the
/// file cannot be read or `use` throws (the exception text becomes the error).
bool read(const QUrl& url, const std::function<void(const std::string&)>& use, QString* error);

/// Calls `produce(local path)` and stores the result at `url`.
bool write(const QUrl& url, const std::function<void(const std::string&)>& produce, QString* error);

}  // namespace app::fileio
