/***************************************************************
 * VideoGraphicsView 头文件
 * 基于 QGraphicsView 的视频显示组件
 * 支持缩放、平移和硬件加速渲染
 * 遵循 Google C++ 编程规范
 ***************************************************************/

#ifndef VIDEO_GRAPHICS_VIEW_H
#define VIDEO_GRAPHICS_VIEW_H

#include <QGraphicsView>
#include <QGraphicsScene>
#include <QGraphicsPixmapItem>
#include <QImage>
#include <QPixmap>
#include <QWheelEvent>
#include <QResizeEvent>
#include <QMouseEvent>
#include <QSize>
#include <QMutex>
#include <memory>

#pragma execution_character_set("utf-8")

class VideoGraphicsView : public QGraphicsView {
    Q_OBJECT

public:
    explicit VideoGraphicsView(QWidget *parent = nullptr);
    ~VideoGraphicsView() override;

    // 视频帧设置和获取
    void SetVideoFrame(const QImage& frame);
    void ClearFrame();
    QSize GetVideoSize() const;
    
    // 视图控制
    void FitToWindow();
    void ResetZoom();
    void ZoomIn();
    void ZoomOut();
    
    // 获取当前缩放比例
    qreal GetCurrentScale() const;

signals:
    // 缩放变化信号
    void ScaleChanged(qreal scale);
    
    // 鼠标点击信号（用于播放/暂停切换）
    void MouseClicked();

protected:
    // 事件重写
    void wheelEvent(QWheelEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;

private slots:
    // 内部槽函数
    void OnSceneRectChanged(const QRectF &rect);

private:
    // 内部工具函数
    void InitializeView();
    void UpdateVideoDisplay();
    void EmitScaleChanged();
    QRectF CalculateVideoRect() const;
    
    // 缩放控制
    void ScaleView(qreal factor);
    void EnsureVisible();

    // UI 组件
    std::unique_ptr<QGraphicsScene> scene_;        // 图形场景
    QGraphicsPixmapItem *video_item_;              // 视频像素图项
    QGraphicsTextItem *placeholder_text_;          // 占位文本项

    // 状态变量
    mutable QMutex frame_mutex_;                   // 帧数据保护互斥锁
    QSize video_size_;                             // 视频原始尺寸
    bool has_frame_;                               // 是否有有效帧
    qreal current_scale_;                          // 当前缩放比例
    bool auto_fit_;                                // 是否自动适应窗口

    // 鼠标交互状态
    bool mouse_pressed_;                           // 鼠标按下状态
    QPoint last_mouse_pos_;                        // 上次鼠标位置

    // 常量配置
    static constexpr qreal kMinScale = 0.1;        // 最小缩放比例
    static constexpr qreal kMaxScale = 10.0;       // 最大缩放比例
    static constexpr qreal kScaleFactor = 1.15;    // 缩放因子
    static constexpr int kMinViewSize = 100;       // 最小视图尺寸

    Q_DISABLE_COPY(VideoGraphicsView)
};

#endif  // VIDEO_GRAPHICS_VIEW_H
