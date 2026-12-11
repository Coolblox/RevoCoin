#include "main_window.hpp"
#include <QApplication>
#include <QCoreApplication>

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    QCoreApplication::setApplicationName("RevoCoin");
    QCoreApplication::setOrganizationName("RevoCoin");
    MainWindow window;
    window.show();
    return app.exec();
}
