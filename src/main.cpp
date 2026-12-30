#include "window.h"
using namespace minevision;
int runGui(Window &w, QString dir, int n);
int main(int argc, char **argv) {
    auto format = QVTKOpenGLNativeWidget::defaultFormat();
    format.setSamples(0);
    QSurfaceFormat::setDefaultFormat(format);
    QApplication app(argc, argv);
    auto args = app.arguments();
    bool test = args.size() >= 3 && args[1] == "--verify";
    QCoreApplication::setOrganizationName("MineVision");
    QCoreApplication::setApplicationName(test ? "StudioTests" : "Studio");
    QCoreApplication::setApplicationVersion("2.0.0");
    QTranslator translator;
    if (translator.load(root() + "/resources/qtbase_zh_CN.qm"))
        app.installTranslator(&translator);
    app.setStyle("Fusion");
    QFont font("Microsoft YaHei UI");
    font.setPixelSize(14);
    app.setFont(font);
    Window w(test);
    w.console->pool.setMaxThreadCount(w.settings.value("workers", 2).toInt());
    if (test) {
        w.resize(1600, 900);
        w.show();
        QTimer::singleShot(400, &w, [&] {
            auto result = runGui(w, args[2], args.value(3).toInt());
            w.close();
            app.exit(result);
        });
    } else {
        w.showMaximized();
        if (args.size() > 1 && args[1].endsWith(".mvsproj"))
            QTimer::singleShot(50, &w, [&] { w.open(args[1]); });
    }
    return app.exec();
}
