#include "storage.h"

#include "controls.h"
#include "general.h"
#include "page.h"
#include "system.h"
#include "theme/theme.h"

#include <KFormat>
#include <KIO/EmptyTrashJob>
#include <KLocalizedString>

#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QVBoxLayout>
#include <QtConcurrent>

#include <algorithm>
#include <cmath>
#include <memory>

namespace Storage
{
bool isListedVolume(const QString &device, const QString &mountPoint)
{
    if (!device.startsWith(QLatin1String("/dev/")) || device.startsWith(QLatin1String("/dev/loop"))) {
        return false;
    }
    for (const char *boot : {"/boot", "/efi"}) {
        const QLatin1String b(boot);
        if (mountPoint == b || mountPoint.startsWith(b + QLatin1Char('/'))) {
            return false;
        }
    }
    return true;
}

qint64 parseSize(const QString &text)
{
    // A comma decimal too, in case the program wasn't run in the C locale.
    static const QRegularExpression re(QStringLiteral("^\\s*([0-9]+(?:[.,][0-9]+)?)\\s*([KMGTP]?)i?B\\b"));
    const auto m = re.match(text);
    if (!m.hasMatch()) {
        return 0;
    }
    const double value = QString(m.captured(1)).replace(QLatin1Char(','), QLatin1Char('.')).toDouble();
    static const QString units = QStringLiteral("KMGTP");
    const int power = m.captured(2).isEmpty() ? 0 : int(units.indexOf(m.captured(2))) + 1;
    return qint64(std::llround(value * std::pow(1024.0, power)));
}

qint64 paccacheSavings(const QString &output)
{
    static const QRegularExpression re(QStringLiteral("disk space saved:\\s*(.+)"));
    const auto m = re.match(output);
    return m.hasMatch() ? parseSize(m.captured(1)) : 0;
}

namespace
{
bool isOld(const QFileInfo &fi, const QDateTime &oldBefore)
{
    return oldBefore.isValid() && std::max(fi.lastRead(), fi.lastModified()) < oldBefore;
}

template<typename F>
void forEachFile(const QString &dir, const std::atomic_bool *cancel, F f)
{
    QDirIterator it(dir, QDir::Files | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        if (cancel && cancel->load()) {
            return;
        }
        const QFileInfo fi = it.nextFileInfo();
        if (!fi.isSymLink()) {
            f(fi);
        }
    }
}
} // namespace

DirSize measure(const QString &dir, const QDateTime &oldBefore, const std::atomic_bool *cancel)
{
    DirSize s;
    forEachFile(dir, cancel, [&](const QFileInfo &fi) {
        s.total += fi.size();
        if (isOld(fi, oldBefore)) {
            s.old += fi.size();
        }
    });
    return s;
}

qint64 removeOld(const QString &dir, const QDateTime &oldBefore, const std::atomic_bool *cancel)
{
    qint64 freed = 0;
    forEachFile(dir, cancel, [&](const QFileInfo &fi) {
        if (isOld(fi, oldBefore) && QFile::remove(fi.filePath())) {
            freed += fi.size();
        }
    });
    return freed;
}
} // namespace Storage

namespace
{
const QColor Gray(142, 142, 147);
const QColor TrashColor(142, 142, 147);
const QColor CacheColor(255, 149, 0);
const QColor PackageColor(0, 122, 255);
const QColor OtherColor(175, 82, 222);
const QString PackageCache = QStringLiteral("/var/cache/pacman/pkg");
constexpr int OldDays = 30;

QString sizeText(qint64 bytes)
{
    return KFormat().formatByteSize(double(bytes), 1);
}

// Run a program in the C locale, so its numbers and labels can be parsed.
QStringList cLocale(const QString &program, const QStringList &args)
{
    return QStringList{QStringLiteral("LC_ALL=C"), program} + args;
}

// macOS-style stacked usage bar: coloured segments, then the free space.
class UsageBar : public QWidget
{
public:
    struct Segment {
        qint64 bytes;
        QColor color;
    };

    explicit UsageBar(QWidget *parent = nullptr)
        : QWidget(parent)
    {
        setFixedHeight(18);
    }

    void setSegments(qint64 total, const QList<Segment> &segments)
    {
        m_total = total;
        m_segments = segments;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        const Theme *t = Theme::self();
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        QPainterPath clip;
        clip.addRoundedRect(r, 5, 5);
        p.fillPath(clip, t->controlBg());
        p.setClipPath(clip);
        qreal x = r.left();
        for (const Segment &s : m_segments) {
            if (m_total <= 0 || s.bytes <= 0) {
                continue;
            }
            const qreal w = r.width() * qreal(s.bytes) / qreal(m_total);
            p.fillRect(QRectF(x, r.top(), w, r.height()), s.color);
            x += w;
            // Hairline gap between segments, as in macOS.
            p.fillRect(QRectF(x - 0.5, r.top(), 1, r.height()), t->cardBg());
        }
        p.setClipping(false);
        p.setPen(QPen(t->controlBorder(), 1));
        p.setBrush(Qt::NoBrush);
        p.drawPath(clip);
    }

private:
    qint64 m_total = 0;
    QList<Segment> m_segments;
};
} // namespace

// Storage: how full each disk is, and the space that can safely be given back (Trash, old
// app caches, old package versions, packages nothing needs any more). Nothing is removed
// without asking in the row first; removing packages happens in a terminal, so pacman shows
// exactly what goes.
class StoragePage : public SettingsPage
{
public:
    explicit StoragePage(QWidget *parent)
        : SettingsPage(parent)
        , m_cancel(std::make_shared<std::atomic_bool>(false))
        , m_cacheDir(QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation))
        , m_trashDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/Trash"))
        , m_hasPacman(Sys::hasProgram(QStringLiteral("pacman")))
    {
        m_disks = addCard();

        Card *clean = addCard(i18n("Recommendations"), i18n("Sizes count only your own Trash and caches. Package changes ask for your password."));
        m_trash = addCleanupRow(clean, QStringLiteral("user-trash"), TrashColor, i18n("Trash"));
        m_caches = addCleanupRow(clean, QStringLiteral("system-file-manager"), CacheColor, i18n("App Caches"));
        if (m_hasPacman) {
            m_packages = addCleanupRow(clean, QStringLiteral("package"), PackageColor, i18n("Package Cache"));
            m_orphans = addCleanupRow(clean, QStringLiteral("package"), Gray, i18n("Unneeded Packages"));
        }
        addStretch();

        buildDisks();
        refresh();
    }

    ~StoragePage() override
    {
        m_cancel->store(true);
    }

    void activated() override
    {
        buildDisks();
        if (m_lastRefresh.isValid() && m_lastRefresh.elapsed() > 30000) {
            refresh();
        }
    }

private:
    Row *addCleanupRow(Card *card, const QString &icon, const QColor &tint, const QString &text)
    {
        Row *row = card->addRow(text, nullptr, i18n("Calculating…"));
        row->setLeading(new IconTile(icon, tint, 28));
        return row;
    }

    // --- Disks

    struct Volume {
        QStorageInfo info;
        QString name;
    };

    QList<Volume> volumes() const
    {
        // One entry per device: btrfs subvolumes and bind mounts share the shortest mount point.
        QHash<QString, QStorageInfo> byDevice;
        for (const QStorageInfo &s : QStorageInfo::mountedVolumes()) {
            const QString device = QString::fromLocal8Bit(s.device());
            if (!s.isValid() || !s.isReady() || s.bytesTotal() <= 0 || !Storage::isListedVolume(device, s.rootPath())) {
                continue;
            }
            const auto it = byDevice.constFind(device);
            if (it == byDevice.constEnd() || s.rootPath().size() < it->rootPath().size()) {
                byDevice.insert(device, s);
            }
        }
        const QString homeDevice = QString::fromLocal8Bit(QStorageInfo(QDir::homePath()).device());
        QList<Volume> out;
        for (const QStorageInfo &s : std::as_const(byDevice)) {
            QString name = s.rootPath() == QLatin1String("/") ? i18n("System") : s.name();
            if (name.isEmpty()) {
                name = QFileInfo(s.rootPath()).fileName();
            }
            out.append({s, name});
        }
        std::sort(out.begin(), out.end(), [&homeDevice](const Volume &a, const Volume &b) {
            const bool ah = QString::fromLocal8Bit(a.info.device()) == homeDevice;
            const bool bh = QString::fromLocal8Bit(b.info.device()) == homeDevice;
            return ah != bh ? ah : a.info.rootPath() < b.info.rootPath();
        });
        return out;
    }

    void buildDisks()
    {
        m_disks->clear();
        const QString homeDevice = QString::fromLocal8Bit(QStorageInfo(QDir::homePath()).device());
        const bool packagesHere = QString::fromLocal8Bit(QStorageInfo(PackageCache).device()) == homeDevice;
        const QList<Volume> list = volumes();
        for (int i = 0; i < list.size(); ++i) {
            const QStorageInfo &s = list[i].info;
            const qint64 total = s.bytesTotal();
            const qint64 available = s.bytesAvailable();
            const qint64 used = total - available;
            Row *row = m_disks->addRow(list[i].name, Controls::secondaryLabel(i18n("%1 available of %2", sizeText(available), sizeText(total))),
                                       s.rootPath() == QLatin1String("/") ? QString() : s.rootPath());
            row->setLeading(new IconTile(QStringLiteral("drive-harddisk"), Gray, 28));

            auto *bar = new UsageBar;
            auto *box = new QWidget;
            auto *bl = new QVBoxLayout(box);
            bl->setContentsMargins(0, 0, 0, 4);
            bl->setSpacing(8);
            bl->addWidget(bar);
            if (QString::fromLocal8Bit(s.device()) == homeDevice) {
                // The disk your home folder is on: break the used space down.
                QList<UsageBar::Segment> segments;
                QList<QWidget *> legend;
                qint64 known = 0;
                const auto add = [&](qint64 bytes, const QColor &color, const QString &label) {
                    if (bytes <= 0) {
                        return;
                    }
                    segments.append({bytes, color});
                    legend.append(Controls::status(label, color));
                    known += bytes;
                };
                add(m_trashSize, TrashColor, i18n("Trash"));
                add(m_cacheSize.total, CacheColor, i18n("App caches"));
                if (packagesHere) {
                    add(m_packageSize, PackageColor, i18n("Package cache"));
                }
                const qint64 other = std::max<qint64>(0, used - known);
                segments.prepend({other, OtherColor});
                legend.prepend(Controls::status(i18n("Apps, documents and system"), OtherColor));
                bar->setSegments(total, segments);
                auto *legendBox = Controls::hbox(legend);
                static_cast<QHBoxLayout *>(legendBox->layout())->addStretch();
                bl->addWidget(legendBox);
            } else {
                bar->setSegments(total, {{used, OtherColor}});
            }
            m_disks->addWidget(box, false);
        }
        if (Sys::hasProgram(QStringLiteral("filelight"))) {
            auto *open = Controls::button(i18n("Open Filelight…"));
            m_disks->addRow(i18n("Folder sizes"), open, i18n("See which folders take up the most space"));
            connect(open, &QPushButton::clicked, this, []() {
                Sys::runDetached(QStringLiteral("filelight"), {QDir::homePath()});
            });
        }
    }

    // --- Measuring

    template<typename T, typename Work, typename Done>
    void inBackground(Work work, Done done)
    {
        auto *watcher = new QFutureWatcher<T>(this);
        connect(watcher, &QFutureWatcherBase::finished, this, [watcher, done]() {
            done(watcher->result());
            watcher->deleteLater();
        });
        watcher->setFuture(QtConcurrent::run(work));
    }

    void refresh()
    {
        m_lastRefresh.start();
        measureTrash();
        measureCaches();
        if (m_hasPacman) {
            measurePackages();
            findOrphans();
        }
    }

    void measureTrash()
    {
        const auto cancel = m_cancel;
        const QString dir = m_trashDir + QStringLiteral("/files");
        inBackground<Storage::DirSize>(
            [dir, cancel]() {
                return Storage::measure(dir, {}, cancel.get());
            },
            [this](const Storage::DirSize &s) {
                m_trashSize = s.total;
                buildDisks();
                if (s.total <= 0) {
                    idle(m_trash, i18n("The Trash is empty"));
                    return;
                }
                offer(m_trash, i18n("%1 in the Trash", sizeText(s.total)), i18n("Empty Trash…"),
                      i18n("Erase the %1 in the Trash for good? This can't be undone.", sizeText(s.total)), i18n("Empty Trash"), [this]() {
                          auto *job = KIO::emptyTrash();
                          connect(job, &KJob::result, this, [this]() {
                              measureTrash();
                          });
                      });
            });
    }

    void measureCaches()
    {
        const auto cancel = m_cancel;
        const QString dir = m_cacheDir;
        const QDateTime cutoff = QDateTime::currentDateTime().addDays(-OldDays);
        inBackground<Storage::DirSize>(
            [dir, cutoff, cancel]() {
                return Storage::measure(dir, cutoff, cancel.get());
            },
            [this, dir, cutoff](const Storage::DirSize &s) {
                m_cacheSize = s;
                buildDisks();
                if (s.old <= 0) {
                    idle(m_caches, s.total > 0 ? i18n("%1, all in recent use", sizeText(s.total)) : i18n("No cache files"));
                    return;
                }
                offer(m_caches, i18n("%1, of which %2 hasn't been used in a month", sizeText(s.total), sizeText(s.old)), i18n("Clean Up…"),
                      i18n("Delete the %1 of cache files apps haven't used in a month? Apps make them again when they need them.", sizeText(s.old)),
                      i18n("Delete"), [this, dir, cutoff]() {
                          const auto cancel = m_cancel;
                          inBackground<qint64>(
                              [dir, cutoff, cancel]() {
                                  return Storage::removeOld(dir, cutoff, cancel.get());
                              },
                              [this](qint64) {
                                  measureCaches();
                              });
                      });
            });
    }

    void measurePackages()
    {
        const auto cancel = m_cancel;
        inBackground<Storage::DirSize>(
            [cancel]() {
                return Storage::measure(PackageCache, {}, cancel.get());
            },
            [this](const Storage::DirSize &s) {
                m_packageSize = s.total;
                buildDisks();
                if (!Sys::hasProgram(QStringLiteral("paccache"))) {
                    idle(m_packages, i18n("%1 · install pacman-contrib to clean it up", sizeText(s.total)));
                    return;
                }
                // Dry run: what keeping only the newest version of each package would free.
                Sys::run(QStringLiteral("env"), cLocale(QStringLiteral("paccache"), {QStringLiteral("-dk1")}), this,
                         [this, total = s.total](int, const QString &out, const QString &err) {
                             const qint64 saved = Storage::paccacheSavings(out + err);
                             if (saved <= 0) {
                                 idle(m_packages, i18n("%1, no older versions to remove", sizeText(total)));
                                 return;
                             }
                             offer(m_packages, i18n("%1, of which %2 is older package versions", sizeText(total), sizeText(saved)), i18n("Clean Up…"),
                                   i18n("Remove %1 of older package versions? The newest version of each package stays, so you can still "
                                        "reinstall without downloading.",
                                        sizeText(saved)),
                                   i18n("Remove"), [this]() {
                                       // pkexec asks for the password; 126/127 = dismissed or not allowed.
                                       Sys::run(QStringLiteral("pkexec"), {QStringLiteral("paccache"), QStringLiteral("-rk1")}, this,
                                                [this](int, const QString &, const QString &) {
                                                    measurePackages();
                                                });
                                   });
                         });
            });
    }

    void findOrphans()
    {
        Sys::run(QStringLiteral("pacman"), {QStringLiteral("-Qdtq")}, this, [this](int, const QString &out, const QString &) {
            const QStringList names = out.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
            if (names.isEmpty()) {
                idle(m_orphans, i18n("None installed"));
                return;
            }
            Sys::run(QStringLiteral("env"), cLocale(QStringLiteral("pacman"), QStringList{QStringLiteral("-Qi")} + names), this,
                     [this, names](int, const QString &info, const QString &) {
                         qint64 bytes = 0;
                         static const QRegularExpression re(QStringLiteral("^Installed Size\\s*:\\s*(.+)$"), QRegularExpression::MultilineOption);
                         for (auto it = re.globalMatch(info); it.hasNext();) {
                             bytes += Storage::parseSize(it.next().captured(1));
                         }
                         // The terminal shows pacman's own list and asks before removing anything.
                         offer(m_orphans,
                               i18np("%1 package installed as a dependency that nothing needs (%2)",
                                     "%1 packages installed as dependencies that nothing needs (%2)", names.size(), sizeText(bytes)),
                               i18n("Review in Terminal…"), {}, {}, [names]() {
                                   Sys::runInTerminal(QStringLiteral("sudo pacman -Rns ") + names.join(QLatin1Char(' ')));
                               });
                     });
        });
    }

    // --- Rows

    void idle(Row *row, const QString &subtitle)
    {
        row->setSubtitle(subtitle);
        row->setTrailing(nullptr);
    }

    // A button in the row; with a question, clicking it first asks in the row itself.
    void offer(Row *row, const QString &subtitle, const QString &buttonText, const QString &question, const QString &confirmText, std::function<void()> go)
    {
        row->setSubtitle(subtitle);
        auto *button = Controls::button(buttonText);
        row->setTrailing(button);
        connect(button, &QPushButton::clicked, this, [=, this]() {
            if (question.isEmpty()) {
                go();
                return;
            }
            row->setSubtitle(question);
            auto *cancel = Controls::button(i18n("Cancel"));
            auto *ok = Controls::button(confirmText, nullptr, true);
            row->setTrailing(Controls::hbox({cancel, ok}));
            connect(cancel, &QPushButton::clicked, this, [=, this]() {
                offer(row, subtitle, buttonText, question, confirmText, go);
            });
            connect(ok, &QPushButton::clicked, this, [=, this]() {
                idle(row, i18n("Cleaning up…"));
                go();
            });
        });
    }

    std::shared_ptr<std::atomic_bool> m_cancel;
    const QString m_cacheDir;
    const QString m_trashDir;
    const bool m_hasPacman;
    Card *m_disks;
    Row *m_trash;
    Row *m_caches;
    Row *m_packages = nullptr;
    Row *m_orphans = nullptr;
    qint64 m_trashSize = 0;
    Storage::DirSize m_cacheSize;
    qint64 m_packageSize = 0;
    QElapsedTimer m_lastRefresh;
};

SettingsPage *createStoragePage(QWidget *parent)
{
    return new StoragePage(parent);
}
