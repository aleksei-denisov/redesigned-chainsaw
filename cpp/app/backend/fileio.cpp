#include "backend/fileio.h"

#include <QFile>
#include <QTemporaryDir>
#include <exception>

namespace app::fileio {

namespace {

QString stagedName(const QUrl& url) {
    const QString name = displayName(url);
    const int dot = name.lastIndexOf('.');
    return QStringLiteral("data") + (dot >= 0 ? name.mid(dot) : QString());
}

QString opening(const QUrl& url, const QString& why) {
    return QStringLiteral("Cannot open %1: %2").arg(displayName(url), why);
}

}  // namespace

QString displayName(const QUrl& url) {
    if (url.isLocalFile()) return QUrl::fromLocalFile(url.toLocalFile()).fileName();
    QString name = url.fileName();                       // content://…/document/primary%3ADocuments%2Fa.json
    name = QUrl::fromPercentEncoding(name.toUtf8());
    name = name.mid(name.lastIndexOf(':') + 1);
    name = name.mid(name.lastIndexOf('/') + 1);
    return name.isEmpty() ? url.toString() : name;
}

bool read(const QUrl& url, const std::function<void(const std::string&)>& use, QString* error) {
    try {
        if (url.isLocalFile()) {
            use(url.toLocalFile().toStdString());
            return true;
        }
        QFile source(url.toString());
        if (!source.open(QIODevice::ReadOnly)) {
            if (error) *error = opening(url, source.errorString());
            return false;
        }
        const QByteArray bytes = source.readAll();
        QTemporaryDir dir;
        QFile staged(dir.filePath(stagedName(url)));
        if (!dir.isValid() || !staged.open(QIODevice::WriteOnly) || staged.write(bytes) != bytes.size()) {
            if (error) *error = QStringLiteral("Cannot stage %1 for reading").arg(displayName(url));
            return false;
        }
        staged.close();
        use(staged.fileName().toStdString());
        return true;
    } catch (const std::exception& e) {
        if (error) *error = QString::fromUtf8(e.what());
        return false;
    }
}

bool write(const QUrl& url, const std::function<void(const std::string&)>& produce, QString* error) {
    try {
        if (url.isLocalFile()) {
            produce(url.toLocalFile().toStdString());
            return true;
        }
        QTemporaryDir dir;
        if (!dir.isValid()) {
            if (error) *error = QStringLiteral("Cannot stage %1 for writing").arg(displayName(url));
            return false;
        }
        const QString local = dir.filePath(stagedName(url));
        produce(local.toStdString());
        QFile staged(local);
        if (!staged.open(QIODevice::ReadOnly)) {
            if (error) *error = QStringLiteral("Cannot read back the staged file");
            return false;
        }
        const QByteArray bytes = staged.readAll();
        QFile target(url.toString());
        if (!target.open(QIODevice::WriteOnly | QIODevice::Truncate) || target.write(bytes) != bytes.size()
            || !target.flush()) {
            if (error) *error = QStringLiteral("Could not save %1: %2").arg(displayName(url), target.errorString());
            return false;
        }
        return true;
    } catch (const std::exception& e) {
        if (error) *error = QString::fromUtf8(e.what());
        return false;
    }
}

}  // namespace app::fileio
