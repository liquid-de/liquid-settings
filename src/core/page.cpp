#include "page.h"
#include "controls.h"
#include "smoothscroll.h"
#include "theme/theme.h"

#include <QLabel>
#include <QScrollBar>
#include <QTimer>
#include <QVBoxLayout>

SettingsPage::SettingsPage(QWidget *parent)
    : QScrollArea(parent)
{
    setObjectName(QStringLiteral("LiquidPage"));
    setFrameShape(QFrame::NoFrame);
    setWidgetResizable(true);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    viewport()->setAutoFillBackground(false);
    SmoothScroller::install(this);
    setAutoFillBackground(false);

    // Body: a centred column of at most contentMaxWidth.
    m_inner = new QWidget;
    m_inner->setObjectName(QStringLiteral("LiquidPageBody"));
    m_inner->setAutoFillBackground(false);
    auto *outer = new QHBoxLayout(m_inner);
    outer->setContentsMargins(Theme::contentMargin, 0, Theme::contentMargin, Theme::contentMargin);
    auto *column = new QWidget(m_inner);
    column->setMaximumWidth(Theme::contentMaxWidth);
    m_body = new QVBoxLayout(column);
    m_body->setContentsMargins(0, 0, 0, 0);
    m_body->setSpacing(10);
    outer->addStretch(0);
    outer->addWidget(column, 1);
    outer->addStretch(0);
    setWidget(m_inner);

    connect(verticalScrollBar(), &QScrollBar::valueChanged, this, &SettingsPage::scrolled);
}

void SettingsPage::setTitle(const QString &title)
{
    if (m_title == title) {
        return;
    }
    m_title = title;
    Q_EMIT titleChanged(title);
}

SettingsPage *SettingsPage::createSubPage(const QString &)
{
    return nullptr;
}

void SettingsPage::openSubPage(const QString &id)
{
    Q_EMIT navigateRequested(m_path + QLatin1Char('/') + id);
}

Card *SettingsPage::addCard(const QString &heading, const QString &footnote)
{
    if (!heading.isEmpty()) {
        addHeading(heading);
    }
    auto *card = new Card;
    m_body->addWidget(card);
    if (!footnote.isEmpty()) {
        addFootnote(footnote);
    }
    return card;
}

QLabel *SettingsPage::addHeading(const QString &text)
{
    auto *label = new QLabel(text);
    label->setObjectName(QStringLiteral("LiquidHeading"));
    label->setContentsMargins(4, 12, 4, 0);
    m_body->addWidget(label);
    return label;
}

QLabel *SettingsPage::addFootnote(const QString &text)
{
    auto *label = new QLabel(text);
    label->setObjectName(QStringLiteral("LiquidFootnote"));
    label->setWordWrap(true);
    label->setContentsMargins(4, 0, 4, 4);
    QFont f = label->font();
    if (f.pointSizeF() > 0) {
        f.setPointSizeF(f.pointSizeF() - 1);
    }
    label->setFont(f);
    m_body->addWidget(label);
    return label;
}

void SettingsPage::addHero(const QString &icon, const QColor &tint, const QString &title, const QString &text)
{
    auto *card = new Card;
    auto *w = new QWidget;
    auto *l = new QVBoxLayout(w);
    l->setContentsMargins(0, 8, 0, 8);
    l->setSpacing(6);
    auto *tile = new IconTile(icon, tint, 52, w);
    l->addWidget(tile, 0, Qt::AlignHCenter);
    auto *t = new QLabel(title, w);
    t->setObjectName(QStringLiteral("LiquidTitle"));
    t->setAlignment(Qt::AlignHCenter);
    l->addWidget(t);
    if (!text.isEmpty()) {
        auto *d = new QLabel(text, w);
        d->setObjectName(QStringLiteral("LiquidRowSubtitle"));
        d->setAlignment(Qt::AlignHCenter);
        d->setWordWrap(true);
        l->addWidget(d);
    }
    card->addWidget(w, false);
    m_body->addWidget(card);
}

void SettingsPage::addWidget(QWidget *w)
{
    m_body->addWidget(w);
}

void SettingsPage::addStretch()
{
    m_body->addStretch(1);
}

void SettingsPage::setTopInset(int px)
{
    if (m_topInset == px) {
        return;
    }
    m_topInset = px;
    auto *outer = static_cast<QHBoxLayout *>(m_inner->layout());
    outer->setContentsMargins(Theme::contentMargin, px + 4, Theme::contentMargin, Theme::contentMargin);
}

bool SettingsPage::highlight(const QString &text)
{
    if (text.trimmed().isEmpty()) {
        return false;
    }
    const auto rows = findChildren<Row *>();
    for (Row *row : rows) {
        if (row->isVisibleTo(this) && row->text().contains(text.trimmed(), Qt::CaseInsensitive)) {
            QTimer::singleShot(0, this, [this, row]() {
                ensureWidgetVisible(row, 0, m_topInset + 40);
                row->flash();
            });
            return true;
        }
    }
    return false;
}
