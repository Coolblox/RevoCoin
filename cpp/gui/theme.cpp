#include "theme.hpp"

#include <QFont>
#include <QLinearGradient>
#include <QPainter>
#include <QPixmap>

namespace theme {

QString style_sheet() {
    return QStringLiteral(R"QSS(
QMainWindow, QDialog {
    background: #0a0f18;
}
QWidget {
    color: #e7eefc;
    font-family: "Segoe UI", "Inter", sans-serif;
    font-size: 14px;
}
QWidget#root {
    background: #0a0f18;
}
QFrame#sidebar {
    background: #0c1220;
    border-right: 1px solid #1b2638;
}
QFrame#topbar {
    background: #0c1220;
    border-bottom: 1px solid #1b2638;
}
QLabel#brandName {
    color: #f4f8ff;
    font-size: 20px;
    font-weight: bold;
}
QLabel#brandSub {
    color: #7f90ad;
    font-size: 10px;
    font-weight: bold;
}
QLabel#pageTitle {
    color: #f4f8ff;
    font-size: 26px;
    font-weight: bold;
}
QLabel#pageSubtitle {
    color: #8fa0bd;
    font-size: 13px;
}
QLabel#cardTitle {
    color: #aebed8;
    font-size: 12px;
    font-weight: bold;
}
QLabel#kicker {
    color: #f7931a;
    font-size: 11px;
    font-weight: bold;
}
QLabel#muted {
    color: #8fa0bd;
}
QLabel#fine {
    color: #71829e;
    font-size: 11px;
}
QLabel#amount {
    color: #f8fbff;
    font-size: 36px;
    font-weight: bold;
}
QLabel#statValue {
    color: #f8fbff;
    font-size: 22px;
    font-weight: bold;
}
QLabel#fiat {
    color: #ffb347;
    font-size: 16px;
    font-weight: bold;
}
QLabel#mono {
    color: #c8d7ef;
    font-family: "Cascadia Mono", "Consolas", monospace;
    font-size: 12px;
}
QLabel#badge {
    background: #17243a;
    border: 1px solid #2a3d5c;
    border-radius: 10px;
    color: #c6d7f2;
    font-size: 11px;
    font-weight: bold;
    padding: 4px 10px;
}
QLabel#badgeAccent {
    background: #2a1d0b;
    border: 1px solid #684514;
    border-radius: 10px;
    color: #ffb347;
    font-size: 11px;
    font-weight: bold;
    padding: 4px 10px;
}
QLabel#pillGood {
    background: #0f2a21;
    border: 1px solid #1f5a43;
    border-radius: 9px;
    color: #5fe0ad;
    font-size: 11px;
    font-weight: bold;
    padding: 3px 9px;
}
QLabel#pillWarn {
    background: #2a1d0b;
    border: 1px solid #684514;
    border-radius: 9px;
    color: #ffb347;
    font-size: 11px;
    font-weight: bold;
    padding: 3px 9px;
}
QLabel#pillBad {
    background: #2c1418;
    border: 1px solid #6b2b33;
    border-radius: 9px;
    color: #ff8b8b;
    font-size: 11px;
    font-weight: bold;
    padding: 3px 9px;
}
QFrame#card {
    background: #101828;
    border: 1px solid #1e2b3f;
    border-radius: 14px;
}
QFrame#hero {
    background: qlineargradient(x1:0, y1:0, x2:1, y2:1,
                                stop:0 #1d1609, stop:0.48 #121a29, stop:1 #0e1522);
    border: 1px solid #3b301c;
    border-radius: 16px;
}
QFrame#stat {
    background: #0e1624;
    border: 1px solid #1d2a3e;
    border-radius: 12px;
}
QFrame#notice {
    background: #221a0c;
    border: 1px solid #5b4315;
    border-radius: 10px;
}
QFrame#success {
    background: #0e241c;
    border: 1px solid #1e5a43;
    border-radius: 10px;
}
QFrame#error {
    background: #271318;
    border: 1px solid #5c2831;
    border-radius: 10px;
}
QFrame#divider {
    background: #1e2b3f;
    max-width: 1px;
    min-width: 1px;
}
QPushButton {
    background: #162033;
    border: 1px solid #283952;
    border-radius: 9px;
    color: #dce8fb;
    font-weight: bold;
    padding: 9px 15px;
}
QPushButton:hover {
    background: #1c2941;
    border-color: #3a506f;
}
QPushButton:pressed {
    background: #121b2b;
}
QPushButton:disabled {
    background: #101722;
    border-color: #1b2638;
    color: #5c6c85;
}
QPushButton#primary {
    background: #f7931a;
    border: 1px solid #f7931a;
    color: #1b1205;
}
QPushButton#primary:hover {
    background: #ffb347;
    border-color: #ffb347;
}
QPushButton#primary:disabled {
    background: #4a3a20;
    border-color: #4a3a20;
    color: #99866a;
}
QPushButton#ghost {
    background: transparent;
    border: 1px solid #2a3b55;
    color: #c9d8f0;
}
QPushButton#ghost:hover {
    background: #162033;
    border-color: #f7931a;
    color: #ffb347;
}
QPushButton#danger {
    background: #2a1519;
    border: 1px solid #5e2831;
    color: #ff9d9d;
}
QPushButton#danger:hover {
    background: #3a1c22;
}
QPushButton#link {
    background: transparent;
    border: none;
    color: #f7931a;
    font-weight: bold;
    padding: 2px 0;
    text-align: left;
}
QPushButton#link:hover {
    color: #ffb347;
}
QPushButton#nav {
    background: transparent;
    border: 1px solid transparent;
    border-radius: 10px;
    color: #93a5c2;
    font-size: 14px;
    font-weight: bold;
    padding: 11px 14px;
    text-align: left;
}
QPushButton#nav:hover {
    background: #121c2d;
    color: #e8f1ff;
}
QPushButton#nav:checked {
    background: #1a2537;
    border: 1px solid #2c405c;
    color: #ffb347;
}
QLineEdit, QComboBox, QPlainTextEdit, QTableWidget {
    background: #0c1422;
    border: 1px solid #243450;
    border-radius: 9px;
    color: #e7eefc;
    padding: 8px 10px;
    selection-background-color: #7a4a10;
    selection-color: #fff3df;
}
QLineEdit:focus, QComboBox:focus, QPlainTextEdit:focus {
    border: 1px solid #f7931a;
}
QLineEdit:disabled, QComboBox:disabled, QPlainTextEdit:disabled {
    color: #6b7d99;
    background: #0a111c;
}
QLineEdit#monoInput {
    font-family: "Cascadia Mono", "Consolas", monospace;
    font-size: 12px;
}
QComboBox::drop-down {
    border: none;
    width: 24px;
}
QComboBox QAbstractItemView {
    background: #101a2a;
    border: 1px solid #2a3b55;
    selection-background-color: #2a1d0b;
    selection-color: #ffb347;
    padding: 4px;
}
QPlainTextEdit#terminal {
    background: #080d15;
    color: #a9c1e2;
    font-family: "Cascadia Mono", "Consolas", monospace;
    font-size: 12px;
}
QTableWidget {
    gridline-color: #1a2638;
    padding: 0;
    outline: 0;
}
QTableWidget::item {
    padding: 9px 8px;
    border-bottom: 1px solid #172234;
}
QTableWidget::item:selected {
    background: #2a1d0b;
    color: #ffe2b6;
}
QHeaderView::section {
    background: #0c1422;
    border: none;
    border-bottom: 1px solid #243450;
    color: #8798b5;
    font-size: 11px;
    font-weight: bold;
    padding: 9px 8px;
}
QTableCornerButton::section {
    background: #0c1422;
    border: none;
}
QScrollBar:vertical {
    background: transparent;
    width: 10px;
    margin: 2px;
}
QScrollBar::handle:vertical {
    background: #2b3d58;
    border-radius: 5px;
    min-height: 24px;
}
QScrollBar::handle:vertical:hover {
    background: #3a506f;
}
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {
    height: 0;
}
QScrollBar:horizontal {
    background: transparent;
    height: 10px;
    margin: 2px;
}
QScrollBar::handle:horizontal {
    background: #2b3d58;
    border-radius: 5px;
    min-width: 24px;
}
QCheckBox {
    color: #b9c9e2;
    spacing: 8px;
}
QCheckBox::indicator {
    width: 16px;
    height: 16px;
    border-radius: 4px;
    border: 1px solid #385071;
    background: #0c1422;
}
QCheckBox::indicator:checked {
    background: #f7931a;
    border-color: #f7931a;
}
QStatusBar {
    background: #0c1220;
    border-top: 1px solid #1b2638;
    color: #8798b5;
    font-size: 12px;
}
QStatusBar::item {
    border: none;
}
QToolTip {
    background: #121d2e;
    border: 1px solid #385071;
    color: #e7eefc;
    padding: 6px;
}
QSplitter::handle {
    background: #1e2b3f;
}
)QSS");
}

QIcon app_icon() {
    QPixmap pixmap(64, 64);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);
    QLinearGradient gradient(6, 6, 58, 58);
    gradient.setColorAt(0.0, QColor("#ffb347"));
    gradient.setColorAt(1.0, QColor("#f7931a"));
    painter.setPen(Qt::NoPen);
    painter.setBrush(gradient);
    painter.drawRoundedRect(QRectF(4, 4, 56, 56), 16, 16);
    QFont font("Segoe UI");
    font.setBold(true);
    font.setPixelSize(34);
    painter.setFont(font);
    painter.setPen(QColor("#191006"));
    painter.drawText(QRectF(4, 2, 56, 56), Qt::AlignCenter, QStringLiteral("R"));
    painter.end();
    return QIcon(pixmap);
}

} // namespace theme
