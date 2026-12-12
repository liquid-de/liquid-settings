#pragma once

#include <QWidget>

class GlassLayer;
class QLineEdit;


// Central widget: paints the rounded window background, leaving the sidebar
// panel's area clear so the compositor's blur shows through (vibrancy).
class RootFrame : public QWidget
{
    Q_OBJECT
public:
    explicit RootFrame(QWidget *parent = nullptr);
    void setHole(const QRect &rect, qreal radius);

Q_SIGNALS:
    void resized();

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;

private:
    QRect m_hole;
    qreal m_holeRadius = 0;
};

// Floating rounded translucent sidebar panel.
class SidebarPanel : public QWidget
{
    Q_OBJECT
public:
    explicit SidebarPanel(QWidget *parent = nullptr);

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseDoubleClickEvent(QMouseEvent *) override;
};

// Thin drag handle that resizes the sidebar.
class SidebarHandle : public QWidget
{
    Q_OBJECT
public:
    explicit SidebarHandle(QWidget *parent = nullptr);

Q_SIGNALS:
    void dragged(int globalX);
    void released();

protected:
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
};

// Top of the sidebar: the search field as a floating liquid-glass pill. The sidebar list
// scrolls up under it; the strip shows that content through the glass shader (refracted
// inside the pill, softly faded towards the top edge). Also a window drag area.
class SearchArea : public QWidget
{
    Q_OBJECT
public:
    // Measured from macOS Tahoe System Settings, relative to its 14 px traffic lights
    // (first centre at y = 26).
    static constexpr int searchTop = 62;
    static constexpr int searchHeight = 30;
    static constexpr int searchMargin = 10; // same as the sidebar rows
    static constexpr int stripHeight = searchTop + searchHeight + 8;
    static constexpr int listInset = searchTop + searchHeight + 6;

    explicit SearchArea(QWidget *parent = nullptr);
    QLineEdit *field() const { return m_search; }
    void setSource(QWidget *source);
    void refreshBackdrop();

protected:
    void resizeEvent(QResizeEvent *) override;
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseDoubleClickEvent(QMouseEvent *) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QRect searchRect() const;
    void updateShapes();
    void updateBackgroundMode();

    GlassLayer *m_glass = nullptr;
    QLineEdit *m_search = nullptr;
    bool m_useGlass = true;
};
