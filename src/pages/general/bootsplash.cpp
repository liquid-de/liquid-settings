#include "general.h"

#include "controls.h"
#include "page.h"
#include "system.h"

#include <KLocalizedString>
#include <KMessageBox>

#include <QDir>
#include <QFile>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QSettings>

namespace
{
const QString themesDir = QStringLiteral("/usr/share/plymouth/themes");
}

// Boot Splash: the Plymouth theme shown while the computer starts. Changing it needs
// administrator rights and rebuilds the initramfs (plymouth-set-default-theme -R).
class BootSplashPage : public SettingsPage
{
public:
    explicit BootSplashPage(QWidget *parent)
        : SettingsPage(parent)
    {
        if (!Sys::hasProgram(QStringLiteral("plymouth-set-default-theme"))) {
            addCard()->addRow(i18n("Plymouth isn't installed"), nullptr, i18n("Install plymouth to show a splash screen while the computer starts."));
            addStretch();
            return;
        }
        Card *card = addCard(i18n("Splash Screen"));
        m_picker = new ThumbnailPicker(QSize(150, 90), true);
        card->addWidget(m_picker, false);
        m_status = Controls::secondaryLabel(QString());
        m_status->setWordWrap(true);
        card->addRow(i18n("Applying a theme asks for your password and takes a minute: the boot image (initramfs) is rebuilt."), m_status);

        QList<ThumbnailPicker::Item> items;
        const QDir dir(themesDir);
        for (const QString &theme : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
            const QString file = dir.filePath(theme + QLatin1Char('/') + theme + QStringLiteral(".plymouth"));
            if (!QFile::exists(file)) {
                continue;
            }
            QSettings s(file, QSettings::IniFormat);
            const QString name = s.value(QStringLiteral("Plymouth Theme/Name"), theme).toString();
            ThumbnailPicker::Item it;
            it.label = name;
            it.data = theme;
            const QString preview = dir.filePath(theme + QStringLiteral("/preview.png"));
            if (QFile::exists(preview)) {
                it.pixmap = QPixmap(preview);
            } else {
                it.paint = [name](QPainter *p, const QRectF &r) {
                    p->fillRect(r, QColor(12, 12, 14));
                    p->setPen(QColor(255, 255, 255, 200));
                    p->drawText(r.adjusted(6, 6, -6, -6), Qt::AlignCenter | Qt::TextWordWrap, name);
                };
            }
            items.append(it);
        }
        m_picker->setItems(items);
        connect(m_picker, &ThumbnailPicker::activated, this, &BootSplashPage::apply);
        addStretch();
    }

    void activated() override
    {
        if (!m_picker || m_busy) {
            return;
        }
        const QString current = Sys::output(QStringLiteral("plymouth-set-default-theme"), {}).trimmed();
        m_current = current;
        m_picker->setCurrentIndex(m_picker->indexOfData(current));
        m_status->setText(QString());
    }

private:
    void apply(int index)
    {
        const QString theme = m_picker->items().value(index).data.toString();
        if (theme.isEmpty() || theme == m_current) {
            return;
        }
        if (KMessageBox::warningContinueCancel(this,
                                               i18n("Switching the boot splash to “%1” rebuilds the initramfs. Don't turn the computer off until it's done.",
                                                    m_picker->items().value(index).label),
                                               i18n("Change Boot Splash"), KGuiItem(i18n("Change")))
            != KMessageBox::Continue) {
            m_picker->setCurrentIndex(m_picker->indexOfData(m_current));
            return;
        }
        m_busy = true;
        m_picker->setEnabled(false);
        m_status->setText(i18n("Rebuilding the boot image…"));
        Sys::run(QStringLiteral("pkexec"), {QStringLiteral("plymouth-set-default-theme"), QStringLiteral("-R"), theme}, this,
                 [this, theme](int code, const QString &, const QString &err) {
                     m_busy = false;
                     m_picker->setEnabled(true);
                     if (code == 0) {
                         m_current = theme;
                         m_status->setText(i18n("Done. You'll see it the next time the computer starts."));
                     } else {
                         m_status->setText(code == 126 || code == 127 ? i18n("Not changed (authentication was cancelled).") : err.trimmed());
                         m_picker->setCurrentIndex(m_picker->indexOfData(m_current));
                     }
                 });
    }

    ThumbnailPicker *m_picker = nullptr;
    QLabel *m_status = nullptr;
    QString m_current;
    bool m_busy = false;
};

SettingsPage *createBootSplashPage(QWidget *parent)
{
    return new BootSplashPage(parent);
}
