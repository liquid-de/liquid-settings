#pragma once

#include <QDateTime>
#include <QString>

#include <atomic>

// Helpers of the Storage page, here so the tests can reach them.
namespace Storage
{
// Whether a mounted volume belongs in the disk list: a real block device ("/dev/…", not a
// loop device), and not the boot or EFI partition.
bool isListedVolume(const QString &device, const QString &mountPoint);

// "12.94 GiB", "512.00 KiB", "0.00 B" (pacman's and paccache's binary units) → bytes; 0 if unreadable.
qint64 parseSize(const QString &text);

// Bytes `paccache -d` would free, from its last line
// ("==> finished dry run: 1157 candidates (disk space saved: 12.94 GiB)"); 0 when it found none.
qint64 paccacheSavings(const QString &output);

struct DirSize {
    qint64 total = 0;
    qint64 old = 0; // files neither read nor modified since `oldBefore`
};
// Size of every file under `dir` (symlinks aren't followed). Stops early when `cancel` is set.
DirSize measure(const QString &dir, const QDateTime &oldBefore, const std::atomic_bool *cancel = nullptr);
// Deletes the files under `dir` that measure() counts as old. Returns the bytes freed.
qint64 removeOld(const QString &dir, const QDateTime &oldBefore, const std::atomic_bool *cancel = nullptr);
}
