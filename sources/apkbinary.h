#pragma once

#include <QCache>
#include <QDateTime>
#include <QFileInfo>
#include <QMutex>
#include <QSharedPointer>
#include <QThread>
#include <QtEndian>
#include <QtCore/private/qzipreader_p.h>

namespace ApkAnalysis {
using Offset = qint64;

inline void require(bool valid)
{
    if (!valid) throw QStringLiteral("Invalid or truncated Android data.");
}

struct Reader {
    QByteArrayView data;
    void check(Offset pos, Offset length) const {
        require(pos >= 0 && length >= 0 && pos <= data.size() && length <= data.size() - pos);
    }
    Reader slice(Offset pos, Offset length) const {
        check(pos, length);
        return {data.sliced(pos, length)};
    }
    quint8 u8(Offset pos) const { check(pos, 1); return quint8(data.at(pos)); }
    quint16 u16(Offset pos) const { check(pos, 2); return qFromLittleEndian<quint16>(data.data() + pos); }
    quint32 u32(Offset pos) const { check(pos, 4); return qFromLittleEndian<quint32>(data.data() + pos); }
};

inline QByteArray readEntry(QZipReader &zip, const QString &name, Offset limit)
{
    for (const auto &file : zip.fileInfoList()) {
        if (file.filePath != name) continue;
        if (!file.isFile || file.isSymLink || file.size < 1 || file.size > limit)
            throw QStringLiteral("Unsupported or oversized entry: ") + name;
        auto data = zip.fileData(name);
        require(data.size() == file.size);
        return data;
    }
    throw QStringLiteral("Missing entry: ") + name;
}

// Cache immutable results, never open archives. Readers in other windows can
// keep a snapshot alive after eviction without holding the cache lock.
template<typename T, typename Load>
QSharedPointer<const T> cached(const QString &path, const QString &entry, Load load)
{
    using Ptr = QSharedPointer<const T>;
    static QCache<QString, Ptr> cache(64 * 1024);
    static QMutex mutex;
    const QFileInfo file(path);
    const auto key = file.absoluteFilePath() + QChar::Null + QString::number(file.size()) + "/"
        + QString::number(file.lastModified().toMSecsSinceEpoch()) + "/" + entry;
    {
        QMutexLocker lock(&mutex);
        if (auto hit = cache.object(key)) return *hit;
    }
    auto result = QSharedPointer<T>::create();
    try {
        load(*result);
        if (QThread::currentThread()->isInterruptionRequested()) throw QStringLiteral("Cancelled.");
        QMutexLocker lock(&mutex);
        cache.insert(key, new Ptr(result), qMax<qsizetype>(16, result->cost / 1024));
    } catch (const QString &message) {
        *result = T{};
        result->error = message;
    }
    return result;
}
}
