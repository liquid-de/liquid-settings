#include "sidebar.h"

#include "controls.h"
#include "registry.h"
#include "smoothscroll.h"
#include "theme/theme.h"

#include <KLocalizedString>
#include <KUser>

#include <QApplication>
#include <QFile>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QStandardItemModel>
#include <QStyledItemDelegate>
#include <QTimer>

// ---------------------------------------------------------------- AccountHeader

AccountHeader::AccountHeader(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("LiquidAccountHeader"));
    setCursor(Qt::PointingHandCursor);
    setFixedHeight(52);
    connect(Theme::self(), &Theme::changed, this, qOverload<>(&QWidget::update));
    reload();
}

void AccountHeader::reload()
{
    const KUser user;
    m_name = user.property(KUser::FullName).toString();
    if (m_name.isEmpty()) {
        m_name = user.loginName();
    }
    m_subtitle = i18n("Users & Accounts");
    m_avatar = QPixmap();
    // AccountsService icon first, then ~/.face.icon / ~/.face.
    for (const QString &path : QStringList{QStringLiteral("/var/lib/AccountsService/icons/") + user.loginName(), user.faceIconPath(),
                                user.homeDir() + QStringLiteral("/.face.icon"), user.homeDir() + QStringLiteral("/.face")}) {
        if (!path.isEmpty() && QFile::exists(path) && m_avatar.load(path)) {
            break;
        }
    }
    update();
}

void AccountHeader::setSelected(bool on)
{
    m_selected = on;
    update();
}

void AccountHeader::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const Theme *t = Theme::self();
    const QRectF bg = QRectF(rect()).adjusted(0, 2, 0, -2);
    if (m_selected) {
        p.setPen(Qt::NoPen);
        p.setBrush(t->accent());
        p.drawRoundedRect(bg, 8, 8);
    } else if (m_hover) {
        p.setPen(Qt::NoPen);
        p.setBrush(t->sidebarSelection());
        p.drawRoundedRect(bg, 8, 8);
    }
    const QRectF av(8, (height() - 38) / 2.0, 38, 38);
    QPainterPath circle;
    circle.addEllipse(av);
    p.save();
    p.setClipPath(circle);
    if (!m_avatar.isNull()) {
        const QPixmap scaled = m_avatar.scaled((av.size() * devicePixelRatioF()).toSize(), Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
        p.drawPixmap(av, scaled, QRectF(QPointF(0, 0), scaled.size()));
    } else {
        QLinearGradient g(av.topLeft(), av.bottomLeft());
        g.setColorAt(0, QColor(160, 160, 168));
        g.setColorAt(1, QColor(120, 120, 128));
        p.fillPath(circle, g);
        p.setPen(Qt::white);
        QFont f = font();
        f.setBold(true);
        f.setPointSizeF(f.pointSizeF() * 1.3);
        p.setFont(f);
        p.drawText(av, Qt::AlignCenter, m_name.left(1).toUpper());
    }
    p.restore();
    const QColor text = m_selected ? QColor(Qt::white) : t->text();
    QFont bold = font();
    bold.setBold(true);
    p.setFont(bold);
    p.setPen(text);
    const qreal x = av.right() + 10;
    const QFontMetrics fm(bold);
    p.drawText(QRectF(x, height() / 2.0 - fm.height(), width() - x - 6, fm.height()), Qt::AlignLeft | Qt::AlignBottom,
               fm.elidedText(m_name, Qt::ElideRight, int(width() - x - 6)));
    QFont small = font();
    small.setPointSizeF(std::max(6.0, small.pointSizeF() - 1));
    p.setFont(small);
    p.setPen(m_selected ? QColor(255, 255, 255, 210) : t->secondaryText());
    p.drawText(QRectF(x, height() / 2.0 + 1, width() - x - 6, QFontMetrics(small).height()), Qt::AlignLeft | Qt::AlignTop, m_subtitle);
}

void AccountHeader::mouseReleaseEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton && rect().contains(e->position().toPoint())) {
        Q_EMIT clicked();
    }
}

void AccountHeader::enterEvent(QEnterEvent *)
{
    m_hover = true;
    update();
}

void AccountHeader::leaveEvent(QEvent *)
{
    m_hover = false;
    update();
}

// ---------------------------------------------------------------- delegate

namespace
{
constexpr int kEdgePadding = 10;

class SidebarDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        if (index.data(Sidebar::GapRole).toBool()) {
            return QSize(10, 14);
        }
        if (const int h = index.data(Sidebar::SpacerRole).toInt(); h > 0) {
            return QSize(10, h);
        }
        return QSize(10, std::max(32, option.fontMetrics.height() + 14));
    }

    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        if (index.data(Sidebar::GapRole).toBool() || index.data(Sidebar::SpacerRole).toInt() > 0) {
            return;
        }
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        const Theme *t = Theme::self();
        const QRectF r = QRectF(option.rect).adjusted(0, 1, 0, -1);
        const bool selected = option.state & QStyle::State_Selected;
        if (selected) {
            p->setPen(Qt::NoPen);
            p->setBrush(t->accent());
            p->drawRoundedRect(r, 7, 7);
        } else if (option.state & QStyle::State_MouseOver) {
            p->setPen(Qt::NoPen);
            p->setBrush(t->hover());
            p->drawRoundedRect(r, 7, 7);
        }
        const qreal tile = 22;
        const QRectF tr(r.left() + 8, r.center().y() - tile / 2, tile, tile);
        IconTile::paint(p, tr, index.data(Sidebar::IconRole).toString(), index.data(Sidebar::TintRole).value<QColor>());
        p->setPen(selected ? QColor(Qt::white) : t->text());
        const QRectF text(tr.right() + 9, r.top(), r.right() - tr.right() - 14, r.height());
        p->drawText(text, Qt::AlignVCenter | Qt::AlignLeft, option.fontMetrics.elidedText(index.data(Qt::DisplayRole).toString(), Qt::ElideRight, int(text.width())));
        p->restore();
    }
};
} // namespace

// ---------------------------------------------------------------- Sidebar

Sidebar::Sidebar(QWidget *parent)
    : QListView(parent)
    , m_model(new QStandardItemModel(this))
{
    setObjectName(QStringLiteral("LiquidSidebar"));
    setModel(m_model);
    setItemDelegate(new SidebarDelegate(this));
    setFrameShape(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    SmoothScroller::install(this);
    setSelectionMode(QAbstractItemView::SingleSelection);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setMouseTracking(true);
    setAttribute(Qt::WA_TranslucentBackground);
    viewport()->setAutoFillBackground(false);
    viewport()->setAttribute(Qt::WA_Hover);
    setUniformItemSizes(false);
    // The panel gives the list no right/bottom margin so the scrollbar hugs the edge;
    // keep the rows 10px from the right (the scrollbar fills that gap when shown) and
    // let them scroll clear of the bottom edge.
    auto updateMargins = [this]() {
        const QScrollBar *sb = verticalScrollBar();
        const int right = sb->maximum() > 0 ? std::max(0, kEdgePadding - sb->sizeHint().width()) : kEdgePadding;
        setViewportMargins(0, 0, right, kEdgePadding);
    };
    connect(verticalScrollBar(), &QScrollBar::rangeChanged, this, updateMargins);
    updateMargins();
    // Keeps the scrollbar out from under the glass search field.
    m_scrollBarSpacer = new QWidget;
    m_scrollBarSpacer->setAttribute(Qt::WA_TranslucentBackground);
    m_scrollBarSpacer->setFixedHeight(0);
    addScrollBarWidget(m_scrollBarSpacer, Qt::AlignTop);
    connect(Theme::self(), &Theme::changed, viewport(), qOverload<>(&QWidget::update));
    rebuild();
}

void Sidebar::setTopInset(int px)
{
    if (m_topInset == px) {
        return;
    }
    m_topInset = px;
    m_scrollBarSpacer->setFixedHeight(px);
    rebuild();
}

void Sidebar::setHeaderWidget(QWidget *header)
{
    m_header = header;
    if (header) {
        header->setParent(viewport());
        header->show();
    }
    rebuild();
}

void Sidebar::placeHeader()
{
    if (!m_header) {
        return;
    }
    for (int i = 0; i < m_model->rowCount(); ++i) {
        if (m_model->item(i)->data(Qt::UserRole).toString() == QLatin1String("header")) {
            const QRect r = visualRect(m_model->index(i, 0));
            m_header->setGeometry(r.x(), r.y(), viewport()->width() - r.x(), r.height());
            m_header->raise();
            return;
        }
    }
}

void Sidebar::showEvent(QShowEvent *e)
{
    QListView::showEvent(e);
    QTimer::singleShot(0, this, [this]() {
        setCurrentId(m_current);
    });
}

void Sidebar::updateGeometries()
{
    QListView::updateGeometries();
    placeHeader();
}

void Sidebar::rebuild()
{
    m_model->clear();
    auto addSpacer = [this](int height, const QString &tag) {
        auto *spacer = new QStandardItem;
        spacer->setData(height, SpacerRole);
        spacer->setData(tag, Qt::UserRole);
        spacer->setFlags(Qt::NoItemFlags);
        m_model->appendRow(spacer);
    };
    if (m_topInset > 0) {
        addSpacer(m_topInset, QStringLiteral("inset"));
    }
    const bool header = m_header && !m_header->isHidden();
    if (header) {
        addSpacer(m_header->height(), QStringLiteral("header"));
    }
    std::optional<Category> last;
    bool gapAfterHeader = header;
    for (const PageInfo &info : PageRegistry::pages()) {
        if (info.id == m_excluded) {
            continue;
        }
        if (m_filtering && !m_filter.contains(info.id)) {
            continue;
        }
        if ((gapAfterHeader || (last && *last != info.category)) && !m_filtering) {
            auto *gap = new QStandardItem;
            gap->setData(true, GapRole);
            gap->setFlags(Qt::NoItemFlags);
            m_model->appendRow(gap);
        }
        last = info.category;
        gapAfterHeader = false;
        auto *item = new QStandardItem(info.name);
        item->setData(info.id, IdRole);
        item->setData(info.icon, IconRole);
        item->setData(info.tint, TintRole);
        item->setToolTip(info.name);
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        m_model->appendRow(item);
    }
    setCurrentId(m_current);
    placeHeader();
}

void Sidebar::setFilter(const QSet<QString> &ids, bool active)
{
    if (m_filter == ids && m_filtering == active) {
        return;
    }
    m_filter = ids;
    m_filtering = active;
    rebuild();
}

void Sidebar::setCurrentId(const QString &id)
{
    m_current = id;
    for (int i = 0; i < m_model->rowCount(); ++i) {
        if (m_model->item(i)->data(IdRole).toString() == id) {
            selectionModel()->select(m_model->index(i, 0), QItemSelectionModel::ClearAndSelect);
            setCurrentIndex(m_model->index(i, 0));
            // Before the window is shown the viewport is tiny, and scrolling for it would
            // leave the list scrolled; showEvent() scrolls once the size is real.
            if (!isVisible()) {
                return;
            }
            scrollTo(m_model->index(i, 0));
            // Not under the search field either.
            const int top = visualRect(m_model->index(i, 0)).top();
            if (top < m_topInset && verticalScrollBar()->value() > 0) {
                verticalScrollBar()->setValue(verticalScrollBar()->value() - (m_topInset - top));
            }
            return;
        }
    }
    clearSelection();
}

QStringList Sidebar::visibleIds() const
{
    QStringList ids;
    for (int i = 0; i < m_model->rowCount(); ++i) {
        const QString id = m_model->item(i)->data(IdRole).toString();
        if (!id.isEmpty()) {
            ids << id;
        }
    }
    return ids;
}

void Sidebar::mouseReleaseEvent(QMouseEvent *e)
{
    QListView::mouseReleaseEvent(e);
    const QModelIndex index = indexAt(e->position().toPoint());
    const QString id = index.data(IdRole).toString();
    if (e->button() == Qt::LeftButton && !id.isEmpty()) {
        Q_EMIT pageActivated(id);
    }
}

void Sidebar::keyPressEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Up || e->key() == Qt::Key_Down) {
        const QStringList ids = visibleIds();
        int i = ids.indexOf(m_current);
        i = std::clamp(i + (e->key() == Qt::Key_Down ? 1 : -1), 0, int(ids.size()) - 1);
        if (i >= 0 && i < ids.size() && ids[i] != m_current) {
            Q_EMIT pageActivated(ids[i]);
        }
        return;
    }
    QListView::keyPressEvent(e);
}
