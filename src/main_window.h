/***************************************************************
 * 主窗口头文件
 * 基于 FFmpeg 的视频播放器主界面容器
 * 遵循 Google C++ 编程规范
 ***************************************************************/

#ifndef MAIN_WINDOW_H
#define MAIN_WINDOW_H

#include <QMainWindow>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QPushButton>
#include <QSlider>
#include <QLabel>
#include <QMenuBar>
#include <QMenu>
#include <QAction>
#include <QStatusBar>
#include <QProgressBar>
#include <QTimer>
#include <QFileDialog>
#include <QMessageBox>
#include <QTime>
#include <QComboBox>
#include <memory>

#pragma execution_character_set("utf-8")

// 前向声明
class VideoGraphicsView;
class VideoPlayer;

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

private slots:
    // 播放控制槽函数
    void OnPlayButtonClicked();
    void OnPauseButtonClicked(); 
    void OnStopButtonClicked();
    void OnSeekSliderValueChanged(int value);
    void OnSeekSliderPressed();
    void OnSeekSliderReleased();
    
    // 倍速播放槽函数
    void OnSpeedComboBoxChanged(int index);
    void OnSpeedResetButtonClicked();

    // 文件操作槽函数
    void OnOpenFileTriggered();
    void OnExitTriggered();

    // 播放器状态槽函数
    void OnPlayerStateChanged(int state);
    void OnPlayerPositionChanged(qint64 position);
    void OnPlayerDurationChanged(qint64 duration);
    void OnPlayerSpeedChanged(qreal speed);
    void OnPlayerHardwareAccelChanged(bool enabled);
    void OnPlayerError(const QString &error_message);
    void OnMediaLoaded();
    void OnEndOfMedia();

    // 视频显示相关槽函数
    void OnVideoScaleChanged(qreal scale);
    void OnVideoMouseClicked();

    // 定时器槽函数
    void OnUpdateTimer();

private:
    // UI创建函数
    void CreateMenuBar();
    void CreateToolBar();
    void CreateStatusBar();
    void CreateCentralWidget();
    void SetupLayout();
    void ConnectSignals();

    // 工具函数
    void UpdatePlayButtonState(bool is_playing);
    void UpdateSeekSlider(qint64 position, qint64 duration);
    void UpdateSpeedDisplay(qreal speed);
    void UpdateVideoInfo();
    QString FormatTime(qint64 milliseconds) const;
    QString FormatSpeed(qreal speed) const;
    void ShowErrorMessage(const QString &title, const QString &message);
    void SetControlsEnabled(bool enabled);

    // UI组件
    VideoGraphicsView *video_graphics_view_;    // 视频显示组件
    QWidget *central_widget_;                   // 中央部件
    QVBoxLayout *main_layout_;                  // 主布局

    // 工具栏组件
    QWidget *toolbar_widget_;                   // 工具栏容器
    QHBoxLayout *toolbar_layout_;               // 工具栏布局
    QPushButton *play_button_;                  // 播放按钮
    QPushButton *pause_button_;                 // 暂停按钮
    QPushButton *stop_button_;                  // 停止按钮
    QSlider *seek_slider_;                      // 进度条
    QLabel *time_label_;                        // 时间标签
    QComboBox *speed_combo_box_;                // 倍速选择框
    QPushButton *speed_reset_button_;           // 重置倍速按钮
    QLabel *speed_label_;                       // 倍速标签

    // 菜单和动作
    QMenu *file_menu_;                          // 文件菜单
    QMenu *view_menu_;                          // 视图菜单
    QAction *open_file_action_;                 // 打开文件动作
    QAction *exit_action_;                      // 退出动作
    QAction *fit_window_action_;                // 适应窗口动作
    QAction *reset_zoom_action_;                // 重置缩放动作

    // 状态栏组件
    QLabel *status_label_;                      // 状态标签
    QLabel *video_info_label_;                  // 视频信息标签
    QLabel *scale_label_;                       // 缩放比例标签
    QProgressBar *loading_progress_;            // 加载进度条

    // 核心组件
    std::unique_ptr<VideoPlayer> video_player_; // 视频播放器

    // 状态变量
    bool is_seeking_;                           // 是否正在拖拽进度条
    qint64 total_duration_;                     // 总时长
    QString current_file_path_;                 // 当前文件路径

    // 定时器
    QTimer *update_timer_;                      // 界面更新定时器

    Q_DISABLE_COPY(MainWindow)
};

#endif  // MAIN_WINDOW_H

