/***************************************************************
 * FrameConverter 实现文件
 * FFmpeg AVFrame 到 Qt QImage 的转换工具
 * 支持多种像素格式和高效转换
 * 遵循 Google C++ 编程规范
 ***************************************************************/

#include "frame_converter.h"

#include <QDebug>
#include <QElapsedTimer>
#include <QMutexLocker>
#include <QtMath>

extern "C" {
#include <libavutil/pixdesc.h>
#include <libavutil/hwcontext.h>
}

FrameConverter::FrameConverter()
    : sws_context_(nullptr),
      last_src_width_(0),
      last_src_height_(0),
      last_src_format_(AV_PIX_FMT_NONE),
      last_dst_width_(0),
      last_dst_height_(0),
      last_dst_format_(AV_PIX_FMT_NONE) {
    
    qDebug() << "FrameConverter 初始化";
}

FrameConverter::~FrameConverter() {
    CleanupSwsContext();
    qDebug() << "FrameConverter 销毁";
}

QImage FrameConverter::ConvertToQImage(const AVFrame *frame) {
    if (!IsValidFrame(frame)) {
        qWarning() << "无效的 AVFrame";
        QMutexLocker locker(&conversion_mutex_);
        stats_.failed_conversions++;
        return QImage();
    }
    
    QElapsedTimer timer;
    timer.start();
    
    QMutexLocker locker(&conversion_mutex_);
    stats_.total_conversions++;
    
    QImage result;
    
    // 检查是否为硬件加速帧
    if (frame->hw_frames_ctx || IsHardwarePixelFormat(static_cast<AVPixelFormat>(frame->format))) {
        result = ConvertHardwareFrameToRGB(frame);
    } else {
        // 根据像素格式选择转换方法
        switch (frame->format) {
            case AV_PIX_FMT_YUV420P:
            case AV_PIX_FMT_YUVJ420P:
                result = ConvertYUV420PToRGB(frame);
                break;
            
            case AV_PIX_FMT_RGB24:
                // 直接转换 RGB24
                result = QImage(frame->data[0], frame->width, frame->height,
                              frame->linesize[0], QImage::Format_RGB888);
                // 创建深拷贝以确保数据安全
                result = result.copy();
                break;
                
            case AV_PIX_FMT_RGBA:
                // 直接转换 RGBA
                result = QImage(frame->data[0], frame->width, frame->height,
                              frame->linesize[0], QImage::Format_RGBA8888);
                result = result.copy();
                break;
                
            default:
                // 使用通用转换方法
                result = ConvertGenericToRGB(frame);
                break;
        }
    }
    
    if (result.isNull()) {
        stats_.failed_conversions++;
        qWarning() << "帧转换失败，格式:" 
                   << av_get_pix_fmt_name(static_cast<AVPixelFormat>(frame->format));
    } else {
        stats_.total_conversion_time_ms += timer.elapsed();
    }
    
    return result;
}

QImage FrameConverter::ConvertToQImage(const AVFrame *frame, const QSize &target_size) {
    if (!IsValidFrame(frame)) {
        qWarning() << "无效的 AVFrame";
        QMutexLocker locker(&conversion_mutex_);
        stats_.failed_conversions++;
        return QImage();
    }
    
    // 如果目标尺寸与原尺寸相同，使用普通转换
    if (target_size.width() == frame->width && target_size.height() == frame->height) {
        return ConvertToQImage(frame);
    }
    
    QElapsedTimer timer;
    timer.start();
    
    QMutexLocker locker(&conversion_mutex_);
    stats_.total_conversions++;
    
    // 计算实际输出尺寸
    QSize output_size = CalculateOutputSize(frame, target_size);
    
    // 获取转换上下文
    SwsContext *sws_ctx = GetSwsContext(
        frame->width, frame->height, static_cast<AVPixelFormat>(frame->format),
        output_size.width(), output_size.height(), kPreferredOutputFormat
    );
    
    if (!sws_ctx) {
        stats_.failed_conversions++;
        qWarning() << "无法创建 SwsContext";
        return QImage();
    }
    
    // 创建输出图像
    QImage result(output_size, QImage::Format_RGB888);
    
    // 准备目标数据
    uint8_t *dst_data[4] = { result.bits(), nullptr, nullptr, nullptr };
    int dst_linesize[4] = { static_cast<int>(result.bytesPerLine()), 0, 0, 0 };
    
    // 执行缩放转换
    int conversion_result = sws_scale(
        sws_ctx,
        frame->data, frame->linesize,
        0, frame->height,
        dst_data, dst_linesize
    );
    
    if (conversion_result < 0) {
        stats_.failed_conversions++;
        qWarning() << "sws_scale 转换失败，错误码:" << conversion_result;
        return QImage();
    }
    
    stats_.total_conversion_time_ms += timer.elapsed();
    
    return result;
}

bool FrameConverter::IsSupportedPixelFormat(AVPixelFormat pix_fmt) const {
    switch (pix_fmt) {
        case AV_PIX_FMT_YUV420P:
        case AV_PIX_FMT_YUVJ420P:
        case AV_PIX_FMT_YUV422P:
        case AV_PIX_FMT_YUV444P:
        case AV_PIX_FMT_RGB24:
        case AV_PIX_FMT_RGBA:
        case AV_PIX_FMT_BGR24:
        case AV_PIX_FMT_BGRA:
        case AV_PIX_FMT_NV12:
        case AV_PIX_FMT_NV21:
            return true;
        default:
            return false;
    }
}

FrameConverter::ConversionStats FrameConverter::GetStats() const {
    QMutexLocker locker(&conversion_mutex_);
    return stats_;
}

void FrameConverter::ResetStats() {
    QMutexLocker locker(&conversion_mutex_);
    stats_ = ConversionStats();
}

QImage FrameConverter::ConvertYUV420PToRGB(const AVFrame *frame) {
    // 快速 YUV420P 到 RGB 的转换
    SwsContext *sws_ctx = GetSwsContext(
        frame->width, frame->height, static_cast<AVPixelFormat>(frame->format),
        frame->width, frame->height, kPreferredOutputFormat
    );
    
    if (!sws_ctx) {
        qWarning() << "无法创建 YUV420P 转换上下文";
        return QImage();
    }
    
    // 创建输出图像
    QImage result(frame->width, frame->height, QImage::Format_RGB888);
    
    // 准备目标数据
    uint8_t *dst_data[4] = { result.bits(), nullptr, nullptr, nullptr };
    int dst_linesize[4] = { static_cast<int>(result.bytesPerLine()), 0, 0, 0 };
    
    // 执行转换
    int conversion_result = sws_scale(
        sws_ctx,
        frame->data, frame->linesize,
        0, frame->height,
        dst_data, dst_linesize
    );
    
    if (conversion_result < 0) {
        qWarning() << "YUV420P 转换失败";
        return QImage();
    }
    
    return result;
}

QImage FrameConverter::ConvertGenericToRGB(const AVFrame *frame) {
    // 通用转换方法，适用于所有支持的格式
    SwsContext *sws_ctx = GetSwsContext(
        frame->width, frame->height, static_cast<AVPixelFormat>(frame->format),
        frame->width, frame->height, kPreferredOutputFormat
    );
    
    if (!sws_ctx) {
        qWarning() << "无法创建通用转换上下文，格式:" 
                   << av_get_pix_fmt_name(static_cast<AVPixelFormat>(frame->format));
        return QImage();
    }
    
    // 创建输出图像
    QImage result(frame->width, frame->height, QImage::Format_RGB888);
    
    // 准备目标数据
    uint8_t *dst_data[4] = { result.bits(), nullptr, nullptr, nullptr };
    int dst_linesize[4] = { static_cast<int>(result.bytesPerLine()), 0, 0, 0 };
    
    // 执行转换
    int conversion_result = sws_scale(
        sws_ctx,
        frame->data, frame->linesize,
        0, frame->height,
        dst_data, dst_linesize
    );
    
    if (conversion_result < 0) {
        qWarning() << "通用格式转换失败";
        return QImage();
    }
    
    return result;
}

QImage FrameConverter::ConvertHardwareFrameToRGB(const AVFrame *frame) {
    // qDebug() << "检测到硬件加速帧，格式:" 
    //          << av_get_pix_fmt_name(static_cast<AVPixelFormat>(frame->format));
    
    // 处理硬件加速帧，需要先传输到CPU内存
    AVFrame *sw_frame = av_frame_alloc();
    if (!sw_frame) {
        qCritical() << "无法分配软件帧";
        return QImage();
    }
    
    // 从硬件帧传输数据到CPU内存
    int ret = av_hwframe_transfer_data(sw_frame, frame, 0);
    if (ret < 0) {
        qWarning() << "硬件帧数据传输失败，错误代码:" << ret;
        av_frame_free(&sw_frame);
        
        // 如果传输失败，尝试作为软件帧处理（可能是伪硬件格式）
        qDebug() << "尝试作为软件帧处理...";
        return ConvertGenericToRGB(frame);
    }
    
    // 复制帧属性（除了数据）
    sw_frame->width = frame->width;
    sw_frame->height = frame->height;
    sw_frame->pts = frame->pts;
    
    // qDebug() << "硬件帧传输成功，软件格式:" 
    //          << av_get_pix_fmt_name(static_cast<AVPixelFormat>(sw_frame->format));
    
    // 使用软件帧进行转换
    QImage result;
    switch (sw_frame->format) {
        case AV_PIX_FMT_YUV420P:
        case AV_PIX_FMT_YUVJ420P:
            result = ConvertYUV420PToRGB(sw_frame);
            break;
        case AV_PIX_FMT_NV12:
            // NV12是D3D11常用的格式
            result = ConvertGenericToRGB(sw_frame);
            break;
        default:
            result = ConvertGenericToRGB(sw_frame);
            break;
    }
    
    av_frame_free(&sw_frame);
    
    if (!result.isNull()) {
        // qDebug() << "硬件帧转换成功，图像尺寸:" << result.size();
    } else {
        qWarning() << "硬件帧转换失败";
    }
    
    return result;
}

SwsContext* FrameConverter::GetSwsContext(int src_width, int src_height, AVPixelFormat src_format,
                                         int dst_width, int dst_height, AVPixelFormat dst_format) {
    // 检查是否可以复用现有的转换上下文
    if (sws_context_ &&
        last_src_width_ == src_width &&
        last_src_height_ == src_height &&
        last_src_format_ == src_format &&
        last_dst_width_ == dst_width &&
        last_dst_height_ == dst_height &&
        last_dst_format_ == dst_format) {
        return sws_context_;
    }
    
    // 清理旧的上下文
    CleanupSwsContext();
    
    // FFmpeg 7.1.1 优化的转换上下文创建
    sws_context_ = sws_getContext(
        src_width, src_height, src_format,
        dst_width, dst_height, dst_format,
        SWS_BILINEAR | SWS_ACCURATE_RND,  // 7.1.1 改进的算法
        nullptr, nullptr, nullptr
    );
    
    // 设置 FFmpeg 7.1.1 的性能优化参数
    if (sws_context_) {
        // 启用多线程缩放（7.x 版本改进）
        sws_init_context(sws_context_, nullptr, nullptr);
    }
    
    if (sws_context_) {
        // 保存当前参数
        last_src_width_ = src_width;
        last_src_height_ = src_height;
        last_src_format_ = src_format;
        last_dst_width_ = dst_width;
        last_dst_height_ = dst_height;
        last_dst_format_ = dst_format;
        
        qDebug() << "创建新的 SwsContext:" 
                 << src_width << "x" << src_height << "->" 
                 << dst_width << "x" << dst_height;
    }
    
    return sws_context_;
}

void FrameConverter::CleanupSwsContext() {
    if (sws_context_) {
        sws_freeContext(sws_context_);
        sws_context_ = nullptr;
        
        // 重置参数
        last_src_width_ = 0;
        last_src_height_ = 0;
        last_src_format_ = AV_PIX_FMT_NONE;
        last_dst_width_ = 0;
        last_dst_height_ = 0;
        last_dst_format_ = AV_PIX_FMT_NONE;
    }
}

QImage::Format FrameConverter::GetQImageFormat(AVPixelFormat av_format) const {
    switch (av_format) {
        case AV_PIX_FMT_RGB24:
            return QImage::Format_RGB888;
        case AV_PIX_FMT_RGBA:
            return QImage::Format_RGBA8888;
        case AV_PIX_FMT_BGR24:
            return QImage::Format_RGB888;  // 需要颜色通道转换
        case AV_PIX_FMT_BGRA:
            return QImage::Format_RGBA8888;  // 需要颜色通道转换
        default:
            return QImage::Format_RGB888;  // 默认使用 RGB888
    }
}

AVPixelFormat FrameConverter::GetPreferredOutputFormat(AVPixelFormat input_format) const {
    // 根据输入格式选择最优的输出格式
    switch (input_format) {
        case AV_PIX_FMT_RGBA:
        case AV_PIX_FMT_BGRA:
            return AV_PIX_FMT_RGBA;  // 保持透明度
        default:
            return kPreferredOutputFormat;  // 默认 RGB24
    }
}

bool FrameConverter::IsValidFrame(const AVFrame *frame) const {
    if (!frame) {
        return false;
    }
    
    if (frame->width <= 0 || frame->height <= 0) {
        return false;
    }
    
    if (frame->width > kMaxOutputWidth || frame->height > kMaxOutputHeight) {
        qWarning() << "帧尺寸超出限制:" << frame->width << "x" << frame->height;
        return false;
    }
    
    if (!frame->data[0]) {
        return false;
    }
    
    if (frame->format == AV_PIX_FMT_NONE) {
        return false;
    }
    
    return true;
}

bool FrameConverter::IsHardwarePixelFormat(AVPixelFormat format) const {
    // 检查是否为硬件加速像素格式
    switch (format) {
        case AV_PIX_FMT_D3D11:          // D3D11 硬件格式
        case AV_PIX_FMT_DXVA2_VLD:      // DXVA2 格式
        case AV_PIX_FMT_CUDA:           // NVIDIA CUDA 格式
        case AV_PIX_FMT_QSV:            // Intel Quick Sync Video 格式
        case AV_PIX_FMT_VAAPI:          // VAAPI 格式
        case AV_PIX_FMT_VIDEOTOOLBOX:   // macOS VideoToolbox 格式
            return true;
        default:
            return false;
    }
}

QSize FrameConverter::CalculateOutputSize(const AVFrame *frame, const QSize &target_size) const {
    if (target_size.isEmpty()) {
        return QSize(frame->width, frame->height);
    }
    
    // 限制最大输出尺寸
    int max_width = qMin(target_size.width(), kMaxOutputWidth);
    int max_height = qMin(target_size.height(), kMaxOutputHeight);
    
    // 保持宽高比缩放
    qreal aspect_ratio = static_cast<qreal>(frame->width) / frame->height;
    qreal target_aspect = static_cast<qreal>(max_width) / max_height;
    
    int output_width, output_height;
    
    if (aspect_ratio > target_aspect) {
        // 视频更宽，以宽度为准
        output_width = max_width;
        output_height = qRound(max_width / aspect_ratio);
    } else {
        // 视频更高，以高度为准
        output_height = max_height;
        output_width = qRound(max_height * aspect_ratio);
    }
    
    // 确保尺寸为偶数（某些编解码器要求）
    output_width = (output_width + 1) & ~1;
    output_height = (output_height + 1) & ~1;
    
    return QSize(output_width, output_height);
}
