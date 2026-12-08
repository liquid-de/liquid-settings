#include "shortcuts.h"

#include "controls.h"
#include "page.h"
#include "system.h"

#include <KGlobalShortcutInfo>
#include <KKeySequenceWidget>
#include <KLocalizedString>

#include <QCollator>
#include <QDBusArgument>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QTimer>

#include <algorithm>
#include <memory>

namespace Shortcuts
{
QStringList actionId(const Action &a)
{
    return {a.component, a.id, a.componentName, a.name};
}

QString keysText(const QList<QKeySequence> &keys)
{
    QStringList parts;
    for (const QKeySequence &k : keys) {
        if (!k.isEmpty()) {
            parts << k.toString(QKeySequence::NativeText);
        }
    }
    return parts.join(QStringLiteral(", "));
}

QList<QKeySequence> withPrimary(QList<QKeySequence> keys, const QKeySequence &seq)
{
    keys.removeAll(QKeySequence());
    if (!seq.isEmpty()) {
        keys.removeAll(seq); // it may have been an alternative already
    }
    if (keys.isEmpty()) {
        return seq.isEmpty() ? QList<QKeySequence>() : QList<QKeySequence>{seq};
    }
    if (seq.isEmpty()) {
        keys.removeFirst();
    } else {
        keys[0] = seq;
    }
    return keys;
}

bool isDefault(const Action &a)
{
    QList<QKeySequence> keys = a.keys;
    QList<QKeySequence> defaults = a.defaults;
    keys.removeAll(QKeySequence());
    defaults.removeAll(QKeySequence());
    return keys == defaults;
}

QList<Action> filter(const QList<Action> &all, const QString &text)
{
    const QStringList words = text.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    QList<Action> out;
    for (const Action &a : all) {
        // The id too: "RectangularRegionScreenShot" makes "screenshot" find Spectacle's "Capture…" actions.
        const QString hay = a.name + QLatin1Char(' ') + a.id + QLatin1Char(' ') + a.componentName + QLatin1Char(' ') + keysText(a.keys) + QLatin1Char(' ')
            + QKeySequence::listToString(a.keys, QKeySequence::PortableText);
        if (std::all_of(words.begin(), words.end(), [&hay](const QString &w) {
                return hay.contains(w, Qt::CaseInsensitive);
            })) {
            out << a;
        }
    }
    return out;
}

QString componentName(const QString &unique, const QString &friendly)
{
    if (unique == QLatin1String("plasmashell")) {
        return i18n("Plasma Shell");
    }
    return friendly.isEmpty() ? unique : friendly;
}

bool componentLess(const QString &uniqueA, const QString &nameA, const QString &uniqueB, const QString &nameB)
{
    const auto rank = [](const QString &u) {
        return u == QLatin1String("kwin") ? 0 : u == QLatin1String("plasmashell") ? 1 : 2;
    };
    if (rank(uniqueA) != rank(uniqueB)) {
        return rank(uniqueA) < rank(uniqueB);
    }
    static const QCollator collator = [] {
        QCollator c;
        c.setCaseSensitivity(Qt::CaseInsensitive);
        return c;
    }();
    return collator.compare(nameA, nameB) < 0;
}
} // namespace Shortcuts

using Shortcuts::Action;

namespace
{
const QString Service = QStringLiteral("org.kde.kglobalaccel");

QDBusMessage accelCall(const QString &path, const QString &iface, const QString &method, const QVariantList &args = {})
{
    auto msg = QDBusMessage::createMethodCall(Service, path, iface, method);
    msg.setArguments(args);
    return msg;
}

void registerTypes()
{
    qDBusRegisterMetaType<KGlobalShortcutInfo>();
    qDBusRegisterMetaType<QList<KGlobalShortcutInfo>>();
    qDBusRegisterMetaType<QKeySequence>();
    qDBusRegisterMetaType<QList<QKeySequence>>();
}
} // namespace

// Keyboard Shortcuts: every global shortcut kglobalaccel knows (KWin, Plasma, apps), one
// component at a time or searched across all of them. Changes go to kglobalaccel the way
// System Settings' Shortcuts page sends them (setForeignShortcutKeys), so they apply at once
// and the app owning the action is told. Conflicts are caught by the recorder, which offers
// to take the shortcut from the other action.
class ShortcutsPage : public SettingsPage
{
public:
    explicit ShortcutsPage(QWidget *parent)
        : SettingsPage(parent)
    {
        registerTypes();
        Card *top = addCard();
        m_component = top->addPopup(i18n("Shortcuts for"));
        m_search = Controls::searchField();
        m_search->setPlaceholderText(i18n("Search all shortcuts"));
        top->addWidget(m_search);
        m_list = addCard();
        addFootnote(i18n("Changes apply right away. An app's shortcuts also work when it isn't running, if it can be started by one."));

        connect(m_component, &QComboBox::activated, this, [this]() {
            m_search->clear();
            showList();
        });
        auto *debounce = new QTimer(this);
        debounce->setSingleShot(true);
        debounce->setInterval(200);
        connect(m_search, &QLineEdit::textChanged, debounce, qOverload<>(&QTimer::start));
        connect(debounce, &QTimer::timeout, this, [this]() {
            showList();
        });
        addStretch();

        m_list->addRow(i18n("Loading shortcuts…"));
        load();
    }

private:
    // Reads every component's actions; `keepScroll` keeps the list where it was.
    void load(bool keepScroll = false)
    {
        const int generation = ++m_generation;
        Sys::call(accelCall(QStringLiteral("/kglobalaccel"), QStringLiteral("org.kde.KGlobalAccel"), QStringLiteral("allComponents")), this,
                  [this, generation, keepScroll](const QDBusMessage &reply) {
                      if (generation != m_generation) {
                          return;
                      }
                      if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
                          m_list->clear();
                          m_list->addRow(i18n("Global shortcuts aren't available"), nullptr, i18n("The kglobalaccel service isn't running."));
                          return;
                      }
                      const auto paths = qdbus_cast<QList<QDBusObjectPath>>(reply.arguments().constFirst());
                      auto results = std::make_shared<QList<Action>>();
                      auto pending = std::make_shared<int>(int(paths.size()));
                      for (const QDBusObjectPath &p : paths) {
                          Sys::call(accelCall(p.path(), QStringLiteral("org.kde.kglobalaccel.Component"), QStringLiteral("allShortcutInfos")), this,
                                    [this, generation, keepScroll, results, pending](const QDBusMessage &r) {
                                        if (generation != m_generation) {
                                            return;
                                        }
                                        if (r.type() == QDBusMessage::ReplyMessage && !r.arguments().isEmpty()) {
                                            const auto infos = qdbus_cast<QList<KGlobalShortcutInfo>>(r.arguments().constFirst());
                                            for (const KGlobalShortcutInfo &info : infos) {
                                                if (info.friendlyName().isEmpty()) {
                                                    continue; // internal actions without a name
                                                }
                                                results->append({info.componentUniqueName(),
                                                                 Shortcuts::componentName(info.componentUniqueName(), info.componentFriendlyName()),
                                                                 info.uniqueName(), info.friendlyName(), info.keys(), info.defaultKeys()});
                                            }
                                        }
                                        if (--*pending == 0) {
                                            loaded(*results, keepScroll);
                                        }
                                    });
                      }
                  });
    }

    void loaded(QList<Action> all, bool keepScroll)
    {
        QCollator collator;
        collator.setCaseSensitivity(Qt::CaseInsensitive);
        std::sort(all.begin(), all.end(), [&collator](const Action &a, const Action &b) {
            if (a.component != b.component) {
                return Shortcuts::componentLess(a.component, a.componentName, b.component, b.componentName);
            }
            return collator.compare(a.name, b.name) < 0;
        });
        m_all = all;

        const QString current = m_component->currentData().toString();
        m_component->clear();
        for (const Action &a : std::as_const(m_all)) {
            if (m_component->findData(a.component) < 0) {
                m_component->addItem(a.componentName, a.component);
            }
        }
        m_component->setCurrentData(current.isEmpty() ? QStringLiteral("kwin") : current);
        if (m_component->currentIndex() < 0 && m_component->count() > 0) {
            m_component->setCurrentIndex(0);
        }
        const int scroll = verticalScrollBar()->value();
        showList();
        if (keepScroll) {
            QTimer::singleShot(0, this, [this, scroll]() {
                verticalScrollBar()->setValue(scroll);
            });
        }
    }

    void showList()
    {
        m_list->clear();
        const QString text = m_search->text().trimmed();
        const bool searching = !text.isEmpty();
        QList<Action> shown;
        if (searching) {
            shown = Shortcuts::filter(m_all, text);
        } else {
            const QString component = m_component->currentData().toString();
            std::copy_if(m_all.cbegin(), m_all.cend(), std::back_inserter(shown), [&component](const Action &a) {
                return a.component == component;
            });
        }
        constexpr int Limit = 200;
        for (int i = 0; i < std::min<qsizetype>(shown.size(), Limit); ++i) {
            addActionRow(shown[i], searching);
        }
        if (shown.isEmpty()) {
            m_list->addRow(searching ? i18n("No shortcuts match “%1”", text) : i18n("No shortcuts"));
        } else if (shown.size() > Limit) {
            m_list->addRow(i18n("%1 more — type more of the name to narrow it down", shown.size() - Limit));
        }
    }

    void addActionRow(const Action &a, bool showComponent)
    {
        QString subtitle = showComponent ? a.componentName : QString();
        if (!Shortcuts::isDefault(a)) {
            const QString def = Shortcuts::keysText(a.defaults);
            const QString was = def.isEmpty() ? i18n("Default: none") : i18n("Default: %1", def);
            subtitle = subtitle.isEmpty() ? was : subtitle + QStringLiteral(" · ") + was;
        }
        if (a.keys.size() > 1) {
            const QString also = i18n("Also %1", Shortcuts::keysText(a.keys.mid(1)));
            subtitle = subtitle.isEmpty() ? also : subtitle + QStringLiteral(" · ") + also;
        }

        auto *keys = new KKeySequenceWidget;
        keys->setPatterns(KKeySequenceRecorder::ModifierAndKey | KKeySequenceRecorder::Key);
        keys->setMultiKeyShortcutsAllowed(false);
        keys->setClearButtonShown(true);
        // No component name: shortcuts of the same component count as conflicts too.
        keys->setCheckForConflictsAgainst(KKeySequenceWidget::GlobalShortcuts | KKeySequenceWidget::StandardShortcuts);
        keys->setKeySequence(a.keys.value(0), KKeySequenceWidget::NoValidate);
        connect(keys, &KKeySequenceWidget::keySequenceChanged, this, [this, a](const QKeySequence &seq) {
            apply(a, Shortcuts::withPrimary(a.keys, seq));
        });

        QList<QWidget *> trailing;
        if (!Shortcuts::isDefault(a)) {
            auto *reset = Controls::button(i18n("Reset"));
            reset->setToolTip(subtitle);
            connect(reset, &QPushButton::clicked, this, [this, a]() {
                apply(a, a.defaults);
            });
            trailing << reset;
        }
        trailing << keys;
        m_list->addRow(a.name, Controls::hbox(trailing), subtitle);
    }

    void apply(const Action &a, const QList<QKeySequence> &keys)
    {
        // The action must exist before its keys can be set (it does, unless it was just removed).
        Sys::call(accelCall(QStringLiteral("/kglobalaccel"), QStringLiteral("org.kde.KGlobalAccel"), QStringLiteral("setForeignShortcutKeys"),
                            {Shortcuts::actionId(a), QVariant::fromValue(keys)}),
                  this, [this](const QDBusMessage &) {
                      // Re-read everything: taking a shortcut from another action changes that one too.
                      load(true);
                  });
    }

    PopupButton *m_component;
    QLineEdit *m_search;
    Card *m_list;
    QList<Action> m_all;
    int m_generation = 0;
};

SettingsPage *createShortcutsPage(QWidget *parent)
{
    return new ShortcutsPage(parent);
}
