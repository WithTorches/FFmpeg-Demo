/***************************************************************
 * 视频播放器核心逻辑实现文件
 * 基于 FFmpeg 解码器，提供播放控制接口
 * 遵循 Google C++ 编程规范
 ***************************************************************/

#include "video_player.h"
#include "video_graphics_view.h"
#include "video_decoder.h"
#include "frame_converter.h"

#include <QDebug>
#include <QFileInfo>
#include <QMutexLocker>
#include <QElapsedTimer>
#include <QtMath>

VideoPlayer::VideoPlayer(QObject *parent)
    : QObject(parent),
      video_decoder_(std::make_unique<VideoDecoder>(this)),
      frame_converter_(std::make_unique<FrameConverter>()),
      graphics_view_(nullptr),
      worker_thread_(std::make_unique<QThread>(this)),
      worker_(nullptr),
      current_state_(kStoppedState),
      current_duration_(0),
      current_position_(0),
      current_speed_(kDefaultSpeed),
      hardware_accel_enabled_(true),
      seeking_(false),
      playback_timer_(new QTimer(this)),
      position_timer_(new QTimer(this)),
      should_play_(false),
      target_position_(0),
      last_frame_time_(0) {

    InitializeComponents();
    qDebug() << "VideoPlayer 初始化完成";
}

VideoPlayer::~VideoPlayer() {
    CleanupComponents();
    qDebug() << "VideoPlayer 销毁完成";
}

void VideoPlayer::InitializeComponents() {
    // 创建播放工作对象
    worker_ = std::make_unique<PlaybackWorker>(video_decoder_.get(), frame_converter_.get());
    worker_->moveToThread(worker_thread_.get());
    
    // 设置定时器
    playback_timer_->setInterval(CalculateFrameInterval());
    playback_timer_->setSingleShot(false);
    
    position_timer_->setInterval(kPositionUpdateInterval);
    position_timer_->setSingleShot(false);
    
    // 建立信号连接
    SetupConnections();
    
    // 启动工作线程
    worker_thread_->start();
    
    // 初始化硬件加速设置（默认启用）
    SetHardwareAccelEnabled(hardware_accel_enabled_);
    
    qDebug() << "VideoPlayer 组件初始化完成";
}

void VideoPlayer::CleanupComponents() {
    // 停止播放
    Stop();
    
    // 停止并等待工作线程结束
    if (worker_thread_ && worker_thread_->isRunning()) {
        worker_thread_->quit();
        worker_thread_->wait(3000);  // 等待3秒
    }
    
    // 清理组件
    worker_.reset();
    worker_thread_.reset();
    
    qDebug() << "VideoPlayer 组件清理完成";
}

void VideoPlayer::SetupConnections() {
    // 解码器信号连接 - 使用排队连接避免死锁
    connect(video_decoder_.get(), &VideoDecoder::StateChanged,
            this, &VideoPlayer::OnDecoderStateChanged, Qt::QueuedConnection);
    connect(video_decoder_.get(), &VideoDecoder::DurationChanged,
            this, &VideoPlayer::OnDecoderDurationChanged, Qt::QueuedConnection);
    connect(video_decoder_.get(), &VideoDecoder::PositionChanged,
            this, &VideoPlayer::OnDecoderPositionChanged, Qt::QueuedConnection);
    connect(video_decoder_.get(), &VideoDecoder::ErrorOccurred,
            this, &VideoPlayer::OnDecoderError, Qt::QueuedConnection);
    connect(video_decoder_.get(), &VideoDecoder::HardwareAccelChanged,
            this, &VideoPlayer::OnDecoderHardwareAccelChanged, Qt::QueuedConnection);
    
    // 播放工作线程信号连接
    if (worker_) {
        connect(worker_.get(), &PlaybackWorker::FrameReady,
                this, &VideoPlayer::OnWorkerFrameReady);
        connect(worker_.get(), &PlaybackWorker::PlaybackFinished,
                this, &VideoPlayer::OnWorkerPlaybackFinished);
        connect(worker_.get(), &PlaybackWorker::ErrorOccurred,
                this, &VideoPlayer::OnWorkerError);
        connect(worker_.get(), &PlaybackWorker::PositionUpdated,
                this, &VideoPlayer::OnWorkerPositionUpdated);
    }
    
    // 定时器信号连接
    connect(playback_timer_, &QTimer::timeout,
            this, &VideoPlayer::OnPlaybackTimer);
    connect(position_timer_, &QTimer::timeout,
            this, &VideoPlayer::OnPositionUpdateTimer);
}

void VideoPlayer::SetDisplayWidget(VideoGraphicsView *graphics_view) {
    graphics_view_ = graphics_view;
    qDebug() << "设置视频显示组件:" << (graphics_view ? "成功" : "清空");
}

void VideoPlayer::LoadFile(const QString &file_path) {
    if (file_path.isEmpty()) {
        emit MediaFailed("文件路径为空");
        return;
    }
    
    // 检查文件是否存在
    QFileInfo file_info(file_path);
    if (!file_info.exists() || !file_info.isFile()) {
        emit MediaFailed(QString("文件不存在: %1").arg(file_path));
        return;
    }
    
    qDebug() << "正在加载文件:" << file_path;
    
    // 停止当前播放
    Stop();
    
    // 更新状态
    UpdatePlaybackState(kLoadingState);
    current_file_path_ = file_path;
    
    // 使用解码器打开文件
    bool success = video_decoder_->OpenFile(file_path);
    if (success) {
        qDebug() << "文件加载成功:" << file_path;
        UpdatePlaybackState(kStoppedState);
        emit MediaLoaded();
    } else {
        qDebug() << "文件加载失败:" << file_path;
        UpdatePlaybackState(kErrorState);
        emit MediaFailed("无法打开文件");
    }
}

void VideoPlayer::Play() {
    PlaybackState old_state;
    qint64 position;
    
    // 临界区：检查和更新状态
    {
        QMutexLocker locker(&state_mutex_);
        
        if (current_state_ == kLoadingState || current_state_ == kErrorState) {
            qWarning() << "当前状态不支持播放:" << PlaybackStateToString(current_state_);
            return;
        }
        
        if (current_state_ == kPlayingState) {
            qDebug() << "已经在播放中";
            return;
        }
        
        qDebug() << "开始播放";
        
        old_state = current_state_;
        should_play_ = true;
        current_state_ = kPlayingState;
        position = current_position_;
    }
    
    // 在锁外执行不需要同步的操作
    StartPlayback();
    
    // 在锁外发射信号
    if (old_state != kPlayingState) {
        emit StateChanged(static_cast<int>(kPlayingState));
        qDebug() << "播放状态变化:" << PlaybackStateToString(kPlayingState);
    }
    emit PlaybackStarted(position);
}

void VideoPlayer::Pause() {
    PlaybackState old_state;
    qint64 position;
    
    // 临界区：检查和更新状态
    {
        QMutexLocker locker(&state_mutex_);
        
        if (current_state_ != kPlayingState) {
            qDebug() << "当前不在播放状态，无法暂停";
            return;
        }
        
        qDebug() << "暂停播放";
        
        old_state = current_state_;
        should_play_ = false;
        current_state_ = kPausedState;
        position = current_position_;
    }
    
    // 在锁外执行不需要同步的操作
    PausePlayback();
    
    // 在锁外发射信号
    if (old_state != kPausedState) {
        emit StateChanged(static_cast<int>(kPausedState));
        qDebug() << "播放状态变化:" << PlaybackStateToString(kPausedState);
    }
    emit PlaybackPaused(position);
}

void VideoPlayer::Stop() {
    qDebug() << "停止播放";
    
    PlaybackState old_state;
    qint64 position;
    
    // 临界区：更新内部状态
    {
        QMutexLocker locker(&state_mutex_);
        old_state = current_state_;
        should_play_ = false;
        seeking_ = false;
        
        // 重置位置
        current_position_ = 0;
        target_position_ = 0;
        last_frame_time_ = 0;
        
        // 直接设置状态，避免嵌套锁
        current_state_ = kStoppedState;
        position = current_position_;
    }
    
    // 在锁外执行不需要同步的操作
    StopPlayback();
    
    // 清除显示
    if (graphics_view_) {
        graphics_view_->ClearFrame();
    }
    
    // 在锁外发射信号，避免死锁
    if (old_state != kStoppedState) {
        emit StateChanged(static_cast<int>(kStoppedState));
        qDebug() << "播放状态变化:" << PlaybackStateToString(kStoppedState);
    }
    emit PlaybackStopped(position);
    emit PositionChanged(position);
}

void VideoPlayer::Seek(qint64 position_ms) {
    QMutexLocker locker(&state_mutex_);
    
    if (!IsSeekable()) {
        qWarning() << "当前媒体不支持跳转";
        return;
    }
    
    if (position_ms < 0 || position_ms > current_duration_) {
        qWarning() << "跳转位置超出范围:" << position_ms;
        return;
    }
    
    qDebug() << "跳转到位置:" << position_ms << "ms";
    
    seeking_ = true;
    target_position_ = position_ms;
    
    // 通知工作线程执行跳转
    if (worker_) {
        QMetaObject::invokeMethod(worker_.get(), "SeekTo", 
                                Qt::QueuedConnection, Q_ARG(qint64, position_ms));
    }
}

// 状态查询方法实现
VideoPlayer::PlaybackState VideoPlayer::GetState() const {
    QMutexLocker locker(&state_mutex_);
    return current_state_;
}

qint64 VideoPlayer::GetPosition() const {
    QMutexLocker locker(&state_mutex_);
    return current_position_;
}

qint64 VideoPlayer::GetDuration() const {
    QMutexLocker locker(&state_mutex_);
    return current_duration_;
}

bool VideoPlayer::IsSeekable() const {
    return video_decoder_->IsSeekable();
}

QString VideoPlayer::GetCurrentFile() const {
    QMutexLocker locker(&state_mutex_);
    return current_file_path_;
}

void VideoPlayer::SetSpeed(qreal speed) {
    if (speed < kMinSpeed || speed > kMaxSpeed) {
        qWarning() << "播放速度超出范围:" << speed;
        return;
    }
    
    QMutexLocker locker(&state_mutex_);
    current_speed_ = speed;
    
    UpdatePlaybackSpeed();
    
    // 通知工作线程更新速度
    if (worker_) {
        QMetaObject::invokeMethod(worker_.get(), "SetSpeed", 
                                Qt::QueuedConnection, Q_ARG(qreal, speed));
    }
    
    emit SpeedChanged(speed);
    qDebug() << "播放速度设置为:" << speed;
}

qreal VideoPlayer::GetSpeed() const {
    QMutexLocker locker(&state_mutex_);
    return current_speed_;
}

void VideoPlayer::SetHardwareAccelEnabled(bool enabled) {
    hardware_accel_enabled_ = enabled;
    video_decoder_->SetHardwareAccelType(enabled ? VideoDecoder::kAuto : VideoDecoder::kNoHardwareAccel);
    qDebug() << "硬件加速设置为:" << (enabled ? "启用（自动选择）" : "禁用");
}

bool VideoPlayer::IsHardwareAccelEnabled() const {
    return hardware_accel_enabled_;
}

// 视频信息获取方法
int VideoPlayer::GetVideoWidth() const {
    return video_decoder_->GetWidth();
}

int VideoPlayer::GetVideoHeight() const {
    return video_decoder_->GetHeight();
}

double VideoPlayer::GetFrameRate() const {
    return video_decoder_->GetFrameRate();
}

QString VideoPlayer::GetCodecName() const {
    return video_decoder_->GetCodecName();
}

QString VideoPlayer::GetPixelFormat() const {
    return video_decoder_->GetPixelFormat();
}

// 解码器信号处理槽
void VideoPlayer::OnDecoderStateChanged(int state) {
    auto decoder_state = static_cast<VideoDecoder::DecoderState>(state);
    qDebug() << "解码器状态变化:" << state;
    
    PlaybackState new_state = current_state_;
    bool should_update = false;
    
    // 根据解码器状态更新播放器状态
    switch (decoder_state) {
        case VideoDecoder::kReady:
            if (current_state_ == kLoadingState) {
                new_state = kStoppedState;
                should_update = true;
            }
            break;
        case VideoDecoder::kError:
            new_state = kErrorState;
            should_update = true;
            break;
        case VideoDecoder::kEof:
            OnWorkerPlaybackFinished();
            return;  // OnWorkerPlaybackFinished 已经处理了状态更新
        default:
            break;
    }
    
    if (should_update) {
        // 临界区：更新状态
        {
            QMutexLocker locker(&state_mutex_);
            UpdatePlaybackStateInternal(new_state);
        }
        
        // 在锁外发射信号
        emit StateChanged(static_cast<int>(new_state));
        qDebug() << "播放状态变化:" << PlaybackStateToString(new_state);
    }
}

void VideoPlayer::OnDecoderDurationChanged(qint64 duration) {
    QMutexLocker locker(&state_mutex_);
    current_duration_ = duration;
    emit DurationChanged(duration);
    qDebug() << "视频时长:" << duration << "ms";
}

void VideoPlayer::OnDecoderPositionChanged(qint64 position) {
    if (!seeking_) {
        QMutexLocker locker(&state_mutex_);
        current_position_ = position;
        emit PositionChanged(position);
    }
}

void VideoPlayer::OnDecoderError(const QString &error_message) {
    qCritical() << "解码器错误:" << error_message;
    
    // 临界区：更新状态
    {
        QMutexLocker locker(&state_mutex_);
        UpdatePlaybackStateInternal(kErrorState);
    }
    
    // 在锁外发射信号
    emit StateChanged(static_cast<int>(kErrorState));
    qDebug() << "播放状态变化:" << PlaybackStateToString(kErrorState);
    emit MediaFailed(error_message);
}

void VideoPlayer::OnDecoderHardwareAccelChanged(bool enabled) {
    hardware_accel_enabled_ = enabled;
    emit HardwareAccelChanged(enabled);
    qDebug() << "硬件加速状态变化:" << (enabled ? "启用" : "禁用");
}

// 播放工作线程信号处理槽
void VideoPlayer::OnWorkerFrameReady(const QImage &frame) {
    if (graphics_view_ && !frame.isNull()) {
        graphics_view_->SetVideoFrame(frame);
    }
}

void VideoPlayer::OnWorkerPlaybackFinished() {
    qDebug() << "播放结束";
    
    // 临界区：更新状态
    {
        QMutexLocker locker(&state_mutex_);
        should_play_ = false;
        UpdatePlaybackStateInternal(kStoppedState);
    }
    
    // 在锁外发射信号
    emit StateChanged(static_cast<int>(kStoppedState));
    qDebug() << "播放状态变化:" << PlaybackStateToString(kStoppedState);
    emit EndOfMedia();
}

void VideoPlayer::OnWorkerError(const QString &error) {
    qCritical() << "播放工作线程错误:" << error;
    
    // 临界区：更新状态
    {
        QMutexLocker locker(&state_mutex_);
        UpdatePlaybackStateInternal(kErrorState);
    }
    
    // 在锁外发射信号
    emit StateChanged(static_cast<int>(kErrorState));
    qDebug() << "播放状态变化:" << PlaybackStateToString(kErrorState);
    emit MediaFailed(error);
}

void VideoPlayer::OnWorkerPositionUpdated(qint64 position) {
    // qDebug() << "工作线程位置更新:" << position;
    
    // 临界区：更新位置和seeking状态
    {
        QMutexLocker locker(&state_mutex_);
        current_position_ = position;
        if (seeking_) {
            seeking_ = false;  // 跳转完成，重置seeking状态
            qDebug() << "跳转完成，重置seeking状态";
        }
    }
    
    // 发射位置更新信号
    emit PositionChanged(position);
}

// 定时器槽函数
void VideoPlayer::OnPlaybackTimer() {
    // 播放定时器暂时未使用，解码由工作线程控制
}

void VideoPlayer::OnPositionUpdateTimer() {
    // 定期更新位置信息
    if (current_state_ == kPlayingState && !seeking_) {
        emit PositionChanged(current_position_);
    }
}

// 内部工具函数
void VideoPlayer::ResetPlayerState() {
    QMutexLocker locker(&state_mutex_);
    current_state_ = kStoppedState;
    current_duration_ = 0;
    current_position_ = 0;
    current_speed_ = kDefaultSpeed;
    should_play_ = false;
    seeking_ = false;
    target_position_ = 0;
    last_frame_time_ = 0;
}

void VideoPlayer::UpdatePlaybackState(PlaybackState new_state) {
    PlaybackState old_state;
    
    // 临界区：更新状态
    {
        QMutexLocker locker(&state_mutex_);
        old_state = current_state_;
        if (current_state_ != new_state) {
            current_state_ = new_state;
        }
    }
    
    // 在锁外发射信号
    if (old_state != new_state) {
        emit StateChanged(static_cast<int>(new_state));
        qDebug() << "播放状态变化:" << PlaybackStateToString(new_state);
    }
}

void VideoPlayer::UpdatePlaybackStateInternal(PlaybackState new_state) {
    // 内部版本，假设已经持有锁，不重复加锁
    if (current_state_ != new_state) {
        current_state_ = new_state;
    }
}

QString VideoPlayer::PlaybackStateToString(PlaybackState state) const {
    switch (state) {
        case kStoppedState: return "停止";
        case kPlayingState: return "播放";
        case kPausedState: return "暂停";
        case kLoadingState: return "加载中";
        case kErrorState: return "错误";
        default: return "未知";
    }
}

void VideoPlayer::StartPlayback() {
    if (worker_) {
        QMetaObject::invokeMethod(worker_.get(), "StartDecoding", Qt::QueuedConnection);
    }
    position_timer_->start();
}

void VideoPlayer::StopPlayback() {
    if (worker_) {
        QMetaObject::invokeMethod(worker_.get(), "StopDecoding", Qt::QueuedConnection);
    }
    playback_timer_->stop();
    position_timer_->stop();
}

void VideoPlayer::PausePlayback() {
    if (worker_) {
        QMetaObject::invokeMethod(worker_.get(), "StopDecoding", Qt::QueuedConnection);
    }
    playback_timer_->stop();
    position_timer_->stop();
}

void VideoPlayer::UpdatePlaybackSpeed() {
    // 根据播放速度调整帧间隔
    playback_timer_->setInterval(CalculateFrameInterval());
    qDebug() << "更新播放速度，帧间隔:" << CalculateFrameInterval() << "ms";
}

qint64 VideoPlayer::CalculateFrameInterval() const {
    double frame_rate = GetFrameRate();
    if (frame_rate <= 0) {
        frame_rate = 25.0;  // 默认帧率
    }
    
    double interval = (1000.0 / frame_rate) / current_speed_;
    return static_cast<qint64>(qMax(1.0, interval));
}

// ============================================================================
// PlaybackWorker 实现
// ============================================================================

PlaybackWorker::PlaybackWorker(VideoDecoder *decoder, FrameConverter *converter)
    : QObject(nullptr),
      decoder_(decoder),
      converter_(converter),
      decode_timer_(new QTimer(this)),
      should_decode_(false),
      playback_speed_(1.0),
      last_decode_time_(0) {

    decode_timer_->setInterval(kDecodeInterval);
    decode_timer_->setSingleShot(false);
    
    connect(decode_timer_, &QTimer::timeout,
            this, &PlaybackWorker::ProcessFrame);
    
    qDebug() << "PlaybackWorker 初始化完成";
}

PlaybackWorker::~PlaybackWorker() {
    StopDecoding();
    qDebug() << "PlaybackWorker 销毁完成";
}

void PlaybackWorker::StartDecoding() {
    QMutexLocker locker(&worker_mutex_);
    should_decode_ = true;
    decode_timer_->start();
    qDebug() << "开始解码";
}

void PlaybackWorker::StopDecoding() {
    QMutexLocker locker(&worker_mutex_);
    should_decode_ = false;
    decode_timer_->stop();
    qDebug() << "停止解码";
}

void PlaybackWorker::SeekTo(qint64 position_ms) {
    QMutexLocker locker(&worker_mutex_);
    
    if (decoder_->Seek(position_ms)) {
        qDebug() << "工作线程跳转成功:" << position_ms;
        emit PositionUpdated(position_ms);
    } else {
        qWarning() << "工作线程跳转失败:" << position_ms;
        emit ErrorOccurred("跳转失败");
    }
}

void PlaybackWorker::SetSpeed(qreal speed) {
    QMutexLocker locker(&worker_mutex_);
    playback_speed_ = speed;
    
    // 根据速度调整解码间隔
    int new_interval = static_cast<int>(kDecodeInterval / speed);
    decode_timer_->setInterval(qMax(1, new_interval));
    
    qDebug() << "工作线程播放速度设置为:" << speed << ", 解码间隔:" << new_interval;
}

void PlaybackWorker::ProcessFrame() {
    QMutexLocker locker(&worker_mutex_);
    
    if (!should_decode_ || !decoder_ || !converter_) {
        return;
    }
    
    // 解码下一帧
    AVFrame *frame = decoder_->DecodeNextFrame();
    if (!frame) {
        // 无法获取帧，可能到达文件末尾
        if (decoder_->GetState() == VideoDecoder::kEof) {
            emit PlaybackFinished();
        }
        return;
    }
    
    // 转换帧格式
    QImage image = converter_->ConvertToQImage(frame);
    if (image.isNull()) {
        qWarning() << "帧转换失败";
        return;
    }
    
    // 发送帧到主线程
    emit FrameReady(image);
    emit PositionUpdated(decoder_->GetPosition());
}