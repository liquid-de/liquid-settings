#pragma once

#include <QAbstractButton>
#include <QBoxLayout>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QVariant>
#include <QWidget>

#include <functional>

#include "liquidsettings_export.h"

class QPainter;
class QPainterPath;
class QSlider;
class QVariantAnimation;

// macOS System Settings control kit. Includes the Qt widget headers pages usually need.
// Every control paints itself from Theme tokens.
// Signals that mean "the user changed this" (Switch::toggled by click, PopupButton::activated,
// Slider::changed, SegmentedControl::activated, ColorDots::activated, ThumbnailPicker::activated)
// never fire from the programmatic setters, so pages can load state without writing it back.

// Rounded-square coloured icon (sidebar, navigation rows, page headers).
class LIQUIDSETTINGS_EXPORT IconTile : public QWidget
{
    Q_OBJECT
public:
    IconTile(const QString &icon, const QColor &tint, int size = 22, QWidget *parent = nullptr);
    void setIcon(const QString &icon, const QColor &tint);
    // Draws a tile; a QIcon that isn't a symbolic theme icon (an avatar, an app icon) fills it.
    static void paint(QPainter *p, const QRectF &rect, const QString &icon, const QColor &tint);
    static void paintIcon(QPainter *p, const QRectF &rect, const QIcon &icon);

protected:
    void paintEvent(QPaintEvent *) override;

private:
    QString m_icon;
    QColor m_tint;
};

// macOS toggle switch.
class LIQUIDSETTINGS_EXPORT Switch : public QAbstractButton
{
    Q_OBJECT
public:
    explicit Switch(QWidget *parent = nullptr);
    // Without emitting toggled().
    void setCheckedSilently(bool on);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *) override;
    void checkStateSet() override;
    void nextCheckState() override;
    void focusInEvent(QFocusEvent *) override;
    void focusOutEvent(QFocusEvent *) override;

private:
    QVariantAnimation *m_anim;
    qreal m_pos = 0;
    // Focus ring only for keyboard focus, like macOS.
    bool m_keyboardFocus = false;
};

// Small "›" button placed after a control (like iOS's detail chevron): opens more settings for
// that row. Draws a hover circle; clicked() when pressed.
class LIQUIDSETTINGS_EXPORT ChevronButton : public QAbstractButton
{
    Q_OBJECT
public:
    explicit ChevronButton(QWidget *parent = nullptr);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *) override;
    void enterEvent(QEnterEvent *) override;
    void leaveEvent(QEvent *) override;

private:
    bool m_hover = false;
};

// Pop-up button: "Automatic ⌃⌄". Item data is the value bindings store.
class LIQUIDSETTINGS_EXPORT PopupButton : public QComboBox
{
    Q_OBJECT
public:
    explicit PopupButton(QWidget *parent = nullptr);
    // Selects the item whose data equals `value` (or adds it when `addMissing`).
    void setCurrentData(const QVariant &value, bool addMissing = false);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *) override;
};

// Segmented control: [ Small | Medium | Large ].
class LIQUIDSETTINGS_EXPORT SegmentedControl : public QWidget
{
    Q_OBJECT
public:
    explicit SegmentedControl(const QStringList &items = {}, QWidget *parent = nullptr);
    void setItems(const QStringList &items);
    int currentIndex() const { return m_current; }
    void setCurrentIndex(int index);
    QSize sizeHint() const override;

Q_SIGNALS:
    void activated(int index);

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;

private:
    QRectF segmentRect(int i) const;
    QStringList m_items;
    int m_current = -1;
};

// Slider with an optional value read-out on its right.
class LIQUIDSETTINGS_EXPORT Slider : public QWidget
{
    Q_OBJECT
public:
    Slider(int min, int max, QWidget *parent = nullptr);
    void setValue(int value); // silent
    int value() const;
    void setFormatter(std::function<QString(int)> f);
    void setTicks(int interval);
    void setLabels(const QString &low, const QString &high);
    QSlider *slider() const { return m_slider; }

Q_SIGNALS:
    void changed(int value);   // while dragging, too
    void released(int value);

private:
    void updateLabel();
    QSlider *m_slider;
    QLabel *m_value;
    QLabel *m_low = nullptr;
    QLabel *m_high = nullptr;
    std::function<QString(int)> m_format;
    bool m_silent = false;
};

// Accent colour dots; an invalid colour is drawn as the "Multicolor" rainbow.
class LIQUIDSETTINGS_EXPORT ColorDots : public QWidget
{
    Q_OBJECT
public:
    struct Item {
        QColor color;
        QString name;
    };
    explicit ColorDots(const QList<Item> &items, QWidget *parent = nullptr);
    void setCurrentIndex(int index);
    int currentIndex() const { return m_current; }
    QSize sizeHint() const override;

Q_SIGNALS:
    void activated(int index);

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;

private:
    QRectF dotRect(int i) const;
    QList<Item> m_items;
    int m_current = -1;
};

// Row of selectable thumbnails with captions (Light/Dark/Auto, wallpapers, styles).
// Wraps onto more lines when `wrap` is set.
class LIQUIDSETTINGS_EXPORT ThumbnailPicker : public QWidget
{
    Q_OBJECT
public:
    struct Item {
        QPixmap pixmap;
        QString label;
        std::function<void(QPainter *, const QRectF &)> paint; // instead of a pixmap
        QVariant data;
    };
    explicit ThumbnailPicker(QSize thumb, bool wrap = false, QWidget *parent = nullptr);
    void setItems(const QList<Item> &items);
    void setPixmap(int index, const QPixmap &pm);
    const QList<Item> &items() const { return m_items; }
    void setCurrentIndex(int index);
    int currentIndex() const { return m_current; }
    int indexOfData(const QVariant &data) const;
    bool hasHeightForWidth() const override { return m_wrap; }
    int heightForWidth(int w) const override;
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

Q_SIGNALS:
    void activated(int index);

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;

private:
    int columns(int width) const;
    QRect cellRect(int i, int width) const;
    QSize m_thumb;
    bool m_wrap;
    QList<Item> m_items;
    int m_current = -1;
};

// One line inside a Card: [leading] text / subtitle ........ [trailing control]
class LIQUIDSETTINGS_EXPORT Row : public QWidget
{
    Q_OBJECT
public:
    explicit Row(const QString &text, QWidget *trailing = nullptr, const QString &subtitle = {}, QWidget *parent = nullptr);
    QString text() const;
    void setText(const QString &text);
    void setSubtitle(const QString &subtitle);
    void setLeading(QWidget *w);
    void setTrailing(QWidget *w);
    QWidget *trailing() const { return m_trailing; }
    // Rows that open something: hover highlight, a › chevron and clicked().
    void setNavigation(bool on);
    void flash();
    QSize sizeHint() const override;

Q_SIGNALS:
    void clicked();

protected:
    void paintEvent(QPaintEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void enterEvent(QEnterEvent *) override;
    void leaveEvent(QEvent *) override;

private:
    friend class Card;
    // Hover and flash highlight. A Card paints it for its rows, so it can follow the card's
    // rounded corners and cover the card's padding above the first / below the last row.
    void paintHighlight(QPainter *p, const QPainterPath &shape) const;
    bool hasHighlight() const;
    void updateHighlight();

    QHBoxLayout *m_layout;
    QLabel *m_text;
    QLabel *m_subtitle;
    QPointer<QWidget> m_leading;
    QPointer<QWidget> m_trailing;
    bool m_nav = false;
    bool m_hover = false;
    qreal m_flash = 0;
};

// Rounded group of rows with hairline separators (the screenshot's boxes).
class LIQUIDSETTINGS_EXPORT Card : public QWidget
{
    Q_OBJECT
public:
    explicit Card(QWidget *parent = nullptr);

    Row *addRow(const QString &text, QWidget *trailing = nullptr, const QString &subtitle = {});
    Row *addNavRow(const QString &icon, const QColor &tint, const QString &text, std::function<void()> onClick,
                   const QString &subtitle = {});
    QLabel *addInfo(const QString &text, const QString &value); // value is selectable
    Switch *addSwitch(const QString &text, const QString &subtitle = {});
    PopupButton *addPopup(const QString &text, const QString &subtitle = {});
    Slider *addSlider(const QString &text, int min, int max, const QString &subtitle = {});
    // Full-width custom content (padded like a row).
    void addWidget(QWidget *w, bool separator = true);
    void clear();
    bool isEmpty() const;
    QList<Row *> rows() const;

protected:
    void paintEvent(QPaintEvent *) override;
    void childEvent(QChildEvent *) override;

private:
    QVBoxLayout *m_layout;
};

namespace Controls
{
LIQUIDSETTINGS_EXPORT QPushButton *button(const QString &text, QWidget *parent = nullptr, bool isDefault = false);
LIQUIDSETTINGS_EXPORT QLineEdit *field(QWidget *parent = nullptr);
LIQUIDSETTINGS_EXPORT QLineEdit *searchField(QWidget *parent = nullptr);
LIQUIDSETTINGS_EXPORT QLabel *secondaryLabel(const QString &text, QWidget *parent = nullptr);
// Small coloured status dot + text ("Connected").
LIQUIDSETTINGS_EXPORT QWidget *status(const QString &text, const QColor &dot, QWidget *parent = nullptr);
// Horizontal box of widgets, for putting several controls in one row's trailing slot.
LIQUIDSETTINGS_EXPORT QWidget *hbox(const QList<QWidget *> &widgets, QWidget *parent = nullptr);
}
