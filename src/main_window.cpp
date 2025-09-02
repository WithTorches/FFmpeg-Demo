/***************************************************************
 * 主窗口实现文件
 * 基于 FFmpeg 的视频播放器主界面容器
 * 遵循 Google C++ 编程规范
 ***************************************************************/

#include "main_window.h"
#include "video_graphics_view.h"
#include "video_player.h"

#include <QApplication>
#include <QKeySequence>
#include <QtMath>
#include <QDebug>

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent),
      video_graphics_view_(nullptr),
      central_widget_(nullptr),
      main_layout_(nullptr),
      toolbar_widget_(nullptr),
      toolbar_layout_(nullptr),
      play_button_(nullptr),
      pause_button_(nullptr),
      stop_button_(nullptr),
      seek_slider_(nullptr),
      time_label_(nullptr),
      speed_combo_box_(nullptr),
      speed_reset_button_(nullptr),
      speed_label_(nullptr),
      file_menu_(nullptr),
      view_menu_(nullptr),
      open_file_action_(nullptr),
      exit_action_(nullptr),
      fit_window_action_(nullptr),
      reset_zoom_action_(nullptr),
      status_label_(nullptr),
      video_info_label_(nullptr),
      scale_label_(nullptr),
      loading_progress_(nullptr),
      video_player_(std::make_unique<VideoPlayer>(this)),
      is_seeking_(false),
      total_duration_(0),
      update_timer_(new QTimer(this)) {

    // 设置窗口属性
    setWindowTitle("QtFFmpegPlayer 视频播放器");
    setMinimumSize(800, 600);
    resize(1200, 800);

    // 创建UI组件
    CreateMenuBar();
    CreateCentralWidget();
    CreateToolBar();  
    CreateStatusBar();
    SetupLayout();
    
    // 连接信号和槽
    ConnectSignals();
    
    // 初始状态设置
    SetControlsEnabled(false);
    UpdatePlayButtonState(false);
    
    // 设置更新定时器
    update_timer_->setInterval(100);  // 10 FPS 更新频率
    connect(update_timer_, &QTimer::timeout,
            this, &MainWindow::OnUpdateTimer);
    update_timer_->start();
    
    // 设置视频播放器的显示组件
    video_player_->SetDisplayWidget(video_graphics_view_);
    
    qDebug() << "MainWindow 初始化完成";
}

MainWindow::~MainWindow() = default;

void MainWindow::CreateMenuBar() {
    // 创建文件菜单
    file_menu_ = menuBar()->addMenu("文件(&F)");
    
    // 创建打开文件动作
    open_file_action_ = new QAction("打开文件(&O)...", this);
    open_file_action_->setShortcut(QKeySequence::Open);
    open_file_action_->setStatusTip("打开视频文件");
    file_menu_->addAction(open_file_action_);
    
    file_menu_->addSeparator();
    
    // 创建退出动作
    exit_action_ = new QAction("退出(&X)", this);
    exit_action_->setShortcut(QKeySequence::Quit);
    exit_action_->setStatusTip("退出应用程序");
    file_menu_->addAction(exit_action_);
    
    // 创建视图菜单
    view_menu_ = menuBar()->addMenu("视图(&V)");
    
    // 适应窗口动作
    fit_window_action_ = new QAction("适应窗口(&F)", this);
    fit_window_action_->setShortcut(QKeySequence("Ctrl+0"));
    fit_window_action_->setStatusTip("视频适应窗口大小");
    view_menu_->addAction(fit_window_action_);
    
    // 重置缩放动作
    reset_zoom_action_ = new QAction("实际尺寸(&A)", this);
    reset_zoom_action_->setShortcut(QKeySequence("Ctrl+1"));
    reset_zoom_action_->setStatusTip("重置视频为实际尺寸");
    view_menu_->addAction(reset_zoom_action_);
}

void MainWindow::CreateCentralWidget() {
    central_widget_ = new QWidget(this);
    setCentralWidget(central_widget_);
    
    // 创建视频显示组件
    video_graphics_view_ = new VideoGraphicsView(this);
}

void MainWindow::CreateToolBar() {
    toolbar_widget_ = new QWidget(this);
    toolbar_layout_ = new QHBoxLayout(toolbar_widget_);
    toolbar_layout_->setContentsMargins(10, 5, 10, 5);
    
    // 创建播放控制按钮
    play_button_ = new QPushButton("播放", this);
    play_button_->setMinimumSize(80, 30);
    play_button_->setToolTip("播放视频 (空格键)");
    
    pause_button_ = new QPushButton("暂停", this);
    pause_button_->setMinimumSize(80, 30);
    pause_button_->setToolTip("暂停播放 (空格键)");
    pause_button_->setEnabled(false);
    
    stop_button_ = new QPushButton("停止", this);
    stop_button_->setMinimumSize(80, 30);
    stop_button_->setToolTip("停止播放");
    stop_button_->setEnabled(false);
    
    // 创建进度条
    seek_slider_ = new QSlider(Qt::Horizontal, this);
    seek_slider_->setMinimum(0);
    seek_slider_->setMaximum(100);
    seek_slider_->setValue(0);
    seek_slider_->setEnabled(false);
    seek_slider_->setToolTip("拖拽调整播放进度");
    
    // 创建时间标签
    time_label_ = new QLabel("00:00 / 00:00", this);
    time_label_->setMinimumWidth(120);
    time_label_->setAlignment(Qt::AlignCenter);
    time_label_->setStyleSheet("QLabel { font-family: monospace; }");
    
    // 创建倍速控制组件
    speed_label_ = new QLabel("倍速:", this);
    speed_label_->setMinimumWidth(40);
    
    speed_combo_box_ = new QComboBox(this);
    speed_combo_box_->setMinimumWidth(80);
    speed_combo_box_->setToolTip("选择播放倍速");
    // 添加常用倍速选项
    speed_combo_box_->addItem("0.25x", 0.25);
    speed_combo_box_->addItem("0.5x", 0.5);
    speed_combo_box_->addItem("0.75x", 0.75);
    speed_combo_box_->addItem("1.0x", 1.0);    // 默认倍速
    speed_combo_box_->addItem("1.25x", 1.25);
    speed_combo_box_->addItem("1.5x", 1.5);
    speed_combo_box_->addItem("2.0x", 2.0);
    speed_combo_box_->addItem("3.0x", 3.0);
    speed_combo_box_->addItem("4.0x", 4.0);
    speed_combo_box_->setCurrentIndex(3);  // 默认选择1.0x
    speed_combo_box_->setEnabled(false);
    
    speed_reset_button_ = new QPushButton("重置", this);
    speed_reset_button_->setMinimumSize(60, 30);
    speed_reset_button_->setToolTip("重置播放倍速为1.0x");
    speed_reset_button_->setEnabled(false);
    
    // 添加到布局
    toolbar_layout_->addWidget(play_button_);
    toolbar_layout_->addWidget(pause_button_);
    toolbar_layout_->addWidget(stop_button_);
    toolbar_layout_->addSpacing(20);
    toolbar_layout_->addWidget(seek_slider_, 1);
    toolbar_layout_->addSpacing(10);
    toolbar_layout_->addWidget(time_label_);
    toolbar_layout_->addSpacing(20);
    toolbar_layout_->addWidget(speed_label_);
    toolbar_layout_->addWidget(speed_combo_box_);
    toolbar_layout_->addWidget(speed_reset_button_);
}

void MainWindow::CreateStatusBar() {
    // 创建状态标签
    status_label_ = new QLabel("就绪", this);
    statusBar()->addWidget(status_label_, 1);
    
    // 创建视频信息标签
    video_info_label_ = new QLabel("", this);
    video_info_label_->setMinimumWidth(200);
    statusBar()->addWidget(video_info_label_);
    
    // 创建缩放比例标签
    scale_label_ = new QLabel("", this);
    scale_label_->setMinimumWidth(80);
    statusBar()->addWidget(scale_label_);
    
    // 创建加载进度条
    loading_progress_ = new QProgressBar(this);
    loading_progress_->setMaximumWidth(200);
    loading_progress_->setVisible(false);
    statusBar()->addPermanentWidget(loading_progress_);
}

void MainWindow::SetupLayout() {
    main_layout_ = new QVBoxLayout(central_widget_);
    main_layout_->setContentsMargins(0, 0, 0, 0);
    main_layout_->setSpacing(0);
    
    // 添加视频显示区域
    main_layout_->addWidget(video_graphics_view_, 1);
    
    // 添加工具栏
    main_layout_->addWidget(toolbar_widget_);
}

void MainWindow::ConnectSignals() {
    // 菜单动作连接
    connect(open_file_action_, &QAction::triggered,
            this, &MainWindow::OnOpenFileTriggered);
    connect(exit_action_, &QAction::triggered,
            this, &MainWindow::OnExitTriggered);
    connect(fit_window_action_, &QAction::triggered,
            video_graphics_view_, &VideoGraphicsView::FitToWindow);
    connect(reset_zoom_action_, &QAction::triggered,
            video_graphics_view_, &VideoGraphicsView::ResetZoom);
    
    // 播放控制按钮连接
    connect(play_button_, &QPushButton::clicked,
            this, &MainWindow::OnPlayButtonClicked);
    connect(pause_button_, &QPushButton::clicked,
            this, &MainWindow::OnPauseButtonClicked);
    connect(stop_button_, &QPushButton::clicked,
            this, &MainWindow::OnStopButtonClicked);
    
    // 进度条连接
    connect(seek_slider_, &QSlider::valueChanged,
            this, &MainWindow::OnSeekSliderValueChanged);
    connect(seek_slider_, &QSlider::sliderPressed,
            this, &MainWindow::OnSeekSliderPressed);
    connect(seek_slider_, &QSlider::sliderReleased,
            this, &MainWindow::OnSeekSliderReleased);
    
    // 倍速控制连接
    connect(speed_combo_box_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::OnSpeedComboBoxChanged);
    connect(speed_reset_button_, &QPushButton::clicked,
            this, &MainWindow::OnSpeedResetButtonClicked);
    
    // 播放器信号连接
    // VideoPlayer信号连接 - 使用排队连接避免死锁
    connect(video_player_.get(), &VideoPlayer::StateChanged,
            this, &MainWindow::OnPlayerStateChanged, Qt::QueuedConnection);
    connect(video_player_.get(), &VideoPlayer::PositionChanged,
            this, &MainWindow::OnPlayerPositionChanged, Qt::QueuedConnection);
    connect(video_player_.get(), &VideoPlayer::DurationChanged,
            this, &MainWindow::OnPlayerDurationChanged, Qt::QueuedConnection);
    connect(video_player_.get(), &VideoPlayer::MediaFailed,
            this, &MainWindow::OnPlayerError, Qt::QueuedConnection);
    connect(video_player_.get(), &VideoPlayer::SpeedChanged,
            this, &MainWindow::OnPlayerSpeedChanged, Qt::QueuedConnection);
    connect(video_player_.get(), &VideoPlayer::HardwareAccelChanged,
            this, &MainWindow::OnPlayerHardwareAccelChanged, Qt::QueuedConnection);
    connect(video_player_.get(), &VideoPlayer::MediaLoaded,
            this, &MainWindow::OnMediaLoaded, Qt::QueuedConnection);
    connect(video_player_.get(), &VideoPlayer::EndOfMedia,
            this, &MainWindow::OnEndOfMedia, Qt::QueuedConnection);
    
    // 视频显示信号连接
    connect(video_graphics_view_, &VideoGraphicsView::ScaleChanged,
            this, &MainWindow::OnVideoScaleChanged);
    connect(video_graphics_view_, &VideoGraphicsView::MouseClicked,
            this, &MainWindow::OnVideoMouseClicked);
}

// 播放控制槽函数
void MainWindow::OnPlayButtonClicked() {
    video_player_->Play();
    status_label_->setText("播放中...");
}

void MainWindow::OnPauseButtonClicked() {
    video_player_->Pause();
    status_label_->setText("已暂停");
}

void MainWindow::OnStopButtonClicked() {
    video_player_->Stop();
    status_label_->setText("已停止");
    seek_slider_->setValue(0);
    time_label_->setText("00:00 / " + FormatTime(total_duration_));
}

void MainWindow::OnSeekSliderValueChanged(int value) {
    if (is_seeking_ && total_duration_ > 0) {
        const qint64 position = (static_cast<qint64>(value) * total_duration_) / 100;
        video_player_->Seek(position);
    }
}

void MainWindow::OnSeekSliderPressed() {
    is_seeking_ = true;
}

void MainWindow::OnSeekSliderReleased() {
    is_seeking_ = false;
}

void MainWindow::OnSpeedComboBoxChanged(int index) {
    if (index < 0 || index >= speed_combo_box_->count()) {
        return;
    }
    
    const qreal speed = speed_combo_box_->itemData(index).toDouble();
    video_player_->SetSpeed(speed);
    
    status_label_->setText(QString("播放倍速设置为 %1").arg(FormatSpeed(speed)));
}

void MainWindow::OnSpeedResetButtonClicked() {
    // 重置为1.0x倍速
    speed_combo_box_->setCurrentIndex(3);  // 1.0x在索引3
    video_player_->SetSpeed(1.0);
    status_label_->setText("播放倍速已重置为正常速度");
}

// 文件操作槽函数
void MainWindow::OnOpenFileTriggered() {
    const QString file_path = QFileDialog::getOpenFileName(
        this,
        "选择视频文件",
        QString(),
        "视频文件 (*.mp4 *.avi *.mkv *.mov *.wmv *.flv *.webm *.m4v);;所有文件 (*.*)"
    );
    
    if (!file_path.isEmpty()) {
        current_file_path_ = file_path;
        status_label_->setText("正在加载: " + QFileInfo(file_path).fileName());
        loading_progress_->setVisible(true);
        loading_progress_->setRange(0, 0);  // 不确定进度
        
        // 重置UI状态
        SetControlsEnabled(false);
        seek_slider_->setValue(0);
        time_label_->setText("00:00 / 00:00");
        video_info_label_->setText("");
        scale_label_->setText("");
        
        // 重置倍速为1.0x
        speed_combo_box_->setCurrentIndex(3);
        video_player_->SetSpeed(1.0);
        
        // 加载文件
        video_player_->LoadFile(file_path);
    }
}

void MainWindow::OnExitTriggered() {
    QApplication::quit();
}

// 播放器状态槽函数
void MainWindow::OnPlayerStateChanged(int state) {
    const auto player_state = static_cast<VideoPlayer::PlaybackState>(state);
    
    switch (player_state) {
        case VideoPlayer::kPlayingState:
            UpdatePlayButtonState(true);
            status_label_->setText("播放中");
            break;
        case VideoPlayer::kPausedState:
            UpdatePlayButtonState(false);
            status_label_->setText("已暂停");
            break;
        case VideoPlayer::kStoppedState:
            UpdatePlayButtonState(false);
            status_label_->setText("已停止");
            break;
        case VideoPlayer::kLoadingState:
            status_label_->setText("加载中...");
            break;
        case VideoPlayer::kErrorState:
            UpdatePlayButtonState(false);
            status_label_->setText("错误状态");
            break;
    }
}

void MainWindow::OnPlayerPositionChanged(qint64 position) {
    if (!is_seeking_) {
        UpdateSeekSlider(position, total_duration_);
    }
}

void MainWindow::OnPlayerDurationChanged(qint64 duration) {
    total_duration_ = duration;
    time_label_->setText("00:00 / " + FormatTime(duration));
    
    // 启用进度条
    if (duration > 0) {
        seek_slider_->setEnabled(video_player_->IsSeekable());
    }
    
    // 更新视频信息
    UpdateVideoInfo();
}

void MainWindow::OnPlayerSpeedChanged(qreal speed) {
    UpdateSpeedDisplay(speed);
    qDebug() << "播放速度已更改为:" << speed;
}

void MainWindow::OnPlayerHardwareAccelChanged(bool enabled) {
    const QString mode = enabled ? "硬件加速" : "软件解码";
    qDebug() << "解码模式切换为:" << mode;
}

void MainWindow::OnPlayerError(const QString &error_message) {
    ShowErrorMessage("播放错误", error_message);
    status_label_->setText("错误: " + error_message);
    loading_progress_->setVisible(false);
    SetControlsEnabled(false);
}

void MainWindow::OnMediaLoaded() {
    status_label_->setText("媒体加载完成");
    SetControlsEnabled(true);
    loading_progress_->setVisible(false);
    UpdateVideoInfo();
}

void MainWindow::OnEndOfMedia() {
    status_label_->setText("播放结束");
    UpdatePlayButtonState(false);
}

// 视频显示相关槽函数
void MainWindow::OnVideoScaleChanged(qreal scale) {
    scale_label_->setText(QString("缩放: %1%").arg(qRound(scale * 100)));
}

void MainWindow::OnVideoMouseClicked() {
    // 鼠标点击切换播放/暂停
    if (video_player_->GetState() == VideoPlayer::kPlayingState) {
        OnPauseButtonClicked();
    } else if (video_player_->GetState() == VideoPlayer::kPausedState || 
               video_player_->GetState() == VideoPlayer::kStoppedState) {
        OnPlayButtonClicked();
    }
}

void MainWindow::OnUpdateTimer() {
    // 定期更新UI状态（如果需要）
    // 目前由信号驱动，暂时无需额外更新
}

// 工具函数
void MainWindow::UpdatePlayButtonState(bool is_playing) {
    play_button_->setEnabled(!is_playing);
    pause_button_->setEnabled(is_playing);
    stop_button_->setEnabled(is_playing || 
        video_player_->GetState() == VideoPlayer::kPausedState);
}

void MainWindow::UpdateSeekSlider(qint64 position, qint64 duration) {
    if (duration > 0 && !is_seeking_) {
        const int slider_value = static_cast<int>((position * 100) / duration);
        seek_slider_->setValue(slider_value);
    }
    
    // 更新时间标签
    time_label_->setText(FormatTime(position) + " / " + FormatTime(duration));
}

void MainWindow::UpdateSpeedDisplay(qreal speed) {
    // 在组合框中查找对应的倍速值
    for (int i = 0; i < speed_combo_box_->count(); ++i) {
        const qreal item_speed = speed_combo_box_->itemData(i).toDouble();
        if (qAbs(item_speed - speed) < 0.001) {  // 浮点数比较
            speed_combo_box_->setCurrentIndex(i);
            break;
        }
    }
}

void MainWindow::UpdateVideoInfo() {
    if (video_player_->GetCurrentFile().isEmpty()) {
        video_info_label_->setText("");
        return;
    }
    
    QString info = QString("%1x%2")
        .arg(video_player_->GetVideoWidth())
        .arg(video_player_->GetVideoHeight());
    
    if (!video_player_->GetCodecName().isEmpty()) {
        info += QString(" | %1").arg(video_player_->GetCodecName());
    }
    
    double fps = video_player_->GetFrameRate();
    if (fps > 0) {
        info += QString(" | %1 FPS").arg(fps, 0, 'f', 2);
    }
    
    video_info_label_->setText(info);
}

QString MainWindow::FormatTime(qint64 milliseconds) const {
    const QTime time = QTime::fromMSecsSinceStartOfDay(
        static_cast<int>(milliseconds % (24 * 60 * 60 * 1000)));
    
    if (milliseconds >= 60 * 60 * 1000) {  // 超过1小时
        return time.toString("hh:mm:ss");
    } else {
        return time.toString("mm:ss");
    }
}

QString MainWindow::FormatSpeed(qreal speed) const {
    if (speed == 1.0) {
        return "正常";
    } else {
        return QString("%1x").arg(speed, 0, 'f', 2);
    }
}

void MainWindow::ShowErrorMessage(const QString &title, const QString &message) {
    QMessageBox::warning(this, title, message);
}

void MainWindow::SetControlsEnabled(bool enabled) {
    play_button_->setEnabled(enabled);
    
    // 停止和暂停按钮根据播放状态决定
    if (!enabled) {
        pause_button_->setEnabled(false);
        stop_button_->setEnabled(false);
        seek_slider_->setEnabled(false);
    }
    
    // 倍速控制
    speed_combo_box_->setEnabled(enabled);
    speed_reset_button_->setEnabled(enabled);
    
    // 视图菜单动作
    fit_window_action_->setEnabled(enabled);
    reset_zoom_action_->setEnabled(enabled);
}
