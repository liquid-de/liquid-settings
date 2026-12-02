#pragma once

#include <QImage>
#include <QPointer>
#include <QRhiWidget>
#include <QTimer>

#include <memory>

class QRhiBuffer;
class QRhiSampler;
class QRhiShaderResourceBindings;
class QRhiGraphicsPipeline;
class QRhiTexture;

struct GlassShape {
    QRectF rect;    // in layer coordinates (logical px)
    qreal radius;   // corner radius, <0 = pill
    qreal lift = 0; // extra tint while hovered/pressed
};

// GPU liquid-glass backdrop for the toolbar strip. It snapshots the part of the
// content widget lying under it, then draws it through the glass shader: the strip
// itself gets a soft scroll-edge fade and each GlassShape becomes a refracting slab.
class GlassLayer : public QRhiWidget
{
    Q_OBJECT
public:
    explicit GlassLayer(QWidget *parent = nullptr);
    ~GlassLayer() override;

    void setSource(QWidget *source);
    void setShapes(const QList<GlassShape> &shapes);
    void setWindowRadius(qreal r) { m_windowRadius = r; }
    void scheduleCapture();
    bool failed() const { return m_failed; }

Q_SIGNALS:
    void glassFailed();

protected:
    void initialize(QRhiCommandBuffer *cb) override;
    void render(QRhiCommandBuffer *cb) override;
    void releaseResources() override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void resizeEvent(QResizeEvent *e) override;
    void showEvent(QShowEvent *e) override;

private:
    void capture();

    QPointer<QWidget> m_source;
    QList<GlassShape> m_shapes;
    QImage m_backdrop;
    bool m_backdropDirty = true;
    bool m_capturing = false;
    bool m_failed = false;
    qreal m_windowRadius = 16;
    QTimer m_captureTimer;

    QRhi *m_rhi = nullptr;
    std::unique_ptr<QRhiBuffer> m_vbuf;
    std::unique_ptr<QRhiBuffer> m_ubuf;
    std::unique_ptr<QRhiTexture> m_tex;
    std::unique_ptr<QRhiSampler> m_sampler;
    std::unique_ptr<QRhiShaderResourceBindings> m_srb;
    std::unique_ptr<QRhiGraphicsPipeline> m_pipeline;
    QSize m_texSize;
    QSize m_vbufSize;
};
