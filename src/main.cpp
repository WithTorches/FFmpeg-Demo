/***************************************************************
 * QtFFmpegPlayer 视频播放器主程序
 * 基于 FFmpeg 的视频播放器应用程序入口
 * 遵循 Google C++ 编程规范
 ***************************************************************/

#include <QApplication>
#include <QStyleFactory>
#include <QDir>
#include <QLibraryInfo>
#include <QDebug>

#include "main_window.h"

int main(int argc, char *argv[]) {
    QApplication app(argc, argv);

    // 设置应用程序基本信息
    QApplication::setApplicationName("QtFFmpegPlayer");
    QApplication::setApplicationVersion("2.0");
    QApplication::setOrganizationName("Demo Organization");
    QApplication::setApplicationDisplayName("QtFFmpegPlayer 视频播放器");

    // 设置应用程序样式
    QApplication::setStyle(QStyleFactory::create("Fusion"));

    // 输出版本信息
    qDebug() << "Qt版本:" << QLibraryInfo::version().toString();
    qDebug() << "QtFFmpegPlayer 启动成功";

    // 创建并显示主窗口
    MainWindow window;
    window.show();

    return app.exec();
}