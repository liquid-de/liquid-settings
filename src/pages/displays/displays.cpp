#include "arrangement.h"
#include "controls.h"
#include "registry.h"

#include <KLocalizedString>

#include <KScreen/Config>
#include <KScreen/GetConfigOperation>
#include <KScreen/Mode>
#include <KScreen/Output>
#include <KScreen/SetConfigOperation>

#include <QPainter>
#include <QTimer>

#include <algorithm>
#include <cmath>

SettingsPage *createNightLightPage(QWidget *parent); // nightlight.cpp

namespace
{
QString outputTitle(const KScreen::OutputPtr &o)
{
    if (o->type() == KScreen::Output::Panel) {
        return i18n("Built-in Display");
    }
    const QString model = o->model().trimmed();
    return model.isEmpty() ? o->name() : model;
}

QString sizeText(const QSize &s)
{
    return QStringLiteral("%1 × %2").arg(s.width()).arg(s.height());
}
} // namespace

// Displays: arrangement, resolution, refresh rate, scale, rotation, main display, VRR, HDR
// and brightness per screen (libkscreen). Geometry changes ask to be kept, else revert.
class DisplaysPage : public SettingsPage
{
public:
    explicit DisplaysPage(QWidget *parent)
        : SettingsPage(parent)
    {
        Card *map = addCard();
        m_map = new Arrangement;
        map->addWidget(m_map, false);
        m_screenPicker = new SegmentedControl;
        m_pickerRow = map->addRow(i18n("Display"), m_screenPicker, i18n("Drag the displays above to arrange them"));
        m_map->selected = [this](int id) {
            m_selected = id;
            rebuild();
        };
        m_map->moved = [this](const QHash<int, QPoint> &positions) {
            for (auto it = positions.cbegin(); it != positions.cend(); ++it) {
                if (const KScreen::OutputPtr o = m_config->output(it.key())) {
                    o->setPos(it.value());
                }
            }
            apply(false); // a new arrangement can't leave you without a usable screen
        };
        connect(m_screenPicker, &SegmentedControl::activated, this, [this](int i) {
            m_selected = m_outputIds.value(i, -1);
            rebuild();
        });

        m_confirm = addCard();
        m_confirmRow = m_confirm->addRow(QString());
        auto *keep = Controls::button(i18n("Keep Changes"), nullptr, true);
        auto *revertButton = Controls::button(i18n("Revert"));
        m_confirmRow->setTrailing(Controls::hbox({revertButton, keep}));
        m_confirm->hide();
        connect(keep, &QPushButton::clicked, this, [this]() {
            m_countdown.stop();
            m_backup.reset();
            m_confirm->hide();
        });
        connect(revertButton, &QPushButton::clicked, this, &DisplaysPage::revert);
        m_countdown.setInterval(1000);
        connect(&m_countdown, &QTimer::timeout, this, [this]() {
            if (--m_secondsLeft <= 0) {
                revert();
            } else {
                updateConfirmText();
            }
        });

        m_card = addCard();
        Card *night = addCard();
        night->addNavRow(QStringLiteral("redshift-status-on"), QColor(255, 149, 0), i18n("Night Light"), [this]() {
            openSubPage(QStringLiteral("night-light"));
        });
        m_extra = addCard(i18n("Advanced"));
        addStretch();
        load();
    }

    SettingsPage *createSubPage(const QString &id) override
    {
        return id == QLatin1String("night-light") ? createNightLightPage(this) : nullptr;
    }

private:
    void load()
    {
        auto *op = new KScreen::GetConfigOperation();
        connect(op, &KScreen::ConfigOperation::finished, this, [this](KScreen::ConfigOperation *op) {
            if (op->hasError()) {
                m_card->clear();
                m_card->addRow(i18n("Display settings aren't available"), nullptr, op->errorString());
                return;
            }
            m_config = qobject_cast<KScreen::GetConfigOperation *>(op)->config();
            rebuild();
        });
    }

    QList<KScreen::OutputPtr> connectedOutputs() const
    {
        QList<KScreen::OutputPtr> outs;
        if (!m_config) {
            return outs;
        }
        for (const KScreen::OutputPtr &o : m_config->outputs()) {
            if (o->isConnected()) {
                outs.append(o);
            }
        }
        std::sort(outs.begin(), outs.end(), [](const KScreen::OutputPtr &a, const KScreen::OutputPtr &b) {
            return a->priority() < b->priority() || (a->priority() == b->priority() && a->id() < b->id());
        });
        return outs;
    }

    void rebuild()
    {
        const QList<KScreen::OutputPtr> outs = connectedOutputs();
        m_outputIds.clear();
        QStringList names;
        for (const KScreen::OutputPtr &o : outs) {
            m_outputIds << o->id();
            names << outputTitle(o);
        }
        if (!m_outputIds.contains(m_selected)) {
            m_selected = m_outputIds.value(0, -1);
        }
        m_screenPicker->setItems(names);
        m_screenPicker->setCurrentIndex(int(m_outputIds.indexOf(m_selected)));
        m_pickerRow->setVisible(outs.size() > 1);
        m_map->setConfig(m_config, m_selected);

        m_card->clear();
        m_extra->clear();
        const KScreen::OutputPtr o = m_config ? m_config->output(m_selected) : KScreen::OutputPtr();
        if (!o) {
            m_card->addRow(i18n("No displays found"));
            return;
        }

        if (outs.size() > 1) {
            auto *enabled = m_card->addSwitch(i18n("Use this display"));
            enabled->setCheckedSilently(o->isEnabled());
            connect(enabled, &Switch::toggled, this, [this, o](bool on) {
                change([o, on]() {
                    o->setEnabled(on);
                });
            });
            auto *main = m_card->addSwitch(i18n("Main display"), i18n("Where the top bar and new windows go"));
            main->setCheckedSilently(o->priority() == 1);
            main->setEnabled(o->priority() != 1);
            connect(main, &Switch::toggled, this, [this, o](bool on) {
                if (on) {
                    change([this, o]() {
                        m_config->setOutputPriority(o, 1);
                    });
                }
            });
        }
        if (!o->isEnabled()) {
            return;
        }

        // Resolution: unique sizes, largest first.
        const KScreen::ModePtr current = o->currentMode();
        QList<QSize> sizes;
        for (const KScreen::ModePtr &m : o->modes()) {
            if (!sizes.contains(m->size())) {
                sizes.append(m->size());
            }
        }
        std::sort(sizes.begin(), sizes.end(), [](const QSize &a, const QSize &b) {
            return a.width() * a.height() > b.width() * b.height();
        });
        auto *resolution = m_card->addPopup(i18n("Resolution"));
        const QStringList preferred = o->preferredModes();
        for (const QSize &s : std::as_const(sizes)) {
            bool isPreferred = false;
            for (const QString &id : preferred) {
                if (const KScreen::ModePtr m = o->mode(id); m && m->size() == s) {
                    isPreferred = true;
                }
            }
            resolution->addItem(isPreferred ? i18n("%1 (Default)", sizeText(s)) : sizeText(s), s);
        }
        if (current) {
            resolution->setCurrentData(current->size());
        }
        connect(resolution, &QComboBox::activated, this, [this, o, resolution](int i) {
            const QSize s = resolution->itemData(i).toSize();
            // Keep the refresh rate as close as possible.
            const float wanted = o->currentMode() ? o->currentMode()->refreshRate() : 60.f;
            KScreen::ModePtr best;
            for (const KScreen::ModePtr &m : o->modes()) {
                if (m->size() == s && (!best || std::abs(m->refreshRate() - wanted) < std::abs(best->refreshRate() - wanted))) {
                    best = m;
                }
            }
            if (best) {
                change([o, best]() {
                    o->setCurrentModeId(best->id());
                });
            }
        });

        auto *refresh = m_card->addPopup(i18n("Refresh rate"));
        if (current) {
            QList<KScreen::ModePtr> rates;
            for (const KScreen::ModePtr &m : o->modes()) {
                if (m->size() == current->size()) {
                    rates.append(m);
                }
            }
            std::sort(rates.begin(), rates.end(), [](const KScreen::ModePtr &a, const KScreen::ModePtr &b) {
                return a->refreshRate() > b->refreshRate();
            });
            for (const KScreen::ModePtr &m : std::as_const(rates)) {
                refresh->addItem(i18nc("refresh rate", "%1 Hz", QString::number(m->refreshRate(), 'f', m->refreshRate() == std::round(m->refreshRate()) ? 0 : 2)),
                                 m->id());
            }
            refresh->setCurrentData(current->id());
        }
        connect(refresh, &QComboBox::activated, this, [this, o, refresh](int i) {
            const QString id = refresh->itemData(i).toString();
            change([o, id]() {
                o->setCurrentModeId(id);
            });
        });

        auto *scale = m_card->addPopup(i18n("Scale"), i18n("Larger text and controls, or more space"));
        for (int pct = 100; pct <= 300; pct += 25) {
            scale->addItem(QStringLiteral("%1 %").arg(pct), pct);
        }
        scale->setCurrentData(int(std::round(o->scale() * 100)), true);
        connect(scale, &QComboBox::activated, this, [this, o, scale](int i) {
            const qreal f = scale->itemData(i).toInt() / 100.0;
            change([o, f]() {
                o->setScale(f);
            });
        });

        auto *rotation = m_card->addPopup(i18n("Rotation"));
        rotation->addItem(i18n("Standard"), int(KScreen::Output::None));
        rotation->addItem(i18n("90°"), int(KScreen::Output::Left));
        rotation->addItem(i18n("180°"), int(KScreen::Output::Inverted));
        rotation->addItem(i18n("270°"), int(KScreen::Output::Right));
        rotation->setCurrentData(int(o->rotation()));
        connect(rotation, &QComboBox::activated, this, [this, o, rotation](int i) {
            const auto r = KScreen::Output::Rotation(rotation->itemData(i).toInt());
            change([o, r]() {
                o->setRotation(r);
            });
        });

        const auto caps = o->capabilities();
        if (caps & KScreen::Output::Capability::BrightnessControl) {
            auto *brightness = m_card->addSlider(i18n("Brightness"), 0, 100);
            brightness->setValue(int(std::round(o->brightness() * 100)));
            connect(brightness, &Slider::released, this, [this, o](int v) {
                o->setBrightness(v / 100.0);
                apply(false);
            });
        }
        if (caps & KScreen::Output::Capability::Vrr) {
            auto *vrr = m_extra->addPopup(i18n("Adaptive sync"), i18n("Variable refresh rate (FreeSync / G-Sync)"));
            vrr->addItem(i18n("Never"), int(KScreen::Output::VrrPolicy::Never));
            vrr->addItem(i18n("Automatic"), int(KScreen::Output::VrrPolicy::Automatic));
            vrr->addItem(i18n("Always"), int(KScreen::Output::VrrPolicy::Always));
            vrr->setCurrentData(int(o->vrrPolicy()));
            connect(vrr, &QComboBox::activated, this, [this, o, vrr](int i) {
                o->setVrrPolicy(KScreen::Output::VrrPolicy(vrr->itemData(i).toInt()));
                apply(false);
            });
        }
        if (caps & KScreen::Output::Capability::HighDynamicRange) {
            auto *hdr = m_extra->addSwitch(i18n("High dynamic range (HDR)"));
            hdr->setCheckedSilently(o->isHdrEnabled());
            connect(hdr, &Switch::toggled, this, [this, o](bool on) {
                change([o, on]() {
                    o->setHdrEnabled(on);
                });
            });
        }
        if (caps & KScreen::Output::Capability::WideColorGamut) {
            auto *wcg = m_extra->addSwitch(i18n("Wide color gamut"));
            wcg->setCheckedSilently(o->isWcgEnabled());
            connect(wcg, &Switch::toggled, this, [this, o](bool on) {
                o->setWcgEnabled(on);
                apply(false);
            });
        }
        m_extra->addInfo(i18n("Connector"), o->name());
        if (o->sizeMm().isValid() && o->sizeMm().width() > 0) {
            const double inches = std::hypot(o->sizeMm().width(), o->sizeMm().height()) / 25.4;
            m_extra->addInfo(i18n("Size"), i18nc("screen diagonal", "%1 inch", QString::number(inches, 'f', 1)));
        }
    }

    // Applies a change that could leave the screen unusable, then asks to keep it.
    void change(const std::function<void()> &mutate)
    {
        if (!m_backup) {
            m_backup = m_config->clone();
        }
        mutate();
        apply(true);
    }

    void apply(bool confirm)
    {
        auto *op = new KScreen::SetConfigOperation(m_config);
        connect(op, &KScreen::ConfigOperation::finished, this, [this, confirm]() {
            load();
            if (confirm && m_backup) {
                m_secondsLeft = 15;
                updateConfirmText();
                m_confirm->show();
                m_countdown.start();
            }
        });
    }

    void revert()
    {
        m_countdown.stop();
        m_confirm->hide();
        if (!m_backup) {
            return;
        }
        auto *op = new KScreen::SetConfigOperation(m_backup);
        m_backup.reset();
        connect(op, &KScreen::ConfigOperation::finished, this, &DisplaysPage::load);
    }

    void updateConfirmText()
    {
        m_confirmRow->setText(i18n("Keep these display settings?"));
        m_confirmRow->setSubtitle(i18np("Reverting in 1 second.", "Reverting in %1 seconds.", m_secondsLeft));
    }

    KScreen::ConfigPtr m_config;
    KScreen::ConfigPtr m_backup;
    QList<int> m_outputIds;
    int m_selected = -1;
    Arrangement *m_map;
    SegmentedControl *m_screenPicker;
    Row *m_pickerRow;
    Card *m_confirm;
    Row *m_confirmRow;
    Card *m_card;
    Card *m_extra;
    QTimer m_countdown;
    int m_secondsLeft = 0;
};

LIQUID_SETTINGS_PAGE(DisplaysPage, [] {
    PageInfo i;
    i.id = QStringLiteral("displays");
    i.name = i18n("Displays");
    i.icon = QStringLiteral("monitor");
    i.tint = QColor(0, 122, 255);
    i.category = Category::Desktop;
    i.order = 30;
    i.keywords = {i18n("Resolution"), i18n("Scale"), i18n("Refresh rate"), i18n("Rotation"), i18n("Monitor"), i18n("Screen"), QStringLiteral("HDR"),
                  QStringLiteral("VRR"), QStringLiteral("FreeSync"), i18n("Brightness"), i18n("Main display"), i18n("Arrange")};
    i.subPages = {{QStringLiteral("night-light"), i18n("Night Light"), QStringLiteral("redshift-status-on"), QColor(255, 149, 0),
                   {i18n("Night Color"), i18n("Night shift"), i18n("Blue light"), i18n("Color temperature"), i18n("Warm")}}};
    return i;
})
