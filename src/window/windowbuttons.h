#pragma once

#include <QHash>
#include <QSvgRenderer>
#include <QWidget>

class QMainWindow;

// Traffic-light buttons rendered from the active Aurorae SVG decoration theme
// (kwinrc [org.kde.kdecoration2] theme=__aurorae__svg__<Name>). In light mode the
// "<Name>-light" sibling is preferred when it exists. Order follows ButtonsOnLeft.
class WindowButtons : public QWidget
{
    Q_OBJECT
public:
    explicit WindowButtons(QMainWindow *window, QWidget *parent = nullptr);

    QSize sizeHint() const override;
    void reloadTheme();

protected:
    void paintEvent(QPaintEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void leaveEvent(QEvent *) override;
    void enterEvent(QEnterEvent *) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    enum class Kind { Close, Minimize, Maximize };
    struct Button {
        Kind kind;
        QRect rect;
    };

    QString themeDir() const;
    void layoutButtons();
    int buttonAt(const QPoint &pos) const;
    QString svgName(Kind kind) const;
    void trigger(Kind kind);

    QMainWindow *m_window;
    QList<Button> m_buttons;
    QHash<QString, QSvgRenderer *> m_renderers;
    int m_pressed = -1;
    bool m_groupHover = false;
    int m_buttonSize = 16;
    int m_spacing = 8;
};
