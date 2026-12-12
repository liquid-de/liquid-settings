#pragma once

#include <QListView>
#include <QPointer>
#include <QSet>
#include <QWidget>

class QLabel;
class QStandardItemModel;

// The account row at the top of the sidebar: avatar, full name, "Users & Accounts".
class AccountHeader : public QWidget
{
    Q_OBJECT
public:
    explicit AccountHeader(QWidget *parent = nullptr);
    Q_INVOKABLE void reload();
    void setSelected(bool on);

Q_SIGNALS:
    void clicked();

protected:
    void paintEvent(QPaintEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void enterEvent(QEnterEvent *) override;
    void leaveEvent(QEvent *) override;

private:
    QPixmap m_avatar;
    QString m_name;
    QString m_subtitle;
    bool m_selected = false;
    bool m_hover = false;
};

// macOS settings sidebar: groups of rows with coloured icon tiles, separated by gaps. The
// rows start below a top inset, so they scroll up under the floating glass search field;
// an optional header widget (the account row) scrolls with them as the first row.
class Sidebar : public QListView
{
    Q_OBJECT
public:
    enum Role {
        IdRole = Qt::UserRole + 1,
        GapRole,
        IconRole,
        TintRole,
        SpacerRole, // height of a row that only holds space (top inset, header)
    };

    explicit Sidebar(QWidget *parent = nullptr);

    void rebuild();
    void setTopInset(int px);
    // Shown as the first row (above the sections), scrolling with them. Not owned.
    void setHeaderWidget(QWidget *header);
    // Only these page ids (empty set + active = no matches; inactive = everything).
    void setFilter(const QSet<QString> &ids, bool active);
    void setCurrentId(const QString &id);
    QString currentId() const { return m_current; }
    QStringList visibleIds() const;

Q_SIGNALS:
    void pageActivated(const QString &id);

protected:
    void mouseReleaseEvent(QMouseEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
    void updateGeometries() override;
    void showEvent(QShowEvent *e) override;

private:
    void placeHeader();

    QStandardItemModel *m_model;
    QPointer<QWidget> m_header;
    QWidget *m_scrollBarSpacer = nullptr;
    int m_topInset = 0;
    QString m_current;
    QSet<QString> m_filter;
    bool m_filtering = false;
    QString m_excluded = QStringLiteral("users"); // shown by the account header instead
};
