#include "main_window.hpp"

#include "theme.hpp"

#include <QApplication>
#include <QCoreApplication>
#include <QPixmap>
#include <QStringList>
#include <QTimer>

#include <cstdlib>

#ifndef REVOCOIN_VERSION
#define REVOCOIN_VERSION "0.7.4"
#endif

namespace {

QString argument_value(const QStringList& arguments, const QString& name, bool* present = nullptr) {
    if (present != nullptr) *present = false;
    const auto index = arguments.indexOf(name);
    if (index < 0) return {};
    if (present != nullptr) *present = true;
    return index + 1 < arguments.size() ? arguments[index + 1] : QString();
}

} // namespace

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("RevoCoin"));
    QCoreApplication::setOrganizationName(QStringLiteral("RevoCoin"));
    QCoreApplication::setApplicationVersion(QStringLiteral(REVOCOIN_VERSION));
    QApplication::setWindowIcon(theme::app_icon());

    const auto arguments = QCoreApplication::arguments();
    const auto demo = arguments.contains(QStringLiteral("--demo"));
    const auto data_dir = argument_value(arguments, QStringLiteral("--data-dir"));

    MainWindow window(demo, data_dir);

    // Screenshot runs are non-interactive: render the window without placing a
    // clickable native window on the user's desktop.
    bool screenshot_requested = false;
    const auto screenshot = argument_value(arguments, QStringLiteral("--screenshot"), &screenshot_requested);
    if (screenshot_requested && !screenshot.isEmpty()) window.setAttribute(Qt::WA_DontShowOnScreen, true);
    window.show();

    const auto page_text = argument_value(arguments, QStringLiteral("--page"));
    if (!page_text.isEmpty()) {
        bool ok = false;
        const auto page = page_text.toInt(&ok);
        if (ok) window.show_page(page);
    }

    if (screenshot_requested && !screenshot.isEmpty()) {
        int delay = 1800;
        const auto delay_text = argument_value(arguments, QStringLiteral("--screenshot-delay"));
        if (!delay_text.isEmpty()) {
            bool ok = false;
            const auto value = delay_text.toInt(&ok);
            if (ok && value >= 0) delay = value;
        }
        QTimer::singleShot(delay, &app, [&window, screenshot] {
            const auto pixmap = window.grab();
            if (pixmap.save(screenshot)) {
                std::exit(0);
            }
            std::exit(1);
        });
    }

    return app.exec();
}
