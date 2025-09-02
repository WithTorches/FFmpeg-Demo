/***************************************************************
 * FrameConverter 头文件
 * FFmpeg AVFrame 到 Qt QImage 的转换工具
 * 支持多种像素格式和高效转换
 * 遵循 Google C++ 编程规范
 ***************************************************************/

#ifndef FRAME_CONVERTER_H
#define FRAME_CONVERTER_H

#include <QImage>
#include <QSize>
#include <QMutex>
#include <memory>

extern "C" {
#include <libavutil/frame.h>
#include <libavutil/pixfmt.h>
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>
}

#pragma execution_character_set("utf-8")

class FrameConverter {
public:
    FrameConverter();
    ~FrameConverter();

    // 转换 AVFrame 到 QImage
    QImage ConvertToQImage(const AVFrame *frame);
    
    // 转换 AVFrame 到指定格式的 QImage
    QImage ConvertToQImage(const AVFrame *frame, const QSize &target_size);
    
    // 检查是否支持该像素格式
    bool IsSupportedPixelFormat(AVPixelFormat pix_fmt) const;
    
    // 获取转换统计信息
    struct ConversionStats {
        int total_conversions = 0;
        int failed_conversions = 0;
        qint64 total_conversion_time_ms = 0;
    };
    
    ConversionStats GetStats() const;
    void ResetStats();

private:
    // 内部转换函数
    QImage ConvertYUV420PToRGB(const AVFrame *frame);
    QImage ConvertGenericToRGB(const AVFrame *frame);
    QImage ConvertHardwareFrameToRGB(const AVFrame *frame);
    
    // SwsContext 管理
    SwsContext* GetSwsContext(int src_width, int src_height, AVPixelFormat src_format,
                              int dst_width, int dst_height, AVPixelFormat dst_format);
    void CleanupSwsContext();
    
    // 像素格式映射
    QImage::Format GetQImageFormat(AVPixelFormat av_format) const;
    AVPixelFormat GetPreferredOutputFormat(AVPixelFormat input_format) const;
    
    // 工具函数
    bool IsValidFrame(const AVFrame *frame) const;
    bool IsHardwarePixelFormat(AVPixelFormat format) const;
    QSize CalculateOutputSize(const AVFrame *frame, const QSize &target_size) const;
    
    // 成员变量
    mutable QMutex conversion_mutex_;       // 转换操作互斥锁
    SwsContext *sws_context_;               // libswscale 转换上下文
    
    // 上次转换的参数（用于复用 SwsContext）
    int last_src_width_;
    int last_src_height_;
    AVPixelFormat last_src_format_;
    int last_dst_width_;
    int last_dst_height_;
    AVPixelFormat last_dst_format_;
    
    // 统计信息
    mutable ConversionStats stats_;
    
    // 常量配置
    static constexpr AVPixelFormat kPreferredOutputFormat = AV_PIX_FMT_RGB24;
    static constexpr int kSwsFlags = SWS_BILINEAR;  // 转换算法标志
    static constexpr int kMaxOutputWidth = 3840;    // 最大输出宽度 (4K)
    static constexpr int kMaxOutputHeight = 2160;   // 最大输出高度 (4K)

    Q_DISABLE_COPY(FrameConverter)
};

#endif  // FRAME_CONVERTER_H
