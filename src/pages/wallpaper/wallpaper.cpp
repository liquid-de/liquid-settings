#include "controls.h"
#include "registry.h"
#include "system.h"

#include <KConfigGroup>
#include <KLocalizedString>
#include <KSharedConfig>

#include <QTimer>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDir>
#include <QDirIterator>
#include <QFileDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QImageReader>
#include <QMessageBox>
#include <QStandardPaths>
#include <QUrl>
#include <QtConcurrent>

namespace
{
const QStringList imageFilters{QStringLiteral("*.jpg"), QStringLiteral("*.jpeg"), QStringLiteral("*.png"), QStringLiteral("*.webp"),
                               QStringLiteral("*.avif"), QStringLiteral("*.jxl"), QStringLiteral("*.svg"), QStringLiteral("*.heic")};

struct Wallpaper {
    QString path;  // image file, or a wallpaper package directory
    QString image; // the file to preview
    QString name;
};

// Picks the largest image of a wallpaper package (contents/images/<WxH>.ext).
QString packageImage(const QString &dir)
{
    QDir images(dir + QStringLiteral("/contents/images"));
    QString best;
    qint64 bestArea = 0;
    for (const QString &f : images.entryList(imageFilters, QDir::Files)) {
        const QStringList wh = QFileInfo(f).completeBaseName().split(QLatin1Char('x'));
        const qint64 area = wh.size() == 2 ? qint64(wh[0].toInt()) * wh[1].toInt() : 1;
        if (area > bestArea) {
            bestArea = area;
            best = images.filePath(f);
        }
    }
    return best;
}

QStringList userFolders()
{
    const KConfigGroup g(KSharedConfig::openConfig(), QStringLiteral("Wallpaper"));
    return g.readEntry("Folders", QStringList{QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) + QStringLiteral("/Wallpapers")});
}

QList<Wallpaper> findWallpapers()
{
    QList<Wallpaper> out;
    QSet<QString> seen;
    // Installed wallpaper packages and plain images.
    for (const QString &base : QStandardPaths::locateAll(QStandardPaths::GenericDataLocation, QStringLiteral("wallpapers"), QStandardPaths::LocateDirectory)) {
        const QDir d(base);
        for (const QFileInfo &fi : d.entryInfoList(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot, QDir::Name)) {
            if (seen.contains(fi.fileName())) {
                continue;
            }
            if (fi.isDir()) {
                const QString img = packageImage(fi.absoluteFilePath());
                if (!img.isEmpty()) {
                    seen.insert(fi.fileName());
                    QString name = fi.fileName();
                    KSharedConfig::Ptr md = KSharedConfig::openConfig(fi.absoluteFilePath() + QStringLiteral("/metadata.desktop"), KConfig::SimpleConfig);
                    name = md->group(QStringLiteral("Desktop Entry")).readEntry("Name", name);
                    out.append({fi.absoluteFilePath(), img, name});
                }
            } else if (QDir::match(imageFilters, fi.fileName())) {
                seen.insert(fi.fileName());
                out.append({fi.absoluteFilePath(), fi.absoluteFilePath(), fi.completeBaseName()});
            }
        }
    }
    for (const QString &folder : userFolders()) {
        QDirIterator it(folder, imageFilters, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QFileInfo fi(it.next());
            out.append({fi.absoluteFilePath(), fi.absoluteFilePath(), fi.completeBaseName()});
        }
    }
    return out;
}

QImage thumbnail(const QString &path, const QSize &size)
{
    QImageReader r(path);
    r.setAutoTransform(true);
    const QSize s = r.size();
    if (s.isValid()) {
        r.setScaledSize(s.scaled(size * 2, Qt::KeepAspectRatioByExpanding));
    }
    return r.read();
}

void applyLockScreen(const QString &image)
{
    KSharedConfig::Ptr rc = KSharedConfig::openConfig(QStringLiteral("kscreenlockerrc"), KConfig::NoGlobals);
    KConfigGroup g = rc->group(QStringLiteral("Greeter")).group(QStringLiteral("Wallpaper")).group(QStringLiteral("org.kde.image")).group(QStringLiteral("General"));
    g.writeEntry("Image", image, KConfig::Notify);
    g.writeEntry("PreviewImage", image, KConfig::Notify);
    rc->group(QStringLiteral("Greeter")).writeEntry("WallpaperPlugin", QStringLiteral("org.kde.image"), KConfig::Notify);
    rc->sync();
}
} // namespace

// Wallpaper: the desktop picture (all screens) and, optionally, the lock screen.
class WallpaperPage : public SettingsPage
{
public:
    explicit WallpaperPage(QWidget *parent)
        : SettingsPage(parent)
    {
        Card *current = addCard();
        m_current = new ThumbnailPicker(QSize(160, 100));
        m_currentRow = current->addRow(QString(), m_current);
        auto *addPhoto = Controls::button(i18n("Add Photo…"));
        auto *addFolder = Controls::button(i18n("Add Folder…"));
        current->addRow(i18n("Your pictures"), Controls::hbox({addPhoto, addFolder}));
        connect(addPhoto, &QPushButton::clicked, this, &WallpaperPage::pickPhoto);
        connect(addFolder, &QPushButton::clicked, this, &WallpaperPage::pickFolder);

        auto *fill = current->addPopup(i18n("Fill"));
        fill->addItem(i18n("Fill Screen"), 2);
        fill->addItem(i18n("Fit to Screen"), 1);
        fill->addItem(i18n("Stretch to Fill Screen"), 0);
        fill->addItem(i18n("Centre"), 6);
        fill->addItem(i18n("Tile"), 3);
        {
            const KConfigGroup g(KSharedConfig::openConfig(), QStringLiteral("Wallpaper"));
            fill->setCurrentData(g.readEntry("FillMode", 2));
        }
        connect(fill, &QComboBox::activated, this, [fill](int i) {
            const int mode = fill->itemData(i).toInt();
            KConfigGroup g(KSharedConfig::openConfig(), QStringLiteral("Wallpaper"));
            g.writeEntry("FillMode", mode);
            g.sync();
            Sys::plasmaScript(QStringLiteral("desktops().forEach(function(d){ if (d.wallpaperPlugin !== 'org.kde.image') return;"
                                             " d.currentConfigGroup = ['Wallpaper','org.kde.image','General']; d.writeConfig('FillMode', %1); });")
                                  .arg(mode));
        });
        m_lock = current->addSwitch(i18n("Show on the lock screen"));
        {
            const KConfigGroup g(KSharedConfig::openConfig(), QStringLiteral("Wallpaper"));
            m_lock->setCheckedSilently(g.readEntry("LockScreen", true));
        }
        connect(m_lock, &Switch::toggled, this, [this](bool on) {
            KConfigGroup g(KSharedConfig::openConfig(), QStringLiteral("Wallpaper"));
            g.writeEntry("LockScreen", on);
            g.sync();
            if (on && !m_currentPath.isEmpty()) {
                applyLockScreen(imageOf(m_currentPath));
            }
        });

        Card *grid = addCard(i18n("Wallpapers"));
        m_grid = new ThumbnailPicker(QSize(150, 94), true);
        grid->addWidget(m_grid, false);
        connect(m_grid, &ThumbnailPicker::activated, this, [this](int i) {
            apply(m_grid->items().value(i).data.toString());
        });
        addStretch();
        reloadGrid();
    }

    void activated() override
    {
        m_currentPath = Sys::currentWallpaper();
        m_currentRow->setText(QFileInfo(m_currentPath).completeBaseName());
        m_currentRow->setSubtitle(i18n("Current wallpaper"));
        m_current->setItems({{QPixmap::fromImage(thumbnail(imageOf(m_currentPath), QSize(160, 100))), QString(), {}, m_currentPath}});
        m_current->setCurrentIndex(-1);
        m_grid->setCurrentIndex(m_grid->indexOfData(m_currentPath));
    }

private:
    QString imageOf(const QString &path) const
    {
        return QFileInfo(path).isDir() ? packageImage(path) : path;
    }

    void reloadGrid()
    {
        const QList<Wallpaper> walls = findWallpapers();
        QList<ThumbnailPicker::Item> items;
        for (const Wallpaper &w : walls) {
            items.append({QPixmap(), w.name, {}, w.path});
        }
        m_grid->setItems(items);
        m_grid->setCurrentIndex(m_grid->indexOfData(m_currentPath));
        // Thumbnails load in the background.
        for (int i = 0; i < walls.size(); ++i) {
            auto *watcher = new QFutureWatcher<QImage>(this);
            const QString path = walls[i].path;
            connect(watcher, &QFutureWatcher<QImage>::finished, this, [this, watcher, path]() {
                const int index = m_grid->indexOfData(path);
                if (index >= 0) {
                    m_grid->setPixmap(index, QPixmap::fromImage(watcher->result()));
                }
                watcher->deleteLater();
            });
            watcher->setFuture(QtConcurrent::run(thumbnail, walls[i].image, QSize(150, 94)));
        }
    }

    void apply(const QString &path)
    {
        if (path.isEmpty()) {
            return;
        }
        // plasma-apply-wallpaperimage sets the wallpaper on Plasma's desktops and reports success
        // even when there are none. That happens when the activity manager has no current
        // activity, so check first instead of silently doing nothing.
        withDesktops(true, [this, path](const QString &error) {
            if (!error.isEmpty()) {
                QMessageBox::warning(this, i18n("Wallpaper Not Changed"), error);
                return;
            }
            Sys::runDetached(QStringLiteral("plasma-apply-wallpaperimage"), {path});
            if (m_lock->isChecked()) {
                applyLockScreen(imageOf(path));
            }
            m_currentPath = path;
            QTimer::singleShot(600, this, [this]() {
                activated();
            });
        });
    }

    // Calls done with an empty string when Plasma has at least one desktop to put a wallpaper
    // on, or with what's wrong. With repair, a missing current activity is set first.
    void withDesktops(bool repair, std::function<void(const QString &)> done)
    {
        auto msg = QDBusMessage::createMethodCall(QStringLiteral("org.kde.plasmashell"), QStringLiteral("/PlasmaShell"), QStringLiteral("org.kde.PlasmaShell"),
                                                  QStringLiteral("evaluateScript"));
        msg << QStringLiteral("print(desktops().length)");
        Sys::call(msg, this, [this, repair, done](const QDBusMessage &reply) {
            if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
                done(i18n("Plasma isn't responding, so the wallpaper couldn't be set. Log out and back in, then try again."));
                return;
            }
            if (reply.arguments().constFirst().toString().trimmed().toInt() > 0) {
                done(QString());
                return;
            }
            if (repair && restoreCurrentActivity()) {
                // Plasma makes the desktop for the activity when it becomes current.
                QTimer::singleShot(800, this, [this, done]() {
                    withDesktops(false, done);
                });
                return;
            }
            done(i18n("Plasma has no desktop to put the wallpaper on, because no activity is current. "
                      "Log out and back in, then try again."));
        });
    }

    // When the activity manager has activities but none is current (its saved state names an
    // activity that no longer exists), makes the first one current. Returns whether it did.
    static bool restoreCurrentActivity()
    {
        const QString service = QStringLiteral("org.kde.ActivityManager");
        const QString path = QStringLiteral("/ActivityManager/Activities");
        const QString iface = QStringLiteral("org.kde.ActivityManager.Activities");
        auto ask = [&](const QString &method, const QVariantList &args = {}) {
            auto msg = QDBusMessage::createMethodCall(service, path, iface, method);
            msg.setArguments(args);
            return QDBusConnection::sessionBus().call(msg, QDBus::Block, 1500);
        };
        const QDBusMessage current = ask(QStringLiteral("CurrentActivity"));
        if (current.type() != QDBusMessage::ReplyMessage || current.arguments().isEmpty() || !current.arguments().constFirst().toString().isEmpty()) {
            return false;
        }
        const QDBusMessage list = ask(QStringLiteral("ListActivities"));
        const QStringList activities = list.arguments().isEmpty() ? QStringList() : list.arguments().constFirst().toStringList();
        if (activities.isEmpty()) {
            return false;
        }
        const QDBusMessage set = ask(QStringLiteral("SetCurrentActivity"), {activities.constFirst()});
        return set.type() == QDBusMessage::ReplyMessage && !set.arguments().isEmpty() && set.arguments().constFirst().toBool();
    }

    void pickPhoto()
    {
        const QString file = QFileDialog::getOpenFileName(this, i18n("Choose a Picture"), QStandardPaths::writableLocation(QStandardPaths::PicturesLocation),
                                                          i18n("Images (%1)", imageFilters.join(QLatin1Char(' '))));
        if (!file.isEmpty()) {
            apply(file);
        }
    }

    void pickFolder()
    {
        const QString dir = QFileDialog::getExistingDirectory(this, i18n("Add a Folder of Pictures"), QStandardPaths::writableLocation(QStandardPaths::PicturesLocation));
        if (dir.isEmpty()) {
            return;
        }
        KConfigGroup g(KSharedConfig::openConfig(), QStringLiteral("Wallpaper"));
        QStringList folders = userFolders();
        if (!folders.contains(dir)) {
            folders.append(dir);
        }
        g.writeEntry("Folders", folders);
        g.sync();
        reloadGrid();
    }

    ThumbnailPicker *m_current;
    Row *m_currentRow;
    ThumbnailPicker *m_grid;
    Switch *m_lock;
    QString m_currentPath;
};

LIQUID_SETTINGS_PAGE(WallpaperPage, [] {
    PageInfo i;
    i.id = QStringLiteral("wallpaper");
    i.name = i18n("Wallpaper");
    i.icon = QStringLiteral("viewimage");
    i.tint = QColor(50, 173, 230);
    i.category = Category::Desktop;
    i.order = 40;
    i.keywords = {i18n("Background"), i18n("Desktop picture"), i18n("Lock screen"), i18n("Photo")};
    return i;
})
