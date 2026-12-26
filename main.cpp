#include "window.h"
#include <QDBusConnection>
#include <QDBusMessage>
#include <unistd.h>

// Share the history writer within the login session. Only expose window activation.
class Launcher : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.xmnos.PulseMonitor")
  public:
    Window *window = nullptr;
  public slots:
    Q_SCRIPTABLE void Activate() {
        if (window)
            window->showWindow();
    }
};

int main(int argc, char **argv) {
    if (geteuid() == 0) {
        fprintf(stderr, "请以普通桌面用户运行 Nyamonitor。\n");
        return 1;
    }
    QApplication app(argc, argv);
    app.setOrganizationName("xmnOS");
    app.setApplicationName("xmn-monitor");
    app.setApplicationDisplayName("Nyamonitor 任务管理器");
    app.setDesktopFileName("xmn-monitor");
    app.setWindowIcon(QIcon(":/xmn-monitor.png"));
    app.setStyle("Fusion");
    QTranslator translator;
    if (translator.load("qtbase_zh_CN", QLibraryInfo::path(QLibraryInfo::TranslationsPath)))
        app.installTranslator(&translator);
    QFont font({"Noto Sans", "Noto Sans CJK SC", "sans-serif"});
    font.setPixelSize(13);
    app.setFont(font);
    const QString name = "org.xmnos.PulseMonitor";
    auto bus = QDBusConnection::sessionBus();
    Launcher launcher;
    if (bus.isConnected()) {
        bus.registerObject("/Monitor", &launcher, QDBusConnection::ExportScriptableSlots);
        if (!bus.registerService(name)) {
            auto response = bus.call(QDBusMessage::createMethodCall(name, "/Monitor", name, "Activate"),
                                     QDBus::Block, 2500);
            if (response.type() == QDBusMessage::ReplyMessage)
                return 0;
        }
    }
    Window w;
    launcher.window = &w;
    w.show();
    return app.exec();
}

#include "main.moc"
