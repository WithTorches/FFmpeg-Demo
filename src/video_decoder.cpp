/***************************************************************
 * VideoDecoder 实现文件
 * FFmpeg 视频解码器封装类
 * 支持多种视频格式解码和硬件加速
 * 遵循 Google C++ 编程规范
 ***************************************************************/

#include "video_decoder.h"

#include <QDebug>
#include <QFileInfo>
#include <QElapsedTimer>
#include <QMutexLocker>
#include <QtMath>

extern "C" {
#include <libavutil/pixdesc.h>
#include <libavutil/error.h>
}

VideoDecoder::VideoDecoder(QObject *parent)
    : QObject(parent),
      format_context_(nullptr),
      codec_context_(nullptr),
      codec_(nullptr),
      video_stream_(nullptr),
      packet_(nullptr),
      frame_(nullptr),
      hw_device_ctx_(nullptr),
      hw_frames_ctx_(nullptr),
      hw_accel_type_(kAuto),
      hw_accel_enabled_(false),
      current_state_(kIdle),
      video_stream_index_(-1),
      duration_ms_(0),
      current_position_ms_(0),
      frame_rate_(0.0) {

    InitializeFFmpeg();
    qDebug() << "VideoDecoder 初始化完成";
}

VideoDecoder::~VideoDecoder() {
    CloseFile();
    CleanupFFmpeg();
    qDebug() << "VideoDecoder 销毁完成";
}

bool VideoDecoder::InitializeFFmpeg() {
    // 分配 AVPacket
    packet_ = av_packet_alloc();
    if (!packet_) {
        qCritical() << "无法分配 AVPacket";
        return false;
    }
    
    // 分配 AVFrame
    frame_ = av_frame_alloc();
    if (!frame_) {
        qCritical() << "无法分配 AVFrame";
        return false;
    }
    
    qDebug() << "FFmpeg 初始化成功，版本:" << av_version_info();
    return true;
}

void VideoDecoder::CleanupFFmpeg() {
    if (packet_) {
        av_packet_free(&packet_);
    }
    
    if (frame_) {
        av_frame_free(&frame_);
    }
    
    CleanupHardwareAccel();
}

bool VideoDecoder::OpenFile(const QString &file_path) {
    if (file_path.isEmpty()) {
        EmitError("文件路径为空");
        return false;
    }
    
    // 检查文件是否存在
    QFileInfo file_info(file_path);
    if (!file_info.exists() || !file_info.isFile()) {
        EmitError(QString("文件不存在: %1").arg(file_path));
        return false;
    }
    
    // 关闭当前文件
    CloseFile();
    
    UpdateState(kOpening);
    current_file_ = file_path;
    
    qDebug() << "正在打开文件:" << file_path;
    
    // 打开文件
    int ret = avformat_open_input(&format_context_, file_path.toUtf8().constData(), nullptr, nullptr);
    if (ret < 0) {
        EmitError(QString("无法打开文件: %1").arg(GetFFmpegErrorString(ret)));
        UpdateState(kError);
        return false;
    }
    
    // 查找流信息
    ret = avformat_find_stream_info(format_context_, nullptr);
    if (ret < 0) {
        EmitError(QString("无法找到流信息: %1").arg(GetFFmpegErrorString(ret)));
        UpdateState(kError);
        return false;
    }
    
    // 打开视频流
    if (!OpenVideoStream()) {
        UpdateState(kError);
        return false;
    }
    
    // 获取视频时长
    if (format_context_->duration != AV_NOPTS_VALUE) {
        duration_ms_ = (format_context_->duration / AV_TIME_BASE) * 1000;
    } else if (video_stream_->duration != AV_NOPTS_VALUE) {
        duration_ms_ = av_rescale_q(video_stream_->duration, video_stream_->time_base, {1, 1000});
    } else {
        duration_ms_ = 0;
        qWarning() << "无法获取视频时长";
    }
    
    // 获取帧率
    if (video_stream_->avg_frame_rate.den != 0) {
        frame_rate_ = av_q2d(video_stream_->avg_frame_rate);
    } else if (video_stream_->r_frame_rate.den != 0) {
        frame_rate_ = av_q2d(video_stream_->r_frame_rate);
    } else {
        frame_rate_ = 25.0; // 默认帧率
    }
    
    // 重置位置和统计
    current_position_ms_ = 0;
    ResetStats();
    
    UpdateState(kReady);
    
    // 记录流信息
    LogStreamInfo();
    
    // 发射信号
    emit DurationChanged(duration_ms_);
    emit PositionChanged(current_position_ms_);
    
    qDebug() << "文件打开成功:" << file_path;
    qDebug() << "视频时长:" << duration_ms_ << "ms, 帧率:" << frame_rate_;
    
    return true;
}

void VideoDecoder::CloseFile() {
    if (current_state_ == kIdle) {
        return;
    }
    
    qDebug() << "正在关闭文件:" << current_file_;
    
    UpdateState(kIdle);
    
    CloseVideoStream();
    
    if (format_context_) {
        avformat_close_input(&format_context_);
        format_context_ = nullptr;
    }
    
    current_file_.clear();
    video_stream_index_ = -1;
    duration_ms_ = 0;
    current_position_ms_ = 0;
    frame_rate_ = 0.0;
    
    qDebug() << "文件关闭完成";
}

bool VideoDecoder::IsFileOpen() const {
    QMutexLocker locker(&state_mutex_);
    return current_state_ != kIdle && current_state_ != kError;
}

QString VideoDecoder::GetCurrentFile() const {
    QMutexLocker locker(&state_mutex_);
    return current_file_;
}

bool VideoDecoder::OpenVideoStream() {
    // 查找最佳视频流
    video_stream_index_ = FindBestVideoStream();
    if (video_stream_index_ < 0) {
        EmitError("找不到视频流");
        return false;
    }
    
    video_stream_ = format_context_->streams[video_stream_index_];
    
    // 查找解码器
    codec_ = avcodec_find_decoder(video_stream_->codecpar->codec_id);
    if (!codec_) {
        EmitError(QString("找不到解码器，编解码器ID: %1").arg(video_stream_->codecpar->codec_id));
        return false;
    }
    
    // 分配解码器上下文
    codec_context_ = avcodec_alloc_context3(codec_);
    if (!codec_context_) {
        EmitError("无法分配解码器上下文");
        return false;
    }
    
    // 复制编解码器参数
    int ret = avcodec_parameters_to_context(codec_context_, video_stream_->codecpar);
    if (ret < 0) {
        EmitError(QString("无法复制编解码器参数: %1").arg(GetFFmpegErrorString(ret)));
        return false;
    }
    
    // 初始化硬件加速
    InitHardwareAccel();
    
    // FFmpeg 7.1.1 特定优化选项
    AVDictionary *options = nullptr;
    
    // 启用多线程解码（FFmpeg 7.x 改进）
    av_dict_set(&options, "threads", "auto", 0);
    
    // 设置线程类型（slice + frame threading）
    av_dict_set(&options, "thread_type", "slice+frame", 0);
    
    // 低延迟模式（适合实时播放）
    av_dict_set(&options, "flags", "low_delay", 0);
    
    // 打开解码器
    ret = avcodec_open2(codec_context_, codec_, &options);
    av_dict_free(&options);
    
    if (ret < 0) {
        // 如果硬件解码器打开失败，尝试回退到软件解码
        if (hw_accel_enabled_) {
            qWarning() << "硬件解码器打开失败:" << GetFFmpegErrorString(ret) << "，尝试软件解码";
            
            // 清理硬件加速配置
            CleanupHardwareAccel();
            codec_context_->hw_device_ctx = nullptr;
            hw_accel_enabled_ = false;
            
            // 重新设置选项并尝试软件解码
            AVDictionary *sw_options = nullptr;
            av_dict_set(&sw_options, "threads", "auto", 0);
            av_dict_set(&sw_options, "thread_type", "slice+frame", 0);
            av_dict_set(&sw_options, "flags", "low_delay", 0);
            
            ret = avcodec_open2(codec_context_, codec_, &sw_options);
            av_dict_free(&sw_options);
            
            if (ret < 0) {
                EmitError(QString("软件解码器也无法打开: %1").arg(GetFFmpegErrorString(ret)));
                return false;
            }
            
            qDebug() << "成功回退到软件解码";
            emit HardwareAccelChanged(false);
        } else {
            EmitError(QString("无法打开解码器: %1").arg(GetFFmpegErrorString(ret)));
            return false;
        }
    }
    
    qDebug() << "视频流打开成功, 编解码器:" << codec_->name
             << ", 尺寸:" << codec_context_->width << "x" << codec_context_->height
             << ", 像素格式:" << av_get_pix_fmt_name(codec_context_->pix_fmt)
             << ", 解码模式:" << (hw_accel_enabled_ ? "硬件加速" : "软件解码");
    
    return true;
}

void VideoDecoder::CloseVideoStream() {
    if (codec_context_) {
        avcodec_free_context(&codec_context_);
        codec_context_ = nullptr;
    }
    
    codec_ = nullptr;
    video_stream_ = nullptr;
    video_stream_index_ = -1;
    
    CleanupHardwareAccel();
}

AVFrame* VideoDecoder::DecodeNextFrame() {
    if (current_state_ != kReady && current_state_ != kDecoding) {
        return nullptr;
    }
    
    UpdateState(kDecoding);
    
    QElapsedTimer timer;
    timer.start();
    
    int decode_errors = 0;
    
    while (decode_errors < kMaxDecodeErrors) {
        // 读取数据包
        int ret = av_read_frame(format_context_, packet_);
        if (ret < 0) {
            if (ret == AVERROR_EOF) {
                // 文件结束，刷新解码器
                Flush();
                AVFrame *frame = ReceiveFrameFromDecoder();
                if (frame) {
                    return frame;
                }
                UpdateState(kEof);
                return nullptr;
            } else {
                decode_errors++;
                qWarning() << "读取帧失败:" << GetFFmpegErrorString(ret);
                continue;
            }
        }
        
        // 检查是否为视频流数据包
        if (packet_->stream_index != video_stream_index_) {
            av_packet_unref(packet_);
            continue;
        }
        
        // 发送数据包到解码器
        if (!SendPacketToDecoder(packet_)) {
            decode_errors++;
            av_packet_unref(packet_);
            continue;
        }
        
        av_packet_unref(packet_);
        
        // 接收解码后的帧
        AVFrame *decoded_frame = ReceiveFrameFromDecoder();
        if (decoded_frame) {
            // 更新位置信息
            current_position_ms_ = FrameToTimestamp(decoded_frame);
            emit PositionChanged(current_position_ms_);
            
            // 更新统计信息
            QMutexLocker locker(&state_mutex_);
            stats_.total_frames_decoded++;
            stats_.total_decode_time_ms += timer.elapsed();
            stats_.average_decode_time_ms = 
                static_cast<double>(stats_.total_decode_time_ms) / stats_.total_frames_decoded;
            
            return decoded_frame;
        }
    }
    
    // 解码错误太多
    QMutexLocker locker(&state_mutex_);
    stats_.error_count++;
    
    EmitError("解码错误次数过多");
    UpdateState(kError);
    return nullptr;
}

bool VideoDecoder::SendPacketToDecoder(AVPacket *packet) {
    int ret = avcodec_send_packet(codec_context_, packet);
    if (ret < 0) {
        if (ret == AVERROR(EAGAIN)) {
            // 需要先接收帧
            return true;
        } else if (ret == AVERROR_EOF) {
            // 解码器已关闭
            return false;
        } else {
            qWarning() << "发送数据包到解码器失败:" << GetFFmpegErrorString(ret);
            return false;
        }
    }
    return true;
}

AVFrame* VideoDecoder::ReceiveFrameFromDecoder() {
    int ret = avcodec_receive_frame(codec_context_, frame_);
    if (ret < 0) {
        if (ret == AVERROR(EAGAIN)) {
            // 需要更多数据包
            return nullptr;
        } else if (ret == AVERROR_EOF) {
            // 解码结束
            return nullptr;
        } else {
            qWarning() << "从解码器接收帧失败:" << GetFFmpegErrorString(ret);
            return nullptr;
        }
    }
    
    return frame_;
}

bool VideoDecoder::Seek(qint64 timestamp_ms) {
    if (!IsValidTimestamp(timestamp_ms)) {
        qWarning() << "无效的时间戳:" << timestamp_ms;
        return false;
    }
    
    if (current_state_ != kReady && current_state_ != kDecoding) {
        qWarning() << "当前状态不支持跳转:" << current_state_;
        return false;
    }
    
    UpdateState(kSeeking);
    
    qDebug() << "跳转到位置:" << timestamp_ms << "ms";
    
    // 转换时间戳
    int64_t timestamp = av_rescale_q(timestamp_ms, {1, 1000}, video_stream_->time_base);
    
    // 执行跳转
    int ret = av_seek_frame(format_context_, video_stream_index_, timestamp, kSeekFlags);
    if (ret < 0) {
        EmitError(QString("跳转失败: %1").arg(GetFFmpegErrorString(ret)));
        UpdateState(kError);
        return false;
    }
    
    // 刷新解码器缓冲区
    avcodec_flush_buffers(codec_context_);
    
    // 更新统计和状态
    {
        QMutexLocker locker(&state_mutex_);
        current_position_ms_ = timestamp_ms;
        stats_.seek_count++;
        current_state_ = kReady;
    }
    
    // 在锁外发射信号，避免死锁
    emit StateChanged(static_cast<int>(kReady));
    emit PositionChanged(timestamp_ms);
    
    qDebug() << "跳转完成，位置:" << timestamp_ms << "ms";
    return true;
}

bool VideoDecoder::SeekToKeyFrame(qint64 timestamp_ms) {
    // 使用 AVSEEK_FLAG_ANY 查找最近的关键帧
    if (!IsValidTimestamp(timestamp_ms)) {
        return false;
    }
    
    UpdateState(kSeeking);
    
    int64_t timestamp = av_rescale_q(timestamp_ms, {1, 1000}, video_stream_->time_base);
    
    int ret = av_seek_frame(format_context_, video_stream_index_, timestamp, 
                           AVSEEK_FLAG_BACKWARD | AVSEEK_FLAG_ANY);
    if (ret < 0) {
        EmitError(QString("关键帧跳转失败: %1").arg(GetFFmpegErrorString(ret)));
        UpdateState(kError);
        return false;
    }
    
    avcodec_flush_buffers(codec_context_);
    
    // 更新状态，避免死锁
    {
        QMutexLocker locker(&state_mutex_);
        current_state_ = kReady;
    }
    
    // 在锁外发射信号
    emit StateChanged(static_cast<int>(kReady));
    return true;
}

void VideoDecoder::Flush() {
    if (!codec_context_) {
        return;
    }
    
    // 发送空包刷新解码器
    avcodec_send_packet(codec_context_, nullptr);
}

// 获取器方法实现
qint64 VideoDecoder::GetDuration() const {
    QMutexLocker locker(&state_mutex_);
    return duration_ms_;
}

qint64 VideoDecoder::GetPosition() const {
    QMutexLocker locker(&state_mutex_);
    return current_position_ms_;
}

int VideoDecoder::GetWidth() const {
    return codec_context_ ? codec_context_->width : 0;
}

int VideoDecoder::GetHeight() const {
    return codec_context_ ? codec_context_->height : 0;
}

double VideoDecoder::GetFrameRate() const {
    QMutexLocker locker(&state_mutex_);
    return frame_rate_;
}

QString VideoDecoder::GetCodecName() const {
    return codec_ ? QString(codec_->name) : QString();
}

QString VideoDecoder::GetPixelFormat() const {
    if (!codec_context_) {
        return QString();
    }
    return QString(av_get_pix_fmt_name(codec_context_->pix_fmt));
}

qint64 VideoDecoder::GetBitrate() const {
    return codec_context_ ? codec_context_->bit_rate : 0;
}

VideoDecoder::DecoderState VideoDecoder::GetState() const {
    QMutexLocker locker(&state_mutex_);
    return current_state_;
}

bool VideoDecoder::IsSeekable() const {
    return format_context_ && (format_context_->iformat->flags & AVFMT_SEEK_TO_PTS);
}

bool VideoDecoder::HasVideoStream() const {
    return video_stream_index_ >= 0;
}

// 硬件加速相关方法
void VideoDecoder::SetHardwareAccelType(HardwareAccelType type) {
    hw_accel_type_ = type;
    qDebug() << "设置硬件加速类型:" << type;
}

VideoDecoder::HardwareAccelType VideoDecoder::GetHardwareAccelType() const {
    return hw_accel_type_;
}

bool VideoDecoder::IsHardwareAccelEnabled() const {
    return hw_accel_enabled_;
}

QStringList VideoDecoder::GetSupportedHardwareAccels() const {
    QStringList supported;
    
    // 检查支持的硬件加速
    if (CheckHardwareAccelSupport("d3d11va")) {
        supported << "D3D11VA";
    }
    if (CheckHardwareAccelSupport("nvdec")) {
        supported << "NVDEC";
    }
    if (CheckHardwareAccelSupport("qsv")) {
        supported << "QSV";
    }
    
    return supported;
}

bool VideoDecoder::InitHardwareAccel() {
    if (hw_accel_type_ == kNoHardwareAccel) {
        return true;
    }
    
    // FFmpeg 7.1.1 支持更好的硬件加速
    if (hw_accel_type_ != kNoHardwareAccel) {
        // 尝试初始化硬件加速
        AVHWDeviceType hw_type = GetHWDeviceType(hw_accel_type_);
        if (hw_type != AV_HWDEVICE_TYPE_NONE) {
            int ret = av_hwdevice_ctx_create(&hw_device_ctx_, hw_type, nullptr, nullptr, 0);
            if (ret >= 0) {
                codec_context_->hw_device_ctx = av_buffer_ref(hw_device_ctx_);
                hw_accel_enabled_ = true;
                qDebug() << "硬件加速初始化成功，类型:" << av_hwdevice_get_type_name(hw_type);
            } else {
                qWarning() << "硬件加速初始化失败，回退到软件解码";
                hw_accel_enabled_ = false;
            }
        }
    } else {
        hw_accel_enabled_ = false;
    }
    
    emit HardwareAccelChanged(hw_accel_enabled_);
    return true;
}

void VideoDecoder::CleanupHardwareAccel() {
    if (hw_device_ctx_) {
        av_buffer_unref(&hw_device_ctx_);
    }
    if (hw_frames_ctx_) {
        av_buffer_unref(&hw_frames_ctx_);
    }
    hw_accel_enabled_ = false;
}

bool VideoDecoder::CheckHardwareAccelSupport(const char* hw_name) const {
    AVHWDeviceType type = av_hwdevice_find_type_by_name(hw_name);
    return type != AV_HWDEVICE_TYPE_NONE;
}

AVHWDeviceType VideoDecoder::GetHWDeviceType(HardwareAccelType type) const {
    switch (type) {
        case kD3D11VA:
            return AV_HWDEVICE_TYPE_D3D11VA;
        case kNVDEC:
            return AV_HWDEVICE_TYPE_CUDA;
        case kQSV:
            return AV_HWDEVICE_TYPE_QSV;
        case kAuto:
            // 自动选择：优先级 D3D11VA > NVDEC > QSV
            if (CheckHardwareAccelSupport("d3d11va")) {
                qDebug() << "自动选择硬件加速: D3D11VA";
                return AV_HWDEVICE_TYPE_D3D11VA;
            } else if (CheckHardwareAccelSupport("nvdec")) {
                qDebug() << "自动选择硬件加速: NVDEC";
                return AV_HWDEVICE_TYPE_CUDA;
            } else if (CheckHardwareAccelSupport("qsv")) {
                qDebug() << "自动选择硬件加速: QSV";
                return AV_HWDEVICE_TYPE_QSV;
            }
            qDebug() << "未找到可用的硬件加速，使用软件解码";
            return AV_HWDEVICE_TYPE_NONE;
        default:
            return AV_HWDEVICE_TYPE_NONE;
    }
}

// 统计信息
VideoDecoder::DecoderStats VideoDecoder::GetStats() const {
    QMutexLocker locker(&state_mutex_);
    return stats_;
}

void VideoDecoder::ResetStats() {
    QMutexLocker locker(&state_mutex_);
    stats_ = DecoderStats();
}

// 工具函数实现
void VideoDecoder::UpdateState(DecoderState new_state) {
    DecoderState old_state;
    
    // 临界区：更新状态
    {
        QMutexLocker locker(&state_mutex_);
        old_state = current_state_;
        if (current_state_ != new_state) {
            current_state_ = new_state;
        }
    }
    
    // 在锁外发射信号，避免死锁
    if (old_state != new_state) {
        emit StateChanged(static_cast<int>(new_state));
        qDebug() << "解码器状态变化:" << new_state;
    }
}

void VideoDecoder::EmitError(const QString &error_message) {
    qCritical() << "VideoDecoder 错误:" << error_message;
    emit ErrorOccurred(error_message);
}

QString VideoDecoder::GetFFmpegErrorString(int error_code) const {
    char error_buf[AV_ERROR_MAX_STRING_SIZE];
    av_strerror(error_code, error_buf, AV_ERROR_MAX_STRING_SIZE);
    return QString::fromUtf8(error_buf);
}

bool VideoDecoder::IsValidTimestamp(qint64 timestamp) const {
    return timestamp >= 0 && timestamp <= duration_ms_;
}

int VideoDecoder::FindBestVideoStream() {
    return av_find_best_stream(format_context_, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
}

void VideoDecoder::LogStreamInfo() {
    if (!format_context_) {
        return;
    }
    
    qDebug() << "=== 媒体文件信息 ===";
    qDebug() << "文件:" << current_file_;
    qDebug() << "格式:" << format_context_->iformat->name;
    qDebug() << "时长:" << duration_ms_ << "ms";
    qDebug() << "流数量:" << format_context_->nb_streams;
    
    if (video_stream_) {
        qDebug() << "视频流索引:" << video_stream_index_;
        qDebug() << "编解码器:" << codec_->name;
        qDebug() << "尺寸:" << GetWidth() << "x" << GetHeight();
        qDebug() << "像素格式:" << GetPixelFormat();
        qDebug() << "帧率:" << frame_rate_;
        qDebug() << "比特率:" << GetBitrate();
    }
    qDebug() << "==================";
}

qint64 VideoDecoder::FrameToTimestamp(const AVFrame *frame) const {
    if (!frame || !video_stream_) {
        return 0;
    }
    
    int64_t pts = frame->pts;
    if (pts == AV_NOPTS_VALUE) {
        pts = frame->pkt_dts;
    }
    
    if (pts == AV_NOPTS_VALUE) {
        return current_position_ms_;
    }
    
    return av_rescale_q(pts, video_stream_->time_base, {1, 1000});
}

qint64 VideoDecoder::TimestampToFrame(qint64 timestamp_ms) const {
    if (frame_rate_ <= 0) {
        return 0;
    }
    
    return static_cast<qint64>((timestamp_ms / 1000.0) * frame_rate_);
}

bool VideoDecoder::IsKeyFrame(const AVFrame *frame) const {
    return frame && (frame->flags & AV_FRAME_FLAG_KEY);
}

void VideoDecoder::OnDecodingError(const QString &error) {
    EmitError(error);
    UpdateState(kError);
}
