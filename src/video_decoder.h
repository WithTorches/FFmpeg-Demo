/***************************************************************
 * VideoDecoder 头文件
 * FFmpeg 视频解码器封装类
 * 支持多种视频格式解码和硬件加速
 * 遵循 Google C++ 编程规范
 ***************************************************************/

#ifndef VIDEO_DECODER_H
#define VIDEO_DECODER_H

#include <QString>
#include <QObject>
#include <QMutex>
#include <QThread>
#include <QQueue>
#include <QWaitCondition>
#include <memory>

extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavutil/avutil.h>
#include <libavutil/time.h>
#include <libavutil/hwcontext.h>
}

#pragma execution_character_set("utf-8")

class VideoDecoder : public QObject {
    Q_OBJECT

public:
    // 解码器状态枚举
    enum DecoderState {
        kIdle = 0,              // 空闲状态
        kOpening = 1,           // 正在打开文件
        kReady = 2,             // 准备就绪
        kDecoding = 3,          // 正在解码
        kSeeking = 4,           // 正在跳转
        kEof = 5,               // 文件结束
        kError = 6              // 错误状态
    };

    // 硬件加速类型
    enum HardwareAccelType {
        kNoHardwareAccel = 0,   // 无硬件加速
        kD3D11VA = 1,           // D3D11VA (Windows)
        kNVDEC = 2,             // NVIDIA 硬件解码
        kQSV = 3,               // Intel Quick Sync Video
        kAuto = 4               // 自动选择
    };

    explicit VideoDecoder(QObject *parent = nullptr);
    ~VideoDecoder() override;

    // 文件操作
    bool OpenFile(const QString &file_path);
    void CloseFile();
    bool IsFileOpen() const;
    QString GetCurrentFile() const;

    // 视频信息获取
    qint64 GetDuration() const;                     // 获取总时长（毫秒）
    qint64 GetPosition() const;                     // 获取当前位置（毫秒）
    int GetWidth() const;                           // 获取视频宽度
    int GetHeight() const;                          // 获取视频高度
    double GetFrameRate() const;                    // 获取帧率
    QString GetCodecName() const;                   // 获取编解码器名称
    QString GetPixelFormat() const;                 // 获取像素格式
    qint64 GetBitrate() const;                      // 获取比特率

    // 解码控制
    AVFrame* DecodeNextFrame();                     // 解码下一帧
    bool Seek(qint64 timestamp_ms);                 // 跳转到指定时间戳
    bool SeekToKeyFrame(qint64 timestamp_ms);       // 跳转到关键帧
    void Flush();                                   // 刷新解码器缓冲区

    // 状态查询
    DecoderState GetState() const;
    bool IsSeekable() const;
    bool HasVideoStream() const;
    
    // 硬件加速控制
    void SetHardwareAccelType(HardwareAccelType type);
    HardwareAccelType GetHardwareAccelType() const;
    bool IsHardwareAccelEnabled() const;
    QStringList GetSupportedHardwareAccels() const;

    // 统计信息
    struct DecoderStats {
        int total_frames_decoded = 0;
        int frames_dropped = 0;
        qint64 total_decode_time_ms = 0;
        double average_decode_time_ms = 0.0;
        int seek_count = 0;
        int error_count = 0;
    };
    
    DecoderStats GetStats() const;
    void ResetStats();

signals:
    // 状态变化信号
    void StateChanged(int new_state);
    void DurationChanged(qint64 duration_ms);
    void PositionChanged(qint64 position_ms);
    
    // 错误信号
    void ErrorOccurred(const QString &error_message);
    
    // 硬件加速状态信号
    void HardwareAccelChanged(bool enabled);

private slots:
    // 内部槽函数
    void OnDecodingError(const QString &error);

private:
    // 初始化和清理
    bool InitializeFFmpeg();
    void CleanupFFmpeg();
    bool OpenVideoStream();
    void CloseVideoStream();
    
    // 硬件加速管理
    bool InitHardwareAccel();
    void CleanupHardwareAccel();
    bool CheckHardwareAccelSupport(const char* hw_name) const;
    AVHWDeviceType GetHWDeviceType(HardwareAccelType type) const;
    
    // 解码辅助函数
    bool SendPacketToDecoder(AVPacket *packet);
    AVFrame* ReceiveFrameFromDecoder();
    bool IsKeyFrame(const AVFrame *frame) const;
    qint64 FrameToTimestamp(const AVFrame *frame) const;
    qint64 TimestampToFrame(qint64 timestamp_ms) const;
    
    // 工具函数
    void UpdateState(DecoderState new_state);
    void EmitError(const QString &error_message);
    QString GetFFmpegErrorString(int error_code) const;
    bool IsValidTimestamp(qint64 timestamp) const;
    
    // 查找流
    int FindBestVideoStream();
    void LogStreamInfo();

    // FFmpeg 组件
    AVFormatContext *format_context_;               // 格式上下文
    AVCodecContext *codec_context_;                 // 编解码器上下文
    const AVCodec *codec_;                          // 编解码器
    AVStream *video_stream_;                        // 视频流
    AVPacket *packet_;                              // 数据包
    AVFrame *frame_;                                // 帧数据
    
    // 硬件加速相关
    AVBufferRef *hw_device_ctx_;                    // 硬件设备上下文
    AVBufferRef *hw_frames_ctx_;                    // 硬件帧上下文
    HardwareAccelType hw_accel_type_;               // 硬件加速类型
    bool hw_accel_enabled_;                         // 硬件加速是否启用

    // 状态管理
    mutable QMutex state_mutex_;                    // 状态互斥锁
    DecoderState current_state_;                    // 当前状态
    QString current_file_;                          // 当前文件路径
    int video_stream_index_;                        // 视频流索引
    
    // 视频信息
    qint64 duration_ms_;                            // 视频时长（毫秒）
    qint64 current_position_ms_;                    // 当前位置（毫秒）
    double frame_rate_;                             // 帧率
    
    // 统计信息
    mutable DecoderStats stats_;                    // 解码统计
    
    // 常量配置
    static constexpr int kMaxDecodeErrors = 10;     // 最大解码错误次数
    static constexpr int kSeekFlags = AVSEEK_FLAG_BACKWARD; // 跳转标志
    static constexpr int kFlushPacketSize = 0;      // 刷新包大小

    Q_DISABLE_COPY(VideoDecoder)
};

#endif  // VIDEO_DECODER_H
