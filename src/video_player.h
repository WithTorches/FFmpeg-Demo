/***************************************************************
 * 视频播放器核心逻辑头文件
 * 基于 FFmpeg 解码器，提供播放控制接口
 * 遵循 Google C++ 编程规范
 ***************************************************************/

#ifndef VIDEO_PLAYER_H
#define VIDEO_PLAYER_H

#include <QObject>
#include <QString>
#include <QTimer>
#include <QThread>
#include <QMutex>
#include <QWaitCondition>
#include <QQueue>
#include <memory>

extern "C" {
#include <libavutil/frame.h>
}

#pragma execution_character_set("utf-8")

// 前向声明
class VideoGraphicsView;
class VideoDecoder;
class FrameConverter;
class PlaybackWorker;

class VideoPlayer : public QObject {
    Q_OBJECT

public:
    // 播放状态枚举
    enum PlaybackState {
        kStoppedState = 0,
        kPlayingState = 1,
        kPausedState = 2,
        kLoadingState = 3,
        kErrorState = 4
    };

    explicit VideoPlayer(QObject *parent = nullptr);
    ~VideoPlayer() override;

    // 设置视频显示组件
    void SetDisplayWidget(VideoGraphicsView *graphics_view);

    // 播放控制接口
    void LoadFile(const QString &file_path);
    void Play();
    void Pause();
    void Stop();
    void Seek(qint64 position_ms);

    // 状态查询接口
    PlaybackState GetState() const;
    qint64 GetPosition() const;      // 获取当前位置（毫秒）
    qint64 GetDuration() const;      // 获取总时长（毫秒）
    bool IsSeekable() const;
    QString GetCurrentFile() const;

    // 播放速度控制
    void SetSpeed(qreal speed);
    qreal GetSpeed() const;
    
    // 硬件加速控制
    void SetHardwareAccelEnabled(bool enabled);
    bool IsHardwareAccelEnabled() const;
    
    // 视频信息获取
    int GetVideoWidth() const;
    int GetVideoHeight() const;
    double GetFrameRate() const;
    QString GetCodecName() const;
    QString GetPixelFormat() const;

signals:
    // 状态变化信号
    void StateChanged(int state);
    void PositionChanged(qint64 position);
    void DurationChanged(qint64 duration);
    void SeekableChanged(bool seekable);
    void SpeedChanged(qreal speed);

    // 媒体状态信号
    void MediaLoaded();
    void MediaFailed(const QString &error_message);
    void EndOfMedia();

    // 播放进度信号
    void PlaybackStarted(qint64 position);
    void PlaybackPaused(qint64 position);
    void PlaybackStopped(qint64 position);
    
    // 硬件加速状态信号
    void HardwareAccelChanged(bool enabled);

private slots:
    // 解码器信号处理槽
    void OnDecoderStateChanged(int state);
    void OnDecoderDurationChanged(qint64 duration);
    void OnDecoderPositionChanged(qint64 position);
    void OnDecoderError(const QString &error_message);
    void OnDecoderHardwareAccelChanged(bool enabled);

    // 播放工作线程信号处理槽
    void OnWorkerFrameReady(const QImage &frame);
    void OnWorkerPlaybackFinished();
    void OnWorkerError(const QString &error);
    void OnWorkerPositionUpdated(qint64 position);

    // 定时器槽函数
    void OnPlaybackTimer();
    void OnPositionUpdateTimer();

private:
    // 内部工具函数
    void InitializeComponents();
    void CleanupComponents();
    void ResetPlayerState();
    void SetupConnections();
    void UpdatePlaybackState(PlaybackState new_state);
    void UpdatePlaybackStateInternal(PlaybackState new_state);  // 内部版本，假设已持有锁
    QString PlaybackStateToString(PlaybackState state) const;
    
    // 播放控制
    void StartPlayback();
    void StopPlayback();
    void PausePlayback();
    
    // 速度控制
    void UpdatePlaybackSpeed();
    qint64 CalculateFrameInterval() const;

    // 核心组件
    std::unique_ptr<VideoDecoder> video_decoder_;       // FFmpeg 解码器
    std::unique_ptr<FrameConverter> frame_converter_;   // 帧转换器
    VideoGraphicsView *graphics_view_;                  // 视频显示组件
    
    // 工作线程
    std::unique_ptr<QThread> worker_thread_;            // 播放工作线程
    std::unique_ptr<PlaybackWorker> worker_;            // 播放工作对象

    // 状态管理
    mutable QMutex state_mutex_;                        // 状态互斥锁
    PlaybackState current_state_;                       // 当前播放状态
    QString current_file_path_;                         // 当前加载的文件路径
    qint64 current_duration_;                           // 当前媒体总时长
    qint64 current_position_;                           // 当前播放位置
    qreal current_speed_;                               // 当前播放速度
    bool hardware_accel_enabled_;                       // 硬件加速是否启用
    bool seeking_;                                      // 是否正在跳转

    // 定时器
    QTimer *playback_timer_;                            // 播放定时器
    QTimer *position_timer_;                            // 位置更新定时器

    // 播放控制
    bool should_play_;                                  // 是否应该播放
    qint64 target_position_;                            // 目标播放位置
    qint64 last_frame_time_;                            // 上一帧时间戳

    // 常量配置
    static constexpr int kPositionUpdateInterval = 100;    // 位置更新间隔（毫秒）
    static constexpr qreal kDefaultSpeed = 1.0;            // 默认播放速度
    static constexpr qreal kMinSpeed = 0.25;               // 最小播放速度
    static constexpr qreal kMaxSpeed = 4.0;                // 最大播放速度
    static constexpr int kFrameQueueSize = 10;             // 帧队列大小

    Q_DISABLE_COPY(VideoPlayer)
};

// 播放工作线程类
class PlaybackWorker : public QObject {
    Q_OBJECT

public:
    explicit PlaybackWorker(VideoDecoder *decoder, FrameConverter *converter);
    ~PlaybackWorker() override;

public slots:
    // 播放控制槽
    void StartDecoding();
    void StopDecoding();
    void SeekTo(qint64 position_ms);
    void SetSpeed(qreal speed);

signals:
    // 工作结果信号
    void FrameReady(const QImage &frame);
    void PlaybackFinished();
    void ErrorOccurred(const QString &error);
    void PositionUpdated(qint64 position);

private slots:
    void ProcessFrame();

private:
    VideoDecoder *decoder_;                             // 解码器指针（不拥有）
    FrameConverter *converter_;                         // 转换器指针（不拥有）
    
    QTimer *decode_timer_;                              // 解码定时器
    QMutex worker_mutex_;                               // 工作互斥锁
    
    bool should_decode_;                                // 是否应该解码
    qreal playback_speed_;                              // 播放速度
    qint64 last_decode_time_;                           // 上次解码时间
    
    static constexpr int kDecodeInterval = 33;          // 解码间隔（约30fps）

    Q_DISABLE_COPY(PlaybackWorker)
};

#endif  // VIDEO_PLAYER_H
