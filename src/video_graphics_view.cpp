/***************************************************************
 * VideoGraphicsView 实现文件
 * 基于 QGraphicsView 的视频显示组件
 * 支持缩放、平移和硬件加速渲染
 * 遵循 Google C++ 编程规范
 ***************************************************************/

#include "video_graphics_view.h"

#include <QApplication>
#include <QScrollBar>
#include <QMutexLocker>
#include <QDebug>
#include <QtMath>

VideoGraphicsView::VideoGraphicsView(QWidget *parent)
    : QGraphicsView(parent),
      scene_(std::make_unique<QGraphicsScene>(this)),
      video_item_(nullptr),
      placeholder_text_(nullptr),
      video_size_(QSize()),
      has_frame_(false),
      current_scale_(1.0),
      auto_fit_(true),
      mouse_pressed_(false) {

    InitializeView();
}

VideoGraphicsView::~VideoGraphicsView() = default;

void VideoGraphicsView::InitializeView() {
    // 设置场景
    setScene(scene_.get());
    
    // 性能优化配置
    setRenderHint(QPainter::Antialiasing, false);
    setRenderHint(QPainter::SmoothPixmapTransform, true);
    setRenderHint(QPainter::TextAntialiasing, true);
    
    // 视图配置
    setViewportUpdateMode(QGraphicsView::FullViewportUpdate);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
    setResizeAnchor(QGraphicsView::AnchorViewCenter);
    
    // 交互配置
    setDragMode(QGraphicsView::ScrollHandDrag);
    setInteractive(true);
    
    // 最小尺寸设置
    setMinimumSize(kMinViewSize, kMinViewSize);
    
    // 背景设置
    setBackgroundBrush(QBrush(Qt::black));
    
    // 创建视频显示项
    video_item_ = new QGraphicsPixmapItem();
    video_item_->setTransformationMode(Qt::SmoothTransformation);
    scene_->addItem(video_item_);
    
    // 创建占位文本
    placeholder_text_ = scene_->addText("等待视频加载...", QFont("Arial", 14));
    placeholder_text_->setDefaultTextColor(Qt::white);
    placeholder_text_->setPos(0, 0);
    
    // 连接场景信号
    connect(scene_.get(), &QGraphicsScene::sceneRectChanged,
            this, &VideoGraphicsView::OnSceneRectChanged);
    
    qDebug() << "VideoGraphicsView 初始化完成";
}

void VideoGraphicsView::SetVideoFrame(const QImage& frame) {
    if (frame.isNull()) {
        qWarning() << "尝试设置空的视频帧";
        return;
    }

    QMutexLocker locker(&frame_mutex_);
    
    // 转换为 QPixmap 并设置到视频项
    QPixmap pixmap = QPixmap::fromImage(frame);
    video_item_->setPixmap(pixmap);
    
    // 更新视频尺寸
    video_size_ = frame.size();
    has_frame_ = true;
    
    // 隐藏占位文本
    if (placeholder_text_) {
        placeholder_text_->setVisible(false);
    }
    
    // 更新显示
    UpdateVideoDisplay();
}

void VideoGraphicsView::ClearFrame() {
    QMutexLocker locker(&frame_mutex_);
    
    // 清除视频帧
    video_item_->setPixmap(QPixmap());
    video_size_ = QSize();
    has_frame_ = false;
    
    // 显示占位文本
    if (placeholder_text_) {
        placeholder_text_->setVisible(true);
        // 居中显示占位文本
        QRectF view_rect = mapToScene(viewport()->rect()).boundingRect();
        QRectF text_rect = placeholder_text_->boundingRect();
        placeholder_text_->setPos(
            view_rect.center().x() - text_rect.width() / 2,
            view_rect.center().y() - text_rect.height() / 2
        );
    }
    
    // 重置缩放
    ResetZoom();
    
    qDebug() << "视频帧已清除";
}

QSize VideoGraphicsView::GetVideoSize() const {
    QMutexLocker locker(&frame_mutex_);
    return video_size_;
}

void VideoGraphicsView::FitToWindow() {
    if (!has_frame_ || video_size_.isEmpty()) {
        return;
    }
    
    // 计算适应窗口的缩放比例
    QRectF video_rect = video_item_->boundingRect();
    if (video_rect.isEmpty()) {
        return;
    }
    
    // 获取可视区域尺寸
    QRectF view_rect = viewport()->rect();
    
    // 计算缩放比例，保持宽高比
    qreal scale_x = view_rect.width() / video_rect.width();
    qreal scale_y = view_rect.height() / video_rect.height();
    qreal scale = qMin(scale_x, scale_y);
    
    // 限制缩放范围
    scale = qBound(kMinScale, scale, kMaxScale);
    
    // 应用缩放
    resetTransform();
    this->scale(scale, scale);
    current_scale_ = scale;
    auto_fit_ = true;
    
    // 居中显示
    centerOn(video_item_);
    
    EmitScaleChanged();
    
    // qDebug() << "适应窗口缩放至:" << scale;
}

void VideoGraphicsView::ResetZoom() {
    resetTransform();
    current_scale_ = 1.0;
    auto_fit_ = false;
    
    if (has_frame_) {
        centerOn(video_item_);
    }
    
    EmitScaleChanged();
    qDebug() << "缩放已重置";
}

void VideoGraphicsView::ZoomIn() {
    ScaleView(kScaleFactor);
}

void VideoGraphicsView::ZoomOut() {
    ScaleView(1.0 / kScaleFactor);
}

qreal VideoGraphicsView::GetCurrentScale() const {
    return current_scale_;
}

void VideoGraphicsView::wheelEvent(QWheelEvent *event) {
    if (event->modifiers() & Qt::ControlModifier) {
        // Ctrl + 滚轮：缩放
        const qreal factor = event->angleDelta().y() > 0 ? kScaleFactor : 1.0 / kScaleFactor;
        ScaleView(factor);
        event->accept();
    } else {
        // 普通滚轮：滚动
        QGraphicsView::wheelEvent(event);
    }
}

void VideoGraphicsView::resizeEvent(QResizeEvent *event) {
    QGraphicsView::resizeEvent(event);
    
    // 如果开启自动适应，重新调整尺寸
    if (auto_fit_ && has_frame_) {
        FitToWindow();
    } else if (!has_frame_ && placeholder_text_) {
        // 重新居中占位文本
        QRectF view_rect = mapToScene(viewport()->rect()).boundingRect();
        QRectF text_rect = placeholder_text_->boundingRect();
        placeholder_text_->setPos(
            view_rect.center().x() - text_rect.width() / 2,
            view_rect.center().y() - text_rect.height() / 2
        );
    }
}

void VideoGraphicsView::mousePressEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton) {
        mouse_pressed_ = true;
        last_mouse_pos_ = event->pos();
        
        // 发射鼠标点击信号（用于播放/暂停切换）
        emit MouseClicked();
    }
    
    QGraphicsView::mousePressEvent(event);
}

void VideoGraphicsView::mouseDoubleClickEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton && has_frame_) {
        // 双击切换全屏适应和实际尺寸
        if (auto_fit_) {
            ResetZoom();
        } else {
            FitToWindow();
        }
        event->accept();
    } else {
        QGraphicsView::mouseDoubleClickEvent(event);
    }
}

void VideoGraphicsView::OnSceneRectChanged(const QRectF &rect) {
    Q_UNUSED(rect)
    // 场景矩形变化时的处理（如果需要）
}

void VideoGraphicsView::UpdateVideoDisplay() {
    if (!has_frame_) {
        return;
    }
    
    // 更新场景矩形
    QRectF video_rect = video_item_->boundingRect();
    scene_->setSceneRect(video_rect);
    
    // 如果开启自动适应，调整显示
    if (auto_fit_) {
        FitToWindow();
    } else {
        // 确保视频项可见
        EnsureVisible();
    }
}

void VideoGraphicsView::EmitScaleChanged() {
    emit ScaleChanged(current_scale_);
}

QRectF VideoGraphicsView::CalculateVideoRect() const {
    if (!has_frame_ || video_size_.isEmpty()) {
        return QRectF();
    }
    
    return QRectF(QPointF(0, 0), video_size_);
}

void VideoGraphicsView::ScaleView(qreal factor) {
    // 计算新的缩放比例
    qreal new_scale = current_scale_ * factor;
    
    // 限制缩放范围
    if (new_scale < kMinScale || new_scale > kMaxScale) {
        return;
    }
    
    // 应用缩放
    scale(factor, factor);
    current_scale_ = new_scale;
    auto_fit_ = false;  // 手动缩放时关闭自动适应
    
    EmitScaleChanged();
    
    qDebug() << "缩放至:" << current_scale_;
}

void VideoGraphicsView::EnsureVisible() {
    if (has_frame_) {
        ensureVisible(video_item_, 50, 50);
    }
}
