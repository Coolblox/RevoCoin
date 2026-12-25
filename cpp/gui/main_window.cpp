#include "main_window.hpp"

#include "theme.hpp"

#include "revocoin/crypto.hpp"
#include "revocoin/market.hpp"
#include "revocoin/p2p.hpp"
#include "revocoin/payment_uri.hpp"
#include "revocoin/remote_mine.hpp"

#include <QAbstractItemView>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QCompleter>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileDialog>
#include <QFont>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QHash>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QScrollArea>
#include <QSet>
#include <QSettings>
#include <QSharedPointer>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QStringConverter>
#include <QStandardPaths>
#include <QStatusBar>
#include <QStyle>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTextStream>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <exception>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#ifndef REVOCOIN_VERSION
#define REVOCOIN_VERSION "0.7.6"
#endif

namespace {

constexpr std::int64_t DEFAULT_FEE = 1'000; // 0.00001000 RVC
constexpr auto PUBLIC_RELAY = "https://desktop-b5l3vi2.tail1fad98.ts.net";

QString version_text() { return QStringLiteral(REVOCOIN_VERSION); }

QString rvc(std::int64_t amount) {
    return QString::fromStdString(revocoin::format_amount(amount)) + QStringLiteral(" RVC");
}

QString short_text(const QString& value, int keep = 9) {
    if (value.size() <= keep * 2 + 1) return value;
    return value.left(keep) + QStringLiteral("…") + value.right(keep);
}

QString time_text(std::uint32_t timestamp) {
    if (timestamp == 0) return QStringLiteral("—");
    return QDateTime::fromSecsSinceEpoch(static_cast<qint64>(timestamp)).toString(QStringLiteral("MMM d, h:mm AP"));
}

QString compact_time_text(std::uint32_t timestamp) {
    if (timestamp == 0) return QStringLiteral("—");
    return QDateTime::fromSecsSinceEpoch(static_cast<qint64>(timestamp)).toString(QStringLiteral("MMM d HH:mm"));
}

QString currency_prefix(const QString& currency) {
    if (currency == QStringLiteral("USD")) return QStringLiteral("$");
    if (currency == QStringLiteral("EUR")) return QStringLiteral("€");
    if (currency == QStringLiteral("GBP")) return QStringLiteral("£");
    return currency + QStringLiteral(" ");
}

QString price_text(double price, const QString& currency) {
    int decimals = 8;
    if (price >= 1000.0) decimals = 2;
    else if (price >= 1.0) decimals = 4;
    else if (price >= 0.01) decimals = 6;
    return currency_prefix(currency) + QString::number(price, 'f', decimals);
}

QString fiat_text(double value, const QString& currency) {
    int decimals = 2;
    if (value > 0.0 && value < 0.01) decimals = 6;
    else if (value < 1.0) decimals = 4;
    return currency_prefix(currency) + QString::number(value, 'f', decimals);
}

QLabel* label(const QString& text, const QString& objectName = {}) {
    auto* widget = new QLabel(text);
    if (!objectName.isEmpty()) widget->setObjectName(objectName);
    return widget;
}

QLabel* wrapping_label(const QString& text, const QString& objectName = {}) {
    auto* widget = label(text, objectName);
    widget->setWordWrap(true);
    return widget;
}

QPushButton* button(const QString& text, const QString& objectName = {}) {
    auto* widget = new QPushButton(text);
    if (!objectName.isEmpty()) widget->setObjectName(objectName);
    widget->setCursor(Qt::PointingHandCursor);
    return widget;
}

QFrame* card(QVBoxLayout** body, const QString& objectName = QStringLiteral("card")) {
    auto* frame = new QFrame;
    frame->setObjectName(objectName);
    auto* layout = new QVBoxLayout(frame);
    layout->setContentsMargins(20, 18, 20, 18);
    layout->setSpacing(10);
    if (body != nullptr) *body = layout;
    return frame;
}

QFrame* stat_card(const QString& title, QLabel** value, const QString& hint = {}) {
    auto* frame = new QFrame;
    frame->setObjectName(QStringLiteral("stat"));
    auto* layout = new QVBoxLayout(frame);
    layout->setContentsMargins(16, 14, 16, 14);
    layout->setSpacing(4);
    layout->addWidget(label(title, QStringLiteral("cardTitle")));
    *value = label(QStringLiteral("—"), QStringLiteral("statValue"));
    layout->addWidget(*value);
    if (!hint.isEmpty()) layout->addWidget(wrapping_label(hint, QStringLiteral("fine")));
    return frame;
}

QTableWidget* table(const QStringList& headers) {
    auto* widget = new QTableWidget(0, headers.size());
    widget->setHorizontalHeaderLabels(headers);
    widget->verticalHeader()->setVisible(false);
    widget->verticalHeader()->setDefaultSectionSize(38);
    widget->setSelectionBehavior(QAbstractItemView::SelectRows);
    widget->setSelectionMode(QAbstractItemView::SingleSelection);
    widget->setEditTriggers(QAbstractItemView::NoEditTriggers);
    widget->setShowGrid(false);
    widget->setWordWrap(false);
    widget->setFocusPolicy(Qt::StrongFocus);
    widget->horizontalHeader()->setHighlightSections(false);
    widget->horizontalHeader()->setStretchLastSection(true);
    widget->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    return widget;
}

void set_column_widths(QTableWidget* widget, const std::vector<int>& widths) {
    for (int index = 0; index < static_cast<int>(widths.size()) && index < widget->columnCount(); ++index)
        widget->setColumnWidth(index, widths[static_cast<std::size_t>(index)]);
}

void set_pill(QLabel* widget, const QString& text, const QString& tone) {
    widget->setText(text);
    widget->setObjectName(tone);
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
    widget->update();
}

bool loopback_host(const QString& host) {
    return host.compare(QStringLiteral("localhost"), Qt::CaseInsensitive) == 0 ||
           host == QStringLiteral("127.0.0.1") || host == QStringLiteral("::1");
}

QString peer_policy_from_status(const QJsonObject& object) {
    const auto mode = object.value(QStringLiteral("mode")).toString().trimmed().toLower();
    if (mode == QStringLiteral("writable") || mode == QStringLiteral("public") ||
        mode == QStringLiteral("read-only"))
        return mode;
    if (object.value(QStringLiteral("public")).toBool()) return QStringLiteral("public");
    if (object.value(QStringLiteral("readOnly")).toBool()) return QStringLiteral("read-only");
    if (object.contains(QStringLiteral("height"))) return QStringLiteral("writable");
    return {};
}

QString peer_mode_text(const QString& policy, bool loopback) {
    if (policy == QStringLiteral("writable")) return QStringLiteral("Writable node");
    if (policy == QStringLiteral("public")) return QStringLiteral("Public relay");
    if (policy == QStringLiteral("read-only")) return QStringLiteral("Read-only");
    return loopback ? QStringLiteral("Local node") : QStringLiteral("Relay");
}

QString send_node_text(const QString& peer, const QString& policy) {
    if (policy == QStringLiteral("writable"))
        return peer + QStringLiteral("  (writable node: accepts transactions)");
    if (policy == QStringLiteral("public"))
        return peer + QStringLiteral("  (public relay: accepts transactions)");
    if (policy == QStringLiteral("read-only"))
        return peer + QStringLiteral("  (read-only: cannot accept transactions)");
    return peer;
}

bool normalize_peer_url(const QString& text, QString* normalized, QString* error) {
    const auto trimmed = text.trimmed();
    if (trimmed.isEmpty()) {
        if (error != nullptr) *error = QStringLiteral("Enter a peer URL, for example http://127.0.0.1:28447");
        return false;
    }
    const QUrl url(trimmed);
    if (!url.isValid() || url.host().isEmpty()) {
        if (error != nullptr) *error = QStringLiteral("That is not a valid peer URL.");
        return false;
    }
    const auto scheme = url.scheme().toLower();
    if (scheme != QStringLiteral("http") && scheme != QStringLiteral("https")) {
        if (error != nullptr) *error = QStringLiteral("Peer URLs must start with http:// or https://.");
        return false;
    }
    if (!url.userInfo().isEmpty()) {
        if (error != nullptr) *error = QStringLiteral("Peer URLs must not contain a username or password.");
        return false;
    }
    if (!url.query().isEmpty() || !url.fragment().isEmpty()) {
        if (error != nullptr) *error = QStringLiteral("Peer URLs must not contain a query or fragment.");
        return false;
    }
    const auto path = url.path();
    if (!path.isEmpty() && path != QStringLiteral("/")) {
        if (error != nullptr) *error = QStringLiteral("Use the relay's base URL without a path.");
        return false;
    }
    QUrl canonical = url;
    canonical.setPath(QString());
    canonical.setQuery(QString());
    canonical.setFragment(QString());
    auto value = canonical.toString(QUrl::FullyEncoded);
    while (value.endsWith('/')) value.chop(1);
    if (normalized != nullptr) *normalized = value;
    return true;
}

bool safe_feed_url(const QString& text, QString* error) {
    const QUrl url(text.trimmed());
    if (!url.isValid() || url.host().isEmpty()) {
        if (error != nullptr) *error = QStringLiteral("Enter a valid HTTPS price-feed URL.");
        return false;
    }
    if (!url.userInfo().isEmpty()) {
        if (error != nullptr) *error = QStringLiteral("Price-feed URLs must not contain credentials.");
        return false;
    }
    if (!url.fragment().isEmpty()) {
        if (error != nullptr) *error = QStringLiteral("Price-feed URLs must not contain a fragment.");
        return false;
    }
    if (url.scheme() == QStringLiteral("https")) return true;
    if (url.scheme() == QStringLiteral("http") && loopback_host(url.host())) return true;
    if (error != nullptr) *error = QStringLiteral("Price feeds must use https:// (http:// is allowed only for localhost).");
    return false;
}

QString csv_field(QString value) {
    value.replace('"', QStringLiteral("\"\""));
    return '"' + value + '"';
}

// Same fixed-width cumulative-work comparison the node uses for fork choice.
int compare_chain_work(const std::array<std::uint64_t, 4>& left,
                       const std::array<std::uint64_t, 4>& right) {
    for (int i = 3; i >= 0; --i) {
        const auto index = static_cast<std::size_t>(i);
        if (left[index] < right[index]) return -1;
        if (left[index] > right[index]) return 1;
    }
    return 0;
}

// HTTP helpers used by the background sync and mining workers.  Each worker
// owns its QNetworkAccessManager and runs a local event loop while a request is
// in flight; the GUI thread never waits on these.  When a cancel token is
// supplied, an in-flight request is aborted within about 40 ms.
struct HttpResult {
    int status = 0;
    QByteArray body;
    int retry_after = 0;
    QString error;
    bool cancelled = false;
};

bool cancel_requested(const std::atomic<bool>* cancel) {
    return cancel != nullptr && cancel->load(std::memory_order_relaxed);
}

HttpResult wait_for_http(QNetworkReply* reply, int timeout_ms, const std::atomic<bool>* cancel = nullptr) {
    HttpResult result;
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&timer, &QTimer::timeout, reply, &QNetworkReply::abort);
    QTimer poll;
    poll.setInterval(40);
    QObject::connect(&poll, &QTimer::timeout, reply, [reply, cancel] {
        if (cancel_requested(cancel)) reply->abort();
    });
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    if (!reply->isFinished()) {
        timer.start(timeout_ms + 2000);
        if (cancel != nullptr) poll.start();
        loop.exec();
    }
    timer.stop();
    poll.stop();
    if (cancel_requested(cancel)) result.cancelled = true;
    result.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    result.body = reply->readAll();
    if (result.status <= 0) {
        if (result.cancelled)
            result.error = QStringLiteral("cancelled");
        else if (reply->error() == QNetworkReply::OperationCanceledError)
            result.error = QStringLiteral("request timed out");
        else
            result.error = reply->errorString();
    }
    const auto retry_header = reply->rawHeader("Retry-After").trimmed();
    bool retry_ok = false;
    const auto retry_seconds = retry_header.toInt(&retry_ok);
    if (retry_ok && retry_seconds > 0) result.retry_after = retry_seconds;
    reply->deleteLater();
    return result;
}

HttpResult http_get(QNetworkAccessManager& manager, const QUrl& url, int timeout_ms,
                    const std::atomic<bool>* cancel = nullptr) {
    QNetworkRequest request(url);
    request.setTransferTimeout(timeout_ms);
    request.setRawHeader("Accept", "application/json");
    return wait_for_http(manager.get(request), timeout_ms, cancel);
}

HttpResult http_post_json(QNetworkAccessManager& manager, const QUrl& url, const QByteArray& body,
                          int timeout_ms, const std::atomic<bool>* cancel = nullptr) {
    QNetworkRequest request(url);
    request.setTransferTimeout(timeout_ms);
    request.setRawHeader("Accept", "application/json");
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    return wait_for_http(manager.post(request, body), timeout_ms, cancel);
}

QString http_error_text(const HttpResult& response) {
    if (response.status <= 0)
        return response.error.isEmpty() ? QStringLiteral("no response") : response.error;
    const auto document = QJsonDocument::fromJson(response.body);
    if (document.isObject()) {
        const auto message = document.object().value(QStringLiteral("error")).toString();
        if (!message.isEmpty()) return message;
    }
    return QStringLiteral("HTTP %1").arg(response.status);
}

// Fetches the peer's freshest chain into `candidate`.  It first tries to extend
// the local copy through GET /blocks pages, and falls back to the strict full
// GET /chain decoder for older relays, forks, and reorgs.
bool fetch_peer_chain(QNetworkAccessManager& manager, const QString& peer,
                      revocoin::Blockchain& candidate, const revocoin::Blockchain& local,
                      std::string* error, const std::atomic<bool>* cancel = nullptr) {
    const auto fail = [error](const QString& message) {
        if (error != nullptr) *error = message.toStdString();
        return false;
    };
    candidate = local;
    bool complete = false;
    auto from = static_cast<std::uint64_t>(candidate.height()) + 1;
    for (int page = 0; page < 2000; ++page) {
        if (cancel_requested(cancel)) return fail(QStringLiteral("cancelled"));
        const auto url = QUrl(peer + QStringLiteral("/blocks?from=%1&limit=500").arg(from));
        const auto response = http_get(manager, url, 20'000, cancel);
        if (response.cancelled || cancel_requested(cancel)) return fail(QStringLiteral("cancelled"));
        if (response.status == 404) break; // relay predates GET /blocks
        if (response.status != 200)
            return fail(QStringLiteral("GET /blocks failed: %1").arg(http_error_text(response)));
        std::string page_error;
        const auto text = std::string(response.body.constData(), static_cast<std::size_t>(response.body.size()));
        const auto info = revocoin::p2p::import_blocks_page(candidate, text, &page_error);
        if (!page_error.empty() || info.from != from) break;
        if (info.height < candidate.height()) break; // local chain is ahead or forked
        if (candidate.height() == info.height) {
            if (candidate.tip().hash() != info.tip) break; // tip moved while paging
            complete = true;
            break;
        }
        if (info.blocks == 0) break; // peer claims more height but not on this branch
        from = static_cast<std::uint64_t>(candidate.height()) + 1;
    }
    if (complete) return true;
    if (cancel_requested(cancel)) return fail(QStringLiteral("cancelled"));

    const auto response = http_get(manager, QUrl(peer + QStringLiteral("/chain")), 60'000, cancel);
    if (response.cancelled || cancel_requested(cancel)) return fail(QStringLiteral("cancelled"));
    if (response.status != 200)
        return fail(QStringLiteral("GET /chain failed: %1").arg(http_error_text(response)));
    revocoin::Blockchain full;
    std::string decode_error;
    const auto text = std::string(response.body.constData(), static_cast<std::size_t>(response.body.size()));
    if (!revocoin::p2p::decode_chain_document(full, text, &decode_error))
        return fail(QStringLiteral("GET /chain was rejected: %1")
                        .arg(QString::fromStdString(decode_error.empty() ? "invalid chain" : decode_error)));
    candidate = std::move(full);
    return true;
}

revocoin::MineSubmission submit_peer_block(QNetworkAccessManager& manager, const QString& peer,
                                           const revocoin::Block& block,
                                           const std::atomic<bool>* cancel = nullptr) {
    revocoin::MineSubmission result;
    const auto body = QByteArray::fromStdString(revocoin::p2p::encode_block(block));
    const auto response = http_post_json(manager, QUrl(peer + QStringLiteral("/blocks")), body, 20'000, cancel);
    if (response.cancelled) {
        result.status = 0;
        result.error = "cancelled";
        return result;
    }
    result.status = response.status;
    result.accepted = response.status >= 200 && response.status < 300;
    result.retry_after = response.retry_after;
    if (!response.body.isEmpty()) {
        const auto document = QJsonDocument::fromJson(response.body);
        if (document.isObject()) {
            const auto object = document.object();
            const auto message = object.value(QStringLiteral("error")).toString();
            if (!message.isEmpty()) result.error = message.toStdString();
            if (result.retry_after <= 0)
                result.retry_after = object.value(QStringLiteral("retryAfter")).toInt(0);
        }
    }
    if (!result.accepted && result.error.empty())
        result.error = http_error_text(response).toStdString();
    return result;
}

// Sleeps on a worker thread in short slices so a cancel request stops a
// retry back-off promptly without blocking the GUI.
void wait_for_milliseconds(int milliseconds, const std::atomic<bool>* cancel = nullptr) {
    for (int elapsed = 0; elapsed < milliseconds; elapsed += 25) {
        if (cancel_requested(cancel)) return;
        QThread::msleep(static_cast<unsigned long>(std::min(25, milliseconds - elapsed)));
    }
}

// First height where two active chains disagree, or nullopt when one chain is a
// prefix of the other.
std::optional<std::uint32_t> first_divergence(const revocoin::Blockchain& local,
                                              const revocoin::Blockchain& node) {
    const auto limit = std::min(local.height(), node.height());
    for (std::uint32_t height = 0; height <= limit; ++height) {
        if (local.chain()[height].hash() != node.chain()[height].hash()) return height;
    }
    return std::nullopt;
}

void show_secret(QWidget* parent, const QString& title, const QString& secret, const QString& warning) {
    QDialog dialog(parent);
    dialog.setWindowTitle(title);
    dialog.setMinimumWidth(640);
    auto* layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(24, 22, 24, 20);
    layout->setSpacing(12);
    auto* heading = label(title, QStringLiteral("pageTitle"));
    layout->addWidget(heading);
    auto* notice = new QFrame;
    notice->setObjectName(QStringLiteral("notice"));
    auto* notice_layout = new QVBoxLayout(notice);
    notice_layout->setContentsMargins(14, 12, 14, 12);
    notice_layout->addWidget(wrapping_label(warning, QStringLiteral("muted")));
    layout->addWidget(notice);

    auto* secret_field = new QLineEdit(secret);
    secret_field->setReadOnly(true);
    secret_field->setObjectName(QStringLiteral("monoInput"));
    secret_field->setCursorPosition(0);
    layout->addWidget(secret_field);

    auto* actions = new QHBoxLayout;
    auto* copy = button(QStringLiteral("Copy to clipboard"), QStringLiteral("ghost"));
    QObject::connect(copy, &QPushButton::clicked, &dialog, [secret] {
        QApplication::clipboard()->setText(secret);
    });
    actions->addWidget(copy);
    actions->addStretch();
    auto* close = button(QStringLiteral("Done"), QStringLiteral("primary"));
    QObject::connect(close, &QPushButton::clicked, &dialog, &QDialog::accept);
    actions->addWidget(close);
    layout->addLayout(actions);
    dialog.exec();
}

class ContactDialog final : public QDialog {
public:
    ContactDialog(QWidget* parent, const QString& label_value, const QString& address_value)
        : QDialog(parent) {
        setWindowTitle(label_value.isEmpty() ? QStringLiteral("Add contact") : QStringLiteral("Edit contact"));
        setMinimumWidth(500);
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(24, 22, 24, 20);
        layout->setSpacing(14);
        layout->addWidget(label(label_value.isEmpty() ? QStringLiteral("Add a contact")
                                                      : QStringLiteral("Edit contact"),
                                QStringLiteral("pageTitle")));
        layout->addWidget(wrapping_label(
            QStringLiteral("Contacts stay on this computer. They are labels for addresses, not a backup."),
            QStringLiteral("muted")));
        auto* form = new QFormLayout;
        form->setSpacing(10);
        label_ = new QLineEdit(label_value);
        label_->setPlaceholderText(QStringLiteral("e.g. Alice — savings"));
        address_ = new QLineEdit(address_value);
        address_->setObjectName(QStringLiteral("monoInput"));
        address_->setPlaceholderText(QStringLiteral("RevoCoin address"));
        form->addRow(QStringLiteral("Label"), label_);
        form->addRow(QStringLiteral("Address"), address_);
        layout->addLayout(form);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        layout->addWidget(buttons);
        QObject::connect(buttons, &QDialogButtonBox::accepted, this, [this] {
            const auto label_value_text = label_->text().trimmed();
            const auto address_text = address_->text().trimmed();
            if (label_value_text.isEmpty()) {
                QMessageBox::warning(this, QStringLiteral("Missing label"), QStringLiteral("Give the contact a label."));
                return;
            }
            if (!revocoin::is_valid_address(address_text.toStdString())) {
                QMessageBox::warning(this, QStringLiteral("Invalid address"),
                                     QStringLiteral("That is not a valid RevoCoin address."));
                return;
            }
            accept();
        });
        QObject::connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    }

    [[nodiscard]] QString label_value() const { return label_->text().trimmed(); }
    [[nodiscard]] QString address_value() const { return address_->text().trimmed(); }

private:
    QLineEdit* label_{};
    QLineEdit* address_{};
};

class CreateWalletDialog final : public QDialog {
public:
    explicit CreateWalletDialog(QWidget* parent) : QDialog(parent) {
        setWindowTitle(QStringLiteral("Create wallet"));
        setMinimumWidth(560);
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(24, 22, 24, 20);
        layout->setSpacing(14);
        layout->addWidget(label(QStringLiteral("Create a new wallet"), QStringLiteral("pageTitle")));
        layout->addWidget(wrapping_label(
            QStringLiteral("A wallet is a key, not an account. Nothing leaves this computer when you create one."),
            QStringLiteral("muted")));

        auto* form = new QFormLayout;
        form->setSpacing(10);
        type_ = new QComboBox;
        type_->addItem(QStringLiteral("HD wallet — a fresh address for every payment (recommended)"));
        type_->addItem(QStringLiteral("Single-key wallet — one fixed address"));
        form->addRow(QStringLiteral("Type"), type_);
        passphrase_ = new QLineEdit;
        passphrase_->setEchoMode(QLineEdit::Password);
        passphrase_->setPlaceholderText(QStringLiteral("Optional — leave blank for an unencrypted file"));
        form->addRow(QStringLiteral("Passphrase"), passphrase_);
        confirm_ = new QLineEdit;
        confirm_->setEchoMode(QLineEdit::Password);
        confirm_->setPlaceholderText(QStringLiteral("Repeat the passphrase"));
        form->addRow(QStringLiteral("Confirm"), confirm_);
        layout->addLayout(form);

        auto* notice = new QFrame;
        notice->setObjectName(QStringLiteral("notice"));
        auto* notice_layout = new QVBoxLayout(notice);
        notice_layout->setContentsMargins(14, 12, 14, 12);
        notice_layout->addWidget(wrapping_label(
            QStringLiteral("There is no password reset. If you encrypt the wallet and lose the passphrase, "
                           "you need the seed backup to recover it. Never share the seed or the private key."),
            QStringLiteral("muted")));
        layout->addWidget(notice);

        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
        auto* create = buttons->addButton(QStringLiteral("Create wallet"), QDialogButtonBox::AcceptRole);
        create->setObjectName(QStringLiteral("primary"));
        layout->addWidget(buttons);
        QObject::connect(buttons, &QDialogButtonBox::accepted, this, [this] {
            if (passphrase_->text() != confirm_->text()) {
                QMessageBox::warning(this, QStringLiteral("Passphrase mismatch"),
                                     QStringLiteral("The passphrases do not match."));
                return;
            }
            accept();
        });
        QObject::connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    }

    [[nodiscard]] bool hd() const { return type_->currentIndex() == 0; }
    [[nodiscard]] QString passphrase() const { return passphrase_->text(); }

private:
    QComboBox* type_{};
    QLineEdit* passphrase_{};
    QLineEdit* confirm_{};
};

} // namespace

// ---------------------------------------------------------------------------
// Background workers.  Chain loading, peer sync, and mining all run on worker
// threads.  Results are applied back on the GUI thread through queued
// QThread::finished connections; the GUI never blocks waiting for the network
// or proof-of-work.
// ---------------------------------------------------------------------------

// Loads the chain file and prepares the demo chain off the GUI thread so the
// window appears immediately and stays responsive on large profiles.
class MainWindow::StartupJob final : public QThread {
public:
    StartupJob(bool demo, QString chain_path, QString wallet_path, QString wallet_passphrase,
               std::optional<revocoin::HdWallet> hd_wallet)
        : demo_(demo),
          chain_path_(std::move(chain_path)),
          wallet_path_(std::move(wallet_path)),
          wallet_passphrase_(std::move(wallet_passphrase)),
          hd_wallet_(std::move(hd_wallet)) {}

    std::atomic<bool> cancel{false};
    revocoin::Blockchain chain;
    // Demo mode only: the wallet (with any updated next-index) to adopt.
    std::optional<revocoin::HdWallet> wallet;
    bool demo_prepared{};
    QString error;

protected:
    void run() override {
        try {
            if (QFile::exists(chain_path_)) chain = revocoin::Blockchain::load(chain_path_.toStdString());
            if (!demo_) return;
            if (cancel.load()) return;
            if (!hd_wallet_) {
                hd_wallet_ = revocoin::HdWallet::generate();
                hd_wallet_->save(wallet_path_.toStdString());
            }
            const auto demo_address = hd_wallet_->address(hd_wallet_->next_index());
            while (chain.height() < 101) chain.mine(demo_address);

            // Build real, signed demo activity on a separate local chain.  This
            // is not fabricated market data: it is a local test chain, and the
            // UI says so.  The other wallet is intentionally not saved.
            if (chain.height() == 101) {
                const auto other = revocoin::HdWallet::generate();
                while (chain.height() < 202) chain.mine(other.address(0));
                try {
                    std::uint32_t other_next = other.next_index();
                    const auto incoming = revocoin::create_hd_transaction(
                        chain, other, {{demo_address, 25 * revocoin::COIN}}, DEFAULT_FEE, &other_next);
                    std::string error_text;
                    if (chain.submit_transaction(incoming, &error_text)) {
                        chain.mine(demo_address);
                        std::uint32_t demo_next = hd_wallet_->next_index();
                        const auto outgoing = revocoin::create_hd_transaction(
                            chain, *hd_wallet_, {{other.address(0), 4 * revocoin::COIN}}, DEFAULT_FEE, &demo_next);
                        if (chain.submit_transaction(outgoing, &error_text)) {
                            hd_wallet_->set_next_index(demo_next);
                            chain.mine(demo_address);
                        }
                    }
                } catch (const std::exception&) {
                    // A demo chain without activity is still usable.
                }
            }
            chain.save(chain_path_.toStdString());
            hd_wallet_->save(wallet_path_.toStdString(), wallet_passphrase_.toStdString());
            wallet = *hd_wallet_;
            demo_prepared = true;
        } catch (const std::exception& exception) {
            error = QString::fromUtf8(exception.what());
        }
    }

private:
    bool demo_;
    QString chain_path_;
    QString wallet_path_;
    QString wallet_passphrase_;
    std::optional<revocoin::HdWallet> hd_wallet_;
};

// Fetches one peer's chain and merges it with a snapshot of the local chain.
// The heavy JSON parsing and validation happen here, off the GUI thread.
class MainWindow::SyncJob final : public QThread {
public:
    struct Result {
        QString peer;
        quint64 epoch{};
        bool ok{};
        bool cancelled{};
        bool protocol_error{};
        bool updated{}; // at least one block or transaction was accepted
        QString error;
        QString peer_mode; // writable, public, or read-only from /status
        quint32 peer_height{};
        int imported_blocks{};
        // Peer's chain merged onto the local snapshot (keeps local mempool and
        // applies the node's fork choice).
        std::optional<revocoin::Blockchain> merged;
        // Clean peer chain used for the node view.
        std::optional<revocoin::Blockchain> snapshot;
    };

    SyncJob(QString peer, quint64 epoch, std::shared_ptr<const revocoin::Blockchain> local,
            std::shared_ptr<std::atomic<bool>> cancel)
        : peer_(std::move(peer)), epoch_(epoch), local_(std::move(local)), cancel_(std::move(cancel)) {}

    Result result;

protected:
    void run() override {
        result.peer = peer_;
        result.epoch = epoch_;
        const auto cancelled = [this] { return cancel_requested(cancel_.get()); };
        try {
            QNetworkAccessManager manager;
            auto merged = *local_;

            // Learn whether this peer accepts transactions so the Send
            // page can label it accurately. A missing /status is not fatal.
            const auto status_response =
                http_get(manager, QUrl(peer_ + QStringLiteral("/status")), 15'000, cancel_.get());
            if (status_response.cancelled || cancelled()) {
                result.cancelled = true;
                return;
            }
            if (status_response.status == 200) {
                const auto status_document = QJsonDocument::fromJson(status_response.body);
                if (status_document.isObject())
                    result.peer_mode = peer_policy_from_status(status_document.object());
            }

            // Fast path: pull only blocks after the local tip in bounded pages.
            // It is complete only when the pages reach the peer's reported tip,
            // which proves the peer's chain extends the local chain (no fork or
            // reorganization) and avoids transferring and parsing the full chain.
            bool complete = false;
            std::uint32_t peer_height = 0;
            bool have_peer_height = false;
            auto from = static_cast<std::uint64_t>(merged.height()) + 1;
            for (int page = 0; page < 2000 && !complete; ++page) {
                if (cancelled()) {
                    result.cancelled = true;
                    return;
                }
                const auto url = QUrl(peer_ + QStringLiteral("/blocks?from=%1&limit=500").arg(from));
                const auto response = http_get(manager, url, 20'000, cancel_.get());
                if (response.cancelled || cancelled()) {
                    result.cancelled = true;
                    return;
                }
                if (response.status != 200) break; // 404: older relay; anything else: fall back
                std::string page_error;
                const auto text =
                    std::string(response.body.constData(), static_cast<std::size_t>(response.body.size()));
                const auto info = revocoin::p2p::import_blocks_page(merged, text, &page_error);
                if (!page_error.empty() || info.from != from) break;
                peer_height = static_cast<std::uint32_t>(info.height);
                have_peer_height = true;
                if (info.height < merged.height()) break; // local chain is ahead
                if (merged.height() == info.height) {
                    if (merged.tip().hash() != info.tip) break; // tip moved while paging
                    complete = true;
                    break;
                }
                if (info.blocks == 0) break; // peer's page did not extend the chain
                from = static_cast<std::uint64_t>(merged.height()) + 1;
            }

            if (complete) {
                // Merge the peer's mempool too, so pending peer transactions are
                // known locally.  Invalid or already-known entries are ignored.
                const auto mempool =
                    http_get(manager, QUrl(peer_ + QStringLiteral("/mempool")), 15'000, cancel_.get());
                if (mempool.cancelled || cancelled()) {
                    result.cancelled = true;
                    return;
                }
                bool mempool_changed = false;
                if (mempool.status == 200) {
                    const auto document = QJsonDocument::fromJson(mempool.body);
                    if (document.isArray()) {
                        for (const auto& value : document.array()) {
                            if (cancelled()) {
                                result.cancelled = true;
                                return;
                            }
                            if (!value.isObject()) continue;
                            try {
                                const auto transaction = revocoin::p2p::decode_transaction(
                                    QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact).toStdString());
                                std::string ignored;
                                if (merged.submit_transaction(transaction, &ignored)) mempool_changed = true;
                            } catch (const std::exception&) {
                                // One malformed mempool entry does not invalidate the chain.
                            }
                        }
                    }
                }
                result.updated =
                    merged.tip().hash() != local_->tip().hash() || mempool_changed;
                result.imported_blocks =
                    merged.height() > local_->height()
                        ? static_cast<int>(merged.height() - local_->height())
                        : 0;
                result.ok = true;
                result.peer_height = have_peer_height ? peer_height : merged.height();
                result.merged = std::move(merged);
                result.snapshot = *result.merged;
                return;
            }

            // Fallback: full /chain.  import_chain() keeps the local mempool and
            // applies the node's fork choice, so a peer with more work causes a
            // reorganization while local pending transactions are preserved.
            if (cancelled()) {
                result.cancelled = true;
                return;
            }
            const auto response =
                http_get(manager, QUrl(peer_ + QStringLiteral("/chain")), 60'000, cancel_.get());
            if (response.cancelled || cancelled()) {
                result.cancelled = true;
                return;
            }
            if (response.status != 200) {
                result.error = QStringLiteral("GET /chain failed: %1").arg(http_error_text(response));
                return;
            }
            const auto text =
                std::string(response.body.constData(), static_cast<std::size_t>(response.body.size()));
            std::string import_error;
            const auto info = revocoin::p2p::import_chain(merged, text, &import_error);
            if (!import_error.empty()) {
                result.protocol_error = true;
                result.error = QString::fromStdString(import_error);
                return;
            }
            revocoin::Blockchain snapshot;
            std::string decode_error;
            if (!revocoin::p2p::decode_chain_document(snapshot, text, &decode_error)) {
                result.protocol_error = true;
                result.error = QString::fromStdString(decode_error.empty() ? "invalid chain" : decode_error);
                return;
            }
            result.ok = true;
            result.updated = info.updated;
            result.peer_height = snapshot.height();
            result.imported_blocks = static_cast<int>(info.imported);
            result.merged = std::move(merged);
            result.snapshot = std::move(snapshot);
        } catch (const std::exception& exception) {
            result.protocol_error = true;
            result.error = QString::fromUtf8(exception.what());
        }
    }

private:
    QString peer_;
    quint64 epoch_;
    std::shared_ptr<const revocoin::Blockchain> local_;
    std::shared_ptr<std::atomic<bool>> cancel_;
};

// Mines one or more blocks on a copy of the chain, either locally or against
// the configured peers, reporting proof-of-work progress.  Cancellation stops
// within a few milliseconds and keeps any blocks already accepted.
class MainWindow::MineJob final : public QThread {
public:
    struct Result {
        revocoin::Blockchain chain;
        int requested{};
        int accepted_count{};
        int pending_in_block{};
        int pending_already_confirmed{};
        int pending_total{};
        int pending_dropped{};
        QStringList pending_dropped_lines;
        std::uint32_t height{};
        QString peer;
        QString error;
        bool cancelled{};
        bool local_mode{};
        quint64 epoch{};
    };

    MineJob(MainWindow* window, revocoin::Blockchain chain, std::string miner, int count, bool local_mode,
            QStringList peers, quint64 epoch, std::shared_ptr<std::atomic<bool>> cancel)
        : window_(window),
          initial_chain_(std::move(chain)),
          miner_(std::move(miner)),
          count_(count),
          local_mode_(local_mode),
          peers_(std::move(peers)),
          epoch_(epoch),
          cancel_(std::move(cancel)) {}

    Result result;

protected:
    void run() override {
        result.epoch = epoch_;
        result.local_mode = local_mode_;
        result.requested = count_;
        result.chain = std::move(initial_chain_);
        const auto cancelled = [this] { return cancel_requested(cancel_.get()); };
        QElapsedTimer clock;
        clock.start();
        qint64 last_post = -1;
        int completed = 0;
        std::uint64_t finished_hashes = 0;
        QString current_peer;

        const auto progress = [&](std::uint64_t tries) {
            const auto now = clock.elapsed();
            if (last_post >= 0 && now - last_post < 200) return;
            last_post = now;
            const auto total = finished_hashes + tries;
            const auto elapsed = std::max<qint64>(1, now);
            const auto rate = static_cast<double>(total) * 1000.0 / static_cast<double>(elapsed);
            const auto rate_text = rate >= 1'000'000.0
                                       ? QString::number(rate / 1'000'000.0, 'f', 2) + QStringLiteral(" MH/s")
                                       : QString::number(rate / 1'000.0, 'f', 1) + QStringLiteral(" kH/s");
            auto text = QStringLiteral("Mining block %1 of %2 · %3 hashes tried · %4")
                            .arg(completed + 1)
                            .arg(count_)
                            .arg(static_cast<qulonglong>(total))
                            .arg(rate_text);
            if (!current_peer.isEmpty()) text += QStringLiteral(" · ") + current_peer;
            QMetaObject::invokeMethod(
                window_, [window = window_, text] { window->set_mining_progress(text); }, Qt::QueuedConnection);
        };

        try {
            if (local_mode_) {
                for (int index = 0; index < count_; ++index) {
                    if (cancelled()) {
                        result.cancelled = true;
                        break;
                    }
                    std::uint64_t last_tries = 0;
                    result.chain.mine(miner_, cancel_.get(), [&](std::uint64_t tries) {
                        last_tries = tries;
                        progress(tries);
                    });
                    finished_hashes += last_tries;
                    last_post = -1;
                    ++completed;
                    result.accepted_count = completed;
                    result.height = result.chain.height();
                }
            } else {
                QNetworkAccessManager manager;
                for (int index = 0; index < count_; ++index) {
                    if (cancelled()) {
                        result.cancelled = true;
                        break;
                    }
                    bool mined = false;
                    QString last_error;
                    for (const auto& peer : peers_) {
                        if (cancelled()) {
                            result.cancelled = true;
                            break;
                        }
                        current_peer = peer;
                        std::uint64_t last_tries = 0;
                        const auto fetch = [&manager, &peer, this](revocoin::Blockchain& candidate,
                                                                   const revocoin::Blockchain& local,
                                                                   std::string* error) {
                            return fetch_peer_chain(manager, peer, candidate, local, error, cancel_.get());
                        };
                        const auto submit = [&manager, &peer, this](const revocoin::Block& block) {
                            return submit_peer_block(manager, peer, block, cancel_.get());
                        };
                        const auto sleep = [this](int milliseconds) {
                            wait_for_milliseconds(milliseconds, cancel_.get());
                        };
                        auto mined_block = revocoin::mine_remote_block(
                            result.chain, miner_, fetch, submit, 4, sleep, cancel_.get(),
                            [&](std::uint64_t tries) {
                                last_tries = tries;
                                progress(tries);
                            });
                        finished_hashes += last_tries;
                        last_post = -1;
                        if (mined_block.cancelled || cancelled()) {
                            result.cancelled = true;
                            break;
                        }
                        if (!mined_block.accepted) {
                            last_error = QString::fromStdString(
                                mined_block.error.empty() ? "the peer rejected the block" : mined_block.error);
                            continue;
                        }
                        // The accepted candidate already contains the peer's
                        // freshest chain, the carried valid pending
                        // transactions, and the new block.  Pending transactions
                        // the peer chain invalidated are dropped from it and
                        // reported to the user below.
                        result.chain = std::move(mined_block.candidate);
                        result.pending_total = mined_block.pending_total;
                        result.pending_in_block += mined_block.pending_in_block;
                        result.pending_already_confirmed += mined_block.pending_already_confirmed;
                        result.pending_dropped += mined_block.pending_dropped;
                        for (const auto& dropped : mined_block.dropped) {
                            result.pending_dropped_lines.append(
                                QStringLiteral("%1 (%2)")
                                    .arg(QString::fromStdString(revocoin::hash_to_string(dropped.id)),
                                         QString::fromStdString(dropped.reason)));
                        }
                        result.height = result.chain.height();
                        result.peer = peer;
                        ++completed;
                        result.accepted_count = completed;
                        mined = true;
                        break;
                    }
                    if (result.cancelled) break;
                    if (!mined) {
                        result.error = last_error.isEmpty()
                                           ? QStringLiteral("No peer is configured or reachable.")
                                           : last_error;
                        break;
                    }
                }
            }
        } catch (const revocoin::MiningCancelled&) {
            result.cancelled = true;
        } catch (const std::exception& exception) {
            result.error = QString::fromUtf8(exception.what());
        }
        result.height = result.chain.height();
    }

private:
    MainWindow* window_;
    revocoin::Blockchain initial_chain_;
    std::string miner_;
    int count_;
    bool local_mode_;
    QStringList peers_;
    quint64 epoch_;
    std::shared_ptr<std::atomic<bool>> cancel_;
};

MainWindow::MainWindow(bool demo, const QString& data_dir) : demo_(demo), data_override_(data_dir) {
    setWindowTitle(demo ? QStringLiteral("RevoCoin Wallet — Demo") : QStringLiteral("RevoCoin Wallet"));
    setWindowIcon(theme::app_icon());
    qApp->setStyleSheet(theme::style_sheet());
    setMinimumSize(1120, 720);

    load_preferences();
    init_paths();
    load_wallet();
    load_contacts();
    // Until the worker finishes reading the chain file, chain_ is only the
    // genesis block.  Writes and chain-mutating actions are blocked so that
    // placeholder can never overwrite the real chain file.
    startup_busy_ = true;

    network_ = new QNetworkAccessManager(this);
    build_ui();
    refresh();

    sync_timer_ = new QTimer(this);
    sync_timer_->setInterval(120'000);
    connect(sync_timer_, &QTimer::timeout, this, [this] {
        if (!demo_ && auto_sync_ && !sync_in_flight_ && !mining_in_flight_ && !startup_busy_) sync_peers(false);
    });
    // The demo wallet is a local test chain.  It never pulls a peer chain, so
    // the public relay cannot reorganize or replace the demo state.
    if (!demo_) sync_timer_->start();

    market_timer_ = new QTimer(this);
    market_timer_->setInterval(300'000);
    connect(market_timer_, &QTimer::timeout, this, [this] { refresh_price(); });
    market_timer_->start();

    QTimer::singleShot(400, this, [this] { refresh_price(); });
    start_startup_job();
}

MainWindow::~MainWindow() {
    closing_ = true;
    stop_jobs();
    delete mine_job_;
    mine_job_ = nullptr;
    for (auto* job : sync_jobs_) delete job;
    sync_jobs_.clear();
    delete startup_job_;
    startup_job_ = nullptr;
}

void MainWindow::stop_jobs() {
    // Every worker checks its token frequently and aborts in-flight HTTP
    // requests, so waiting after setting the tokens is short and bounded.
    if (mine_cancel_) mine_cancel_->store(true);
    if (sync_cancel_) sync_cancel_->store(true);
    if (startup_job_ != nullptr) startup_job_->cancel.store(true);
    if (mine_job_ != nullptr && mine_job_->isRunning()) mine_job_->wait();
    for (auto* job : sync_jobs_) {
        if (job != nullptr && job->isRunning()) job->wait();
    }
    if (startup_job_ != nullptr && startup_job_->isRunning()) startup_job_->wait();
}

void MainWindow::show_page(int index) {
    if (pages_ == nullptr || index < 0 || index >= pages_->count()) return;
    pages_->setCurrentIndex(index);
    if (index < nav_.size()) nav_[index]->setChecked(true);
}

void MainWindow::closeEvent(QCloseEvent* event) {
    const bool was_mining = mining_in_flight_;
    closing_ = true;
    if (mine_cancel_) mine_cancel_->store(true);
    if (sync_cancel_) sync_cancel_->store(true);
    if (startup_job_ != nullptr) startup_job_->cancel.store(true);
    if (mine_job_ != nullptr) {
        if (mine_job_->isRunning()) mine_job_->wait();
        // Keep blocks that were already accepted before the window closed.
        if (was_mining && mine_job_->result.accepted_count > 0) {
            chain_ = mine_job_->result.chain;
            ++chain_epoch_;
        }
        delete mine_job_;
        mine_job_ = nullptr;
        mining_in_flight_ = false;
    }
    for (auto* job : sync_jobs_) {
        if (job != nullptr) {
            if (job->isRunning()) job->wait();
            delete job;
        }
    }
    sync_jobs_.clear();
    sync_pending_ = 0;
    if (startup_job_ != nullptr) {
        if (startup_job_->isRunning()) startup_job_->wait();
        delete startup_job_;
        startup_job_ = nullptr;
    }
    // A close during startup leaves startup_busy_ set, so the placeholder
    // genesis chain is never written over the chain file.
    if (!startup_busy_) {
        try {
            save_state();
        } catch (const std::exception& error) {
            report_error(QStringLiteral("Could not save the wallet"), QString::fromUtf8(error.what()));
        }
    }
    QSettings settings;
    settings.setValue(QStringLiteral("window/geometry"), saveGeometry());
    QMainWindow::closeEvent(event);
}

QHBoxLayout* MainWindow::add_page_header(QVBoxLayout* layout, const QString& title, const QString& subtitle) {
    auto* header = new QHBoxLayout;
    header->setSpacing(10);
    auto* titles = new QVBoxLayout;
    titles->setSpacing(2);
    auto* title_label = label(title, QStringLiteral("pageTitle"));
    title_label->setMinimumHeight(36);
    titles->addWidget(title_label);
    auto* subtitle_label = wrapping_label(subtitle, QStringLiteral("pageSubtitle"));
    subtitle_label->setMinimumWidth(460);
    titles->addWidget(subtitle_label);
    header->addLayout(titles);
    header->addStretch();
    layout->addLayout(header);
    return header;
}

QWidget* MainWindow::make_page(const QString& title, const QString& subtitle, QVBoxLayout** body,
                               QHBoxLayout** header, bool scrollable) {
    auto* page = new QWidget;
    auto* outer = new QVBoxLayout(page);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(16);
    auto* header_layout = add_page_header(outer, title, subtitle);
    auto* content = new QWidget;
    auto* content_layout = new QVBoxLayout(content);
    content_layout->setContentsMargins(0, 0, scrollable ? 6 : 0, 0);
    content_layout->setSpacing(14);
    if (scrollable) {
        auto* scroll = new QScrollArea;
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setStyleSheet(QStringLiteral("QScrollArea { background: transparent; border: none; }"));
        scroll->setWidget(content);
        outer->addWidget(scroll, 1);
    } else {
        outer->addWidget(content, 1);
    }
    if (body != nullptr) *body = content_layout;
    if (header != nullptr) *header = header_layout;
    return page;
}

void MainWindow::build_ui() {
    auto* root = new QWidget;
    root->setObjectName(QStringLiteral("root"));
    auto* shell = new QHBoxLayout(root);
    shell->setContentsMargins(0, 0, 0, 0);
    shell->setSpacing(0);

    auto* sidebar = new QFrame;
    sidebar->setObjectName(QStringLiteral("sidebar"));
    sidebar->setFixedWidth(244);
    auto* side = new QVBoxLayout(sidebar);
    side->setContentsMargins(20, 24, 18, 20);
    side->setSpacing(6);

    auto* brand_row = new QHBoxLayout;
    brand_row->setSpacing(11);
    auto* mark = new QLabel;
    mark->setPixmap(theme::app_icon().pixmap(42, 42));
    mark->setFixedSize(42, 42);
    brand_row->addWidget(mark);
    auto* brand_text = new QVBoxLayout;
    brand_text->setSpacing(0);
    brand_text->addWidget(label(QStringLiteral("RevoCoin"), QStringLiteral("brandName")));
    brand_text->addWidget(label(QStringLiteral("WALLET"), QStringLiteral("brandSub")));
    brand_row->addLayout(brand_text);
    brand_row->addStretch();
    side->addLayout(brand_row);
    side->addSpacing(28);
    side->addWidget(label(QStringLiteral("MENU"), QStringLiteral("fine")));

    pages_ = new QStackedWidget;
    pages_->addWidget(build_overview_page());
    pages_->addWidget(build_send_page());
    pages_->addWidget(build_receive_page());
    pages_->addWidget(build_activity_page());
    pages_->addWidget(build_address_book_page());
    pages_->addWidget(build_network_page());
    pages_->addWidget(build_settings_page());

    const QStringList navigation = {
        QStringLiteral("◈   Overview"),   QStringLiteral("↗   Send"),      QStringLiteral("↙   Receive"),
        QStringLiteral("≡   Activity"),   QStringLiteral("★   Address book"), QStringLiteral("⇄   Network"),
        QStringLiteral("⚙   Settings"),
    };
    auto* group = new QButtonGroup(this);
    group->setExclusive(true);
    for (int index = 0; index < navigation.size(); ++index) {
        auto* item = button(navigation[index], QStringLiteral("nav"));
        item->setCheckable(true);
        group->addButton(item, index);
        side->addWidget(item);
        nav_.push_back(item);
        connect(item, &QPushButton::clicked, this, [this, index] { pages_->setCurrentIndex(index); });
    }
    nav_.front()->setChecked(true);

    side->addStretch();
    if (demo_) {
        demo_badge_ = wrapping_label(QStringLiteral("DEMO WALLET\nLocal test chain. Not the RVC network."),
                                     QStringLiteral("badgeAccent"));
        demo_badge_->setAlignment(Qt::AlignCenter);
        side->addWidget(demo_badge_);
        side->addSpacing(8);
    }
    side->addWidget(label(QStringLiteral("NETWORK"), QStringLiteral("fine")));
    sidebar_connection_ = label(QStringLiteral("● Local chain"), QStringLiteral("muted"));
    side->addWidget(sidebar_connection_);
    sidebar_detail_ = wrapping_label(QStringLiteral("No peers configured"), QStringLiteral("fine"));
    side->addWidget(sidebar_detail_);
    sync_label_ = wrapping_label(QStringLiteral("Last sync —"), QStringLiteral("fine"));
    side->addWidget(sync_label_);
    side->addSpacing(8);
    side->addWidget(label(QStringLiteral("v%1 · experimental\nNo price is guaranteed.").arg(version_text()),
                          QStringLiteral("fine")));
    shell->addWidget(sidebar);

    auto* content = new QWidget;
    content->setObjectName(QStringLiteral("root"));
    auto* main = new QVBoxLayout(content);
    main->setContentsMargins(34, 26, 34, 18);
    main->setSpacing(14);
    main->addWidget(pages_, 1);
    shell->addWidget(content, 1);

    setCentralWidget(root);
    statusBar()->showMessage(startup_busy_ ? QStringLiteral("Loading wallet…") : QStringLiteral("Local chain loaded"));
    auto* version = label(QStringLiteral("v%1").arg(version_text()),
                          QStringLiteral("fine"));
    version->setContentsMargins(0, 0, 12, 0);
    statusBar()->addPermanentWidget(version);

    connect(pages_, &QStackedWidget::currentChanged, this, [this](int index) {
        if (index >= 0 && index < nav_.size()) nav_[index]->setChecked(true);
    });
}

QWidget* MainWindow::build_overview_page() {
    QVBoxLayout* body{};
    QHBoxLayout* header{};
    auto* page = make_page(QStringLiteral("Overview"),
                           QStringLiteral("Balance, market price, and recent wallet activity."), &body, &header,
                           true);
    body->setSpacing(11);
    if (demo_) header->addWidget(label(QStringLiteral("DEMO MODE"), QStringLiteral("badgeAccent")));
    auto* sync_now = button(QStringLiteral("Sync now"), QStringLiteral("ghost"));
    header->addWidget(sync_now);

    onboarding_ = new QFrame;
    onboarding_->setObjectName(QStringLiteral("notice"));
    auto* onboarding_layout = new QHBoxLayout(onboarding_);
    onboarding_layout->setContentsMargins(18, 14, 18, 14);
    onboarding_layout->setSpacing(14);
    auto* onboarding_text = new QVBoxLayout;
    onboarding_text->setSpacing(3);
    onboarding_text->addWidget(label(QStringLiteral("No wallet in this profile yet"), QStringLiteral("cardTitle")));
    onboarding_text->addWidget(wrapping_label(
        QStringLiteral("Create a new HD wallet or import a seed you already saved. Keys stay on this computer."),
        QStringLiteral("fine")));
    onboarding_layout->addLayout(onboarding_text, 1);
    auto* create_now = button(QStringLiteral("Create wallet"), QStringLiteral("primary"));
    auto* import_now = button(QStringLiteral("Import seed"), QStringLiteral("ghost"));
    onboarding_layout->addWidget(import_now);
    onboarding_layout->addWidget(create_now);
    body->addWidget(onboarding_);

    // Shown when the wallet's local chain differs from the node's best chain.
    // The wallet then displays the node's coins instead of its own fork.
    fork_notice_ = new QFrame;
    fork_notice_->setObjectName(QStringLiteral("notice"));
    auto* fork_layout = new QHBoxLayout(fork_notice_);
    fork_layout->setContentsMargins(18, 14, 18, 14);
    fork_layout->setSpacing(14);
    auto* fork_text_layout = new QVBoxLayout;
    fork_text_layout->setSpacing(3);
    fork_text_layout->addWidget(label(QStringLiteral("Local chain differs from the node"), QStringLiteral("cardTitle")));
    fork_notice_text_ = wrapping_label(QString(), QStringLiteral("fine"));
    fork_notice_text_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    fork_text_layout->addWidget(fork_notice_text_);
    fork_layout->addLayout(fork_text_layout, 1);
    fork_notice_button_ = button(QStringLiteral("Use node chain"), QStringLiteral("primary"));
    fork_notice_button_->setToolTip(
        QStringLiteral("Back up the local chain file, then switch this wallet to the node's chain"));
    fork_layout->addWidget(fork_notice_button_);
    fork_notice_->setVisible(false);
    body->addWidget(fork_notice_);

    auto* hero = new QFrame;
    hero->setObjectName(QStringLiteral("hero"));
    auto* hero_layout = new QHBoxLayout(hero);
    hero_layout->setContentsMargins(26, 22, 26, 22);
    hero_layout->setSpacing(24);

    auto* left = new QVBoxLayout;
    left->setSpacing(7);
    left->addWidget(label(QStringLiteral("TOTAL BALANCE"), QStringLiteral("kicker")));
    balance_ = label(QStringLiteral("0.00000000 RVC"), QStringLiteral("amount"));
    left->addWidget(balance_);
    fiat_ = label(QStringLiteral("No market price yet"), QStringLiteral("fiat"));
    left->addWidget(fiat_);
    balance_source_ = wrapping_label(QString(), QStringLiteral("fine"));
    balance_source_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    left->addWidget(balance_source_);
    left->addSpacing(6);
    auto* address_row = new QHBoxLayout;
    address_row->setSpacing(8);
    address_row->addWidget(label(QStringLiteral("Receive"), QStringLiteral("muted")));
    address_ = new QLineEdit;
    address_->setReadOnly(true);
    address_->setObjectName(QStringLiteral("monoInput"));
    address_->setPlaceholderText(QStringLiteral("Create a wallet to generate an address"));
    address_row->addWidget(address_, 1);
    copy_address_ = button(QStringLiteral("Copy"), QStringLiteral("ghost"));
    address_row->addWidget(copy_address_);
    left->addLayout(address_row);
    hero_layout->addLayout(left, 1);

    auto* divider = new QFrame;
    divider->setObjectName(QStringLiteral("divider"));
    hero_layout->addWidget(divider);

    auto* right = new QVBoxLayout;
    right->setSpacing(5);
    right->addWidget(label(QStringLiteral("MARKET PRICE"), QStringLiteral("kicker")));
    market_price_ = label(QStringLiteral("—"), QStringLiteral("statValue"));
    right->addWidget(market_price_);
    market_change_ = label(QStringLiteral("No venue configured"), QStringLiteral("fine"));
    right->addWidget(market_change_);
    market_detail_ = wrapping_label(QStringLiteral("RVC has no exchange listing yet. The wallet never invents a price."),
                                    QStringLiteral("fine"));
    market_detail_->setMaximumWidth(310);
    right->addWidget(market_detail_);
    auto* refresh_feed = button(QStringLiteral("Refresh feed"), QStringLiteral("link"));
    right->addWidget(refresh_feed, 0, Qt::AlignLeft);
    right->addStretch();
    hero_layout->addLayout(right);
    body->addWidget(hero);

    auto* stats = new QHBoxLayout;
    stats->setSpacing(12);
    stats->addWidget(stat_card(QStringLiteral("SPENDABLE"), &spendable_, QStringLiteral("Mature coins minus pending spends")));
    stats->addWidget(stat_card(QStringLiteral("PENDING"), &pending_, QStringLiteral("Pending · inputs locked")));
    stats->addWidget(stat_card(QStringLiteral("CHAIN HEIGHT"), &height_, QStringLiteral("Active tip")));
    stats->addWidget(stat_card(QStringLiteral("PEERS"), &peers_stat_, QStringLiteral("Configured relays")));
    body->addLayout(stats);

    auto* actions = new QHBoxLayout;
    actions->setSpacing(10);
    auto* send = button(QStringLiteral("↗  Send RVC"), QStringLiteral("primary"));
    auto* receive = button(QStringLiteral("↙  Receive"), QStringLiteral("ghost"));
    auto* activity = button(QStringLiteral("≡  Activity"), QStringLiteral("ghost"));
    auto* network = button(QStringLiteral("⇄  Network"), QStringLiteral("ghost"));
    actions->addWidget(send);
    actions->addWidget(receive);
    actions->addWidget(activity);
    actions->addWidget(network);
    actions->addStretch();
    body->addLayout(actions);

    auto* bottom = new QHBoxLayout;
    bottom->setSpacing(14);
    QVBoxLayout* recent_body{};
    auto* recent = card(&recent_body);
    recent_body->addWidget(label(QStringLiteral("RECENT ACTIVITY"), QStringLiteral("cardTitle")));
    recent_table_ = table({QStringLiteral("Time"), QStringLiteral("Type"), QStringLiteral("Amount"),
                           QStringLiteral("Address"), QStringLiteral("Status")});
    recent_table_->setMinimumHeight(190);
    set_column_widths(recent_table_, {120, 80, 150, 160, 100});
    recent_body->addWidget(recent_table_, 1);
    auto* view_all = button(QStringLiteral("View all activity"), QStringLiteral("link"));
    recent_body->addWidget(view_all, 0, Qt::AlignLeft);
    bottom->addWidget(recent, 3);

    QVBoxLayout* status_body{};
    auto* status = card(&status_body);
    status_body->addWidget(label(QStringLiteral("NETWORK & PRICE"), QStringLiteral("cardTitle")));
    overview_status_ = wrapping_label(QString(), QStringLiteral("muted"));
    overview_status_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    status_body->addWidget(overview_status_);
    auto* open_network = button(QStringLiteral("Open network"), QStringLiteral("ghost"));
    status_body->addWidget(open_network, 0, Qt::AlignLeft);
    status_body->addStretch();
    bottom->addWidget(status, 1);
    body->addLayout(bottom, 1);

    connect(sync_now, &QPushButton::clicked, this, [this] { sync_peers(true); });
    connect(fork_notice_button_, &QPushButton::clicked, this, [this] { adopt_node_chain(); });
    connect(create_now, &QPushButton::clicked, this, [this] { create_wallet(); });
    connect(import_now, &QPushButton::clicked, this, [this] { import_wallet(); });
    connect(refresh_feed, &QPushButton::clicked, this, [this] { refresh_price(); });
    connect(copy_address_, &QPushButton::clicked, this, [this] {
        if (!address_->text().isEmpty()) {
            QApplication::clipboard()->setText(address_->text());
            statusBar()->showMessage(QStringLiteral("Address copied"), 2500);
        }
    });
    connect(send, &QPushButton::clicked, this, [this] { pages_->setCurrentIndex(1); });
    connect(receive, &QPushButton::clicked, this, [this] { pages_->setCurrentIndex(2); });
    connect(activity, &QPushButton::clicked, this, [this] { pages_->setCurrentIndex(3); });
    connect(network, &QPushButton::clicked, this, [this] { pages_->setCurrentIndex(5); });
    connect(view_all, &QPushButton::clicked, this, [this] { pages_->setCurrentIndex(3); });
    connect(open_network, &QPushButton::clicked, this, [this] { pages_->setCurrentIndex(5); });
    return page;
}

QWidget* MainWindow::build_send_page() {
    QVBoxLayout* body{};
    auto* page = make_page(QStringLiteral("Send RVC"),
                           QStringLiteral("Sign a payment locally. Nothing is sent until you confirm."), &body);

    auto* columns = new QHBoxLayout;
    columns->setSpacing(14);
    QVBoxLayout* form_body{};
    auto* form = card(&form_body);
    form_body->addWidget(label(QStringLiteral("PAYMENT DETAILS"), QStringLiteral("cardTitle")));

    form_body->addWidget(label(QStringLiteral("Destination"), QStringLiteral("muted")));
    auto* destination_row = new QHBoxLayout;
    destination_row->setSpacing(8);
    send_to_ = new QLineEdit;
    send_to_->setObjectName(QStringLiteral("monoInput"));
    send_to_->setPlaceholderText(QStringLiteral("RVC address or revocoin: payment link"));
    send_book_ = new QComboBox;
    send_book_->setMinimumWidth(180);
    send_book_->setToolTip(QStringLiteral("Choose a saved contact"));
    destination_row->addWidget(send_to_, 1);
    destination_row->addWidget(send_book_);
    form_body->addLayout(destination_row);

    form_body->addWidget(label(QStringLiteral("Amount"), QStringLiteral("muted")));
    auto* amount_row = new QHBoxLayout;
    amount_row->setSpacing(8);
    send_amount_ = new QLineEdit;
    send_amount_->setPlaceholderText(QStringLiteral("0.00000000"));
    auto* max_button = button(QStringLiteral("Max"), QStringLiteral("ghost"));
    amount_row->addWidget(send_amount_, 1);
    amount_row->addWidget(max_button);
    form_body->addLayout(amount_row);

    form_body->addWidget(label(QStringLiteral("Network fee"), QStringLiteral("muted")));
    send_fee_ = new QLineEdit(QString::fromStdString(revocoin::format_amount(DEFAULT_FEE)));
    form_body->addWidget(send_fee_);
    form_body->addWidget(label(QStringLiteral("Node"), QStringLiteral("muted")));
    send_node_ = new QComboBox;
    send_node_->setObjectName(QStringLiteral("sendNode"));
    send_node_->setToolTip(QStringLiteral("The peer that receives this transaction. Writable nodes and public "
                                          "relays accept signed transactions; read-only explorers cannot. "
                                          "Sending never requires mining."));
    form_body->addWidget(send_node_);
    send_available_ = label(QStringLiteral("Spendable: —"), QStringLiteral("fine"));
    send_available_->setWordWrap(true);
    form_body->addWidget(send_available_);
    form_body->addSpacing(4);
    send_button_ = button(QStringLiteral("Review and send"), QStringLiteral("primary"));
    form_body->addWidget(send_button_);

    auto* warning = new QFrame;
    warning->setObjectName(QStringLiteral("notice"));
    auto* warning_layout = new QVBoxLayout(warning);
    warning_layout->setContentsMargins(13, 11, 13, 11);
    warning_layout->addWidget(wrapping_label(
        QStringLiteral("Payments are irreversible. Check the address before signing; a block confirms the "
                       "transaction and a fee goes to the miner. Until a miner includes a payment in a block it "
                       "stays pending, and its inputs stay locked out of Spendable."),
        QStringLiteral("fine")));
    form_body->addWidget(warning);
    send_status_ = wrapping_label(QStringLiteral("No payment sent yet."), QStringLiteral("muted"));
    send_status_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    form_body->addWidget(send_status_);
    form_body->addStretch();
    columns->addWidget(form, 3);

    QVBoxLayout* summary_body{};
    auto* summary = card(&summary_body);
    summary_body->addWidget(label(QStringLiteral("PAYMENT SUMMARY"), QStringLiteral("cardTitle")));
    send_summary_ = wrapping_label(QStringLiteral("Enter a destination and amount."), QStringLiteral("muted"));
    send_summary_->setTextFormat(Qt::RichText);
    send_summary_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    summary_body->addWidget(send_summary_);
    summary_body->addSpacing(8);
    summary_body->addWidget(wrapping_label(
        QStringLiteral("Your wallet signs with the key on this computer. The transaction enters the local "
                       "mempool and is broadcast only to the node selected above. One payment can move at most "
                       "the amount shown as Max one payment above, because of the 100,000-byte transaction limit."),
        QStringLiteral("fine")));
    summary_body->addStretch();
    columns->addWidget(summary, 2);
    body->addLayout(columns, 1);

    connect(send_to_, &QLineEdit::textChanged, this, [this] { update_send_summary(); });
    connect(send_amount_, &QLineEdit::textChanged, this, [this] { update_send_summary(); });
    connect(send_fee_, &QLineEdit::textChanged, this, [this] { update_send_summary(); });
    connect(send_node_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int index) {
        if (index < 0 || send_node_->itemData(index).toString().isEmpty()) return;
        send_node_touched_ = true;
        update_send_summary();
    });
    connect(send_button_, &QPushButton::clicked, this, [this] { send_payment(); });
    connect(max_button, &QPushButton::clicked, this, [this] {
        if (!wallet_ready()) return;
        if (node_view_active()) {
            statusBar()->showMessage(QStringLiteral("Use the node chain before spending"), 4000);
            return;
        }
        try {
            const auto fee = revocoin::parse_fee(send_fee_->text().toStdString());
            const auto max_total = max_transaction_total_on(view_chain());
            const auto amount = std::max<std::int64_t>(0, max_total - fee);
            if (amount <= 0) {
                statusBar()->showMessage(max_total <= 0
                                             ? QStringLiteral("No spendable RVC available yet")
                                             : QStringLiteral("The spendable amount does not cover the network fee"),
                                         5000);
                return;
            }
            send_amount_->setText(QString::fromStdString(revocoin::format_amount(amount)));
        } catch (const std::exception&) {
            send_fee_->setFocus();
        }
    });
    connect(send_book_, QOverload<int>::of(&QComboBox::activated), this, [this](int index) {
        const auto address = send_book_->itemData(index).toString();
        if (!address.isEmpty()) send_to_->setText(address);
    });
    return page;
}

QWidget* MainWindow::build_receive_page() {
    QVBoxLayout* body{};
    auto* page = make_page(QStringLiteral("Receive RVC"),
                           QStringLiteral("Share an address or a payment request with the sender."), &body);

    auto* columns = new QHBoxLayout;
    columns->setSpacing(14);

    QVBoxLayout* address_body{};
    auto* address_card = card(&address_body);
    address_body->addWidget(label(QStringLiteral("YOUR RECEIVE ADDRESS"), QStringLiteral("cardTitle")));
    receive_address_ = new QLineEdit;
    receive_address_->setReadOnly(true);
    receive_address_->setObjectName(QStringLiteral("monoInput"));
    address_body->addWidget(receive_address_);
    auto* address_actions = new QHBoxLayout;
    address_actions->setSpacing(8);
    copy_receive_address_ = button(QStringLiteral("Copy address"), QStringLiteral("primary"));
    new_receive_ = button(QStringLiteral("New address"), QStringLiteral("ghost"));
    new_receive_->setToolTip(QStringLiteral("Derive the next address in the HD receive chain"));
    address_actions->addWidget(copy_receive_address_);
    address_actions->addWidget(new_receive_);
    address_actions->addStretch();
    address_body->addLayout(address_actions);
    address_body->addWidget(wrapping_label(
        QStringLiteral("Each HD address is derived from the same seed. Back up the seed once and every "
                       "address remains recoverable."),
        QStringLiteral("fine")));
    addresses_table_ = table({QStringLiteral("#"), QStringLiteral("Address"), QStringLiteral("Balance"),
                              QStringLiteral("Status")});
    addresses_table_->setMinimumHeight(210);
    set_column_widths(addresses_table_, {40, 200, 160, 90});
    addresses_table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    address_body->addWidget(addresses_table_, 1);
    columns->addWidget(address_card, 3);

    QVBoxLayout* request_body{};
    auto* request = card(&request_body);
    request_body->addWidget(label(QStringLiteral("PAYMENT REQUEST"), QStringLiteral("cardTitle")));
    request_body->addWidget(wrapping_label(
        QStringLiteral("Create a link the sender can paste into their wallet. Amount is optional."),
        QStringLiteral("muted")));
    request_body->addWidget(label(QStringLiteral("Amount (RVC)"), QStringLiteral("fine")));
    receive_amount_ = new QLineEdit;
    receive_amount_->setPlaceholderText(QStringLiteral("0.00000000"));
    request_body->addWidget(receive_amount_);
    request_body->addWidget(label(QStringLiteral("Label"), QStringLiteral("fine")));
    receive_label_ = new QLineEdit;
    receive_label_->setPlaceholderText(QStringLiteral("e.g. Coffee"));
    request_body->addWidget(receive_label_);
    request_body->addWidget(label(QStringLiteral("Request link"), QStringLiteral("fine")));
    receive_uri_ = new QLineEdit;
    receive_uri_->setReadOnly(true);
    receive_uri_->setObjectName(QStringLiteral("monoInput"));
    request_body->addWidget(receive_uri_);
    copy_uri_ = button(QStringLiteral("Copy payment request"), QStringLiteral("primary"));
    request_body->addWidget(copy_uri_);
    request_body->addWidget(wrapping_label(
        QStringLiteral("Payment requests are plain links. No server, account, or email address is involved."),
        QStringLiteral("fine")));
    request_body->addStretch();
    columns->addWidget(request, 2);
    body->addLayout(columns, 1);

    connect(copy_receive_address_, &QPushButton::clicked, this, [this] {
        QApplication::clipboard()->setText(receive_address_->text());
        statusBar()->showMessage(QStringLiteral("Receive address copied"), 2500);
    });
    connect(new_receive_, &QPushButton::clicked, this, [this] { new_receive_address(); });
    connect(receive_amount_, &QLineEdit::textChanged, this, [this] { update_receive_uri(); });
    connect(receive_label_, &QLineEdit::textChanged, this, [this] { update_receive_uri(); });
    connect(copy_uri_, &QPushButton::clicked, this, [this] { copy_payment_request(); });
    return page;
}

QWidget* MainWindow::build_activity_page() {
    QVBoxLayout* body{};
    QHBoxLayout* header{};
    auto* page = make_page(QStringLiteral("Activity"),
                           QStringLiteral("Wallet transactions from the chain this wallet is showing."), &body, &header);
    auto* export_button = button(QStringLiteral("Export CSV"), QStringLiteral("ghost"));
    header->addWidget(export_button);

    auto* filters = new QHBoxLayout;
    filters->setSpacing(10);
    activity_filter_ = new QComboBox;
    activity_filter_->addItems({QStringLiteral("All activity"), QStringLiteral("Received"),
                                QStringLiteral("Sent"), QStringLiteral("Mining")});
    activity_search_ = new QLineEdit;
    activity_search_->setPlaceholderText(QStringLiteral("Filter by address or transaction ID"));
    activity_search_->setClearButtonEnabled(true);
    activity_summary_ = label(QStringLiteral("No activity yet"), QStringLiteral("muted"));
    filters->addWidget(activity_filter_);
    filters->addWidget(activity_search_, 1);
    filters->addWidget(activity_summary_);
    body->addLayout(filters);

    QVBoxLayout* table_body{};
    auto* table_card = card(&table_body);
    activity_table_ = table({QStringLiteral("Time"), QStringLiteral("Type"), QStringLiteral("Address"),
                             QStringLiteral("Amount"), QStringLiteral("Status"),
                             QStringLiteral("Confirmations")});
    set_column_widths(activity_table_, {150, 110, 240, 170, 110, 110});
    activity_table_->horizontalHeader()->setStretchLastSection(false);
    activity_table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    activity_table_->setMinimumHeight(320);
    table_body->addWidget(activity_table_, 1);
    body->addWidget(table_card, 1);

    connect(export_button, &QPushButton::clicked, this, [this] { export_activity(); });
    connect(activity_filter_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int) { filter_activity(); });
    connect(activity_search_, &QLineEdit::textChanged, this, [this] { filter_activity(); });
    connect(activity_table_, &QTableWidget::cellDoubleClicked, this,
            [this](int row, int) { show_activity_details(row); });
    return page;
}

QWidget* MainWindow::build_address_book_page() {
    QVBoxLayout* body{};
    QHBoxLayout* header{};
    auto* page = make_page(QStringLiteral("Address book"),
                           QStringLiteral("Local labels for addresses you use often."), &body, &header);
    auto* add = button(QStringLiteral("＋  Add contact"), QStringLiteral("primary"));
    header->addWidget(add);

    QVBoxLayout* table_body{};
    auto* table_card = card(&table_body);
    contacts_empty_ = wrapping_label(
        QStringLiteral("No contacts yet. Add a contact to give an address a friendly local label."),
        QStringLiteral("fine"));
    table_body->addWidget(contacts_empty_);
    contacts_table_ = table({QStringLiteral("Label"), QStringLiteral("Address")});
    contacts_table_->setColumnWidth(0, 220);
    contacts_table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    contacts_table_->setMinimumHeight(280);
    table_body->addWidget(contacts_table_, 1);
    auto* actions = new QHBoxLayout;
    actions->setSpacing(8);
    edit_contact_ = button(QStringLiteral("Edit"), QStringLiteral("ghost"));
    remove_contact_ = button(QStringLiteral("Remove"), QStringLiteral("danger"));
    copy_contact_ = button(QStringLiteral("Copy address"), QStringLiteral("ghost"));
    actions->addWidget(edit_contact_);
    actions->addWidget(remove_contact_);
    actions->addWidget(copy_contact_);
    actions->addStretch();
    table_body->addLayout(actions);
    table_body->addWidget(wrapping_label(
        QStringLiteral("The address book is stored in a local JSON file. It is not shared with peers and "
                       "it is not part of the blockchain."),
        QStringLiteral("fine")));
    body->addWidget(table_card, 1);

    const auto add_contact = [this] {
        ContactDialog dialog(this, QString(), QString());
        if (dialog.exec() != QDialog::Accepted) return;
        contacts_.push_back({dialog.label_value(), dialog.address_value()});
        save_contacts();
        refresh_contacts();
        statusBar()->showMessage(QStringLiteral("Contact saved"), 2500);
    };
    connect(add, &QPushButton::clicked, this, add_contact);
    connect(edit_contact_, &QPushButton::clicked, this, [this] {
        const auto row = contacts_table_->currentRow();
        if (row < 0 || row >= contacts_.size()) return;
        ContactDialog dialog(this, contacts_[row].label, contacts_[row].address);
        if (dialog.exec() != QDialog::Accepted) return;
        contacts_[row] = {dialog.label_value(), dialog.address_value()};
        save_contacts();
        refresh_contacts();
        statusBar()->showMessage(QStringLiteral("Contact updated"), 2500);
    });
    connect(remove_contact_, &QPushButton::clicked, this, [this] {
        const auto row = contacts_table_->currentRow();
        if (row < 0 || row >= contacts_.size()) return;
        if (QMessageBox::question(this, QStringLiteral("Remove contact"),
                                  QStringLiteral("Remove \"%1\" from the address book?").arg(contacts_[row].label)) !=
            QMessageBox::Yes)
            return;
        contacts_.removeAt(row);
        save_contacts();
        refresh_contacts();
        statusBar()->showMessage(QStringLiteral("Contact removed"), 2500);
    });
    connect(copy_contact_, &QPushButton::clicked, this, [this] {
        const auto row = contacts_table_->currentRow();
        if (row < 0 || row >= contacts_.size()) return;
        QApplication::clipboard()->setText(contacts_[row].address);
        statusBar()->showMessage(QStringLiteral("Contact address copied"), 2500);
    });
    connect(contacts_table_, &QTableWidget::itemSelectionChanged, this, [this] {
        const auto selected = contacts_table_->currentRow() >= 0;
        edit_contact_->setEnabled(selected);
        remove_contact_->setEnabled(selected);
        copy_contact_->setEnabled(selected);
    });
    edit_contact_->setEnabled(false);
    remove_contact_->setEnabled(false);
    copy_contact_->setEnabled(false);
    return page;
}

QWidget* MainWindow::build_network_page() {
    QVBoxLayout* body{};
    QHBoxLayout* header{};
    auto* page = make_page(QStringLiteral("Network"),
                           QStringLiteral("Sync with relays you choose. This wallet never accepts inbound connections."),
                           &body, &header);
    sync_button_ = button(QStringLiteral("Sync now"), QStringLiteral("primary"));
    check_button_ = button(QStringLiteral("Check peers"), QStringLiteral("ghost"));
    header->addWidget(check_button_);
    header->addWidget(sync_button_);

    auto* columns = new QHBoxLayout;
    columns->setSpacing(14);
    QVBoxLayout* peers_body{};
    auto* peers_card = card(&peers_body);
    peers_body->addWidget(label(QStringLiteral("PEERS"), QStringLiteral("cardTitle")));
    peers_body->addWidget(wrapping_label(
        QStringLiteral("Add the base URL of a public relay or a trusted writable node. The wallet only makes "
                       "outbound HTTP requests."),
        QStringLiteral("fine")));
    peers_table_ = table({QStringLiteral("Peer"), QStringLiteral("Height"), QStringLiteral("Mode"),
                          QStringLiteral("Status")});
    set_column_widths(peers_table_, {260, 80, 100, 150});
    peers_table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    peers_table_->setMinimumHeight(190);
    peers_body->addWidget(peers_table_, 1);
    auto* add_row = new QHBoxLayout;
    add_row->setSpacing(8);
    peer_input_ = new QLineEdit;
    peer_input_->setPlaceholderText(QStringLiteral("https://relay.example.com or http://127.0.0.1:28447"));
    auto* add_peer_button = button(QStringLiteral("Add"), QStringLiteral("ghost"));
    add_row->addWidget(peer_input_, 1);
    add_row->addWidget(add_peer_button);
    peers_body->addLayout(add_row);
    auto* preset_row = new QHBoxLayout;
    auto* public_relay_button = button(QStringLiteral("Use public relay"), QStringLiteral("ghost"));
    preset_row->addWidget(public_relay_button);
    preset_row->addStretch();
    peers_body->addLayout(preset_row);
    peers_body->addWidget(wrapping_label(
        QStringLiteral("One-click seed: the maintainer's public relay at desktop-b5l3vi2.tail1fad98.ts.net. "
                       "It can be offline; remove it and add another relay if you prefer."),
        QStringLiteral("fine")));
    auto* peer_actions = new QHBoxLayout;
    auto* remove_peer_button = button(QStringLiteral("Remove selected"), QStringLiteral("danger"));
    peer_actions->addWidget(remove_peer_button);
    peer_actions->addStretch();
    peers_body->addLayout(peer_actions);
    peers_body->addWidget(wrapping_label(
        QStringLiteral("Public relays accept signed transactions and finished blocks and serve chain data; they "
                       "never hold a wallet or mine on your behalf."),
        QStringLiteral("fine")));
    columns->addWidget(peers_card, 3);

    QVBoxLayout* node_body{};
    auto* node_card = card(&node_body);
    node_body->addWidget(label(QStringLiteral("LOCAL NODE"), QStringLiteral("cardTitle")));
    node_summary_ = wrapping_label(QString(), QStringLiteral("muted"));
    node_body->addWidget(node_summary_);
    node_relation_label_ = wrapping_label(QString(), QStringLiteral("fine"));
    node_relation_label_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    node_body->addWidget(node_relation_label_);
    auto* follow_row = new QHBoxLayout;
    follow_node_button_ = button(QStringLiteral("Use node chain"), QStringLiteral("primary"));
    follow_node_button_->setToolTip(
        QStringLiteral("Back up the local chain file, then switch this wallet to the node's chain"));
    follow_node_button_->setVisible(false);
    follow_row->addWidget(follow_node_button_);
    follow_row->addStretch();
    node_body->addLayout(follow_row);
    node_info_ = new QPlainTextEdit;
    node_info_->setReadOnly(true);
    node_info_->setObjectName(QStringLiteral("terminal"));
    node_info_->setMinimumHeight(190);
    node_body->addWidget(node_info_, 1);
    columns->addWidget(node_card, 2);
    body->addLayout(columns, 1);

    QVBoxLayout* miner_body{};
    auto* miner = card(&miner_body);
    miner_body->addWidget(label(QStringLiteral("LOCAL MINER"), QStringLiteral("cardTitle")));
    miner_body->addWidget(wrapping_label(
        QStringLiteral("RevoCoin's proof-of-work is intentionally easy. Mining here is for testing the chain "
                       "and maturing coinbase rewards; it does not create a market price."),
        QStringLiteral("fine")));
    auto* miner_actions = new QHBoxLayout;
    mine_one_ = button(QStringLiteral("Mine 1 block"), QStringLiteral("ghost"));
    mine_hundred_ = button(QStringLiteral("Mine 100 blocks"), QStringLiteral("ghost"));
    mine_stop_ = button(QStringLiteral("Stop mining"), QStringLiteral("danger"));
    mine_stop_->setVisible(false);
    miner_actions->addWidget(mine_one_);
    miner_actions->addWidget(mine_hundred_);
    miner_actions->addWidget(mine_stop_);
    miner_actions->addStretch();
    miner_body->addLayout(miner_actions);
    mine_progress_ = wrapping_label(QString(), QStringLiteral("fine"));
    mine_progress_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    mine_progress_->setVisible(false);
    miner_body->addWidget(mine_progress_);
    body->addWidget(miner);

    connect(sync_button_, &QPushButton::clicked, this, [this] { sync_peers(true); });
    connect(check_button_, &QPushButton::clicked, this, [this] { check_peers(); });
    connect(add_peer_button, &QPushButton::clicked, this, [this] { add_peer(); });
    connect(public_relay_button, &QPushButton::clicked, this, [this] {
        peer_input_->setText(QString::fromUtf8(PUBLIC_RELAY));
        add_peer();
    });
    connect(peer_input_, &QLineEdit::returnPressed, this, [this] { add_peer(); });
    connect(remove_peer_button, &QPushButton::clicked, this, [this] { remove_peer(); });
    connect(follow_node_button_, &QPushButton::clicked, this, [this] { adopt_node_chain(); });
    connect(mine_one_, &QPushButton::clicked, this, [this] { mine_blocks(1); });
    connect(mine_hundred_, &QPushButton::clicked, this, [this] { mine_blocks(100); });
    connect(mine_stop_, &QPushButton::clicked, this, [this] { stop_mining(); });
    return page;
}

QWidget* MainWindow::build_settings_page() {
    QVBoxLayout* body{};
    auto* page = make_page(QStringLiteral("Settings"),
                           QStringLiteral("Wallet backup, price feed, and local preferences."), &body);

    auto* scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setStyleSheet(QStringLiteral("QScrollArea { background: transparent; border: none; }"));
    auto* container = new QWidget;
    auto* settings = new QVBoxLayout(container);
    settings->setContentsMargins(0, 0, 8, 0);
    settings->setSpacing(14);

    QVBoxLayout* wallet_body{};
    auto* wallet_card = card(&wallet_body);
    wallet_body->addWidget(label(QStringLiteral("WALLET"), QStringLiteral("cardTitle")));
    settings_wallet_ = wrapping_label(QString(), QStringLiteral("muted"));
    settings_wallet_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    wallet_body->addWidget(settings_wallet_);
    auto* wallet_actions = new QHBoxLayout;
    wallet_actions->setSpacing(8);
    backup_seed_ = button(QStringLiteral("Backup seed"), QStringLiteral("ghost"));
    change_passphrase_ = button(QStringLiteral("Change passphrase"), QStringLiteral("ghost"));
    auto* create = button(QStringLiteral("Create new wallet"), QStringLiteral("ghost"));
    auto* import = button(QStringLiteral("Import seed"), QStringLiteral("ghost"));
    wallet_actions->addWidget(backup_seed_);
    wallet_actions->addWidget(change_passphrase_);
    wallet_actions->addWidget(import);
    wallet_actions->addWidget(create);
    wallet_actions->addStretch();
    wallet_body->addLayout(wallet_actions);
    wallet_body->addWidget(wrapping_label(
        QStringLiteral("Creating or importing a wallet replaces the wallet file in this profile. Back up "
                       "the current seed first."),
        QStringLiteral("fine")));
    settings->addWidget(wallet_card);

    QVBoxLayout* market_body{};
    auto* market_card = card(&market_body);
    market_body->addWidget(label(QStringLiteral("MARKET PRICE FEED"), QStringLiteral("cardTitle")));
    market_body->addWidget(wrapping_label(
        QStringLiteral("Optional. The wallet reads one external JSON feed and never invents a price. "
                       "RVC has no exchange listing today, so leave this empty until a real venue exists."),
        QStringLiteral("muted")));
    feed_input_ = new QLineEdit;
    feed_input_->setPlaceholderText(QStringLiteral("https://your-feed.example.com/revocoin.json"));
    market_body->addWidget(feed_input_);
    auto* feed_actions = new QHBoxLayout;
    auto* save_feed = button(QStringLiteral("Save and refresh"), QStringLiteral("primary"));
    auto* open_guide = button(QStringLiteral("Market guide"), QStringLiteral("link"));
    feed_actions->addWidget(save_feed);
    feed_actions->addWidget(open_guide);
    feed_actions->addStretch();
    market_body->addLayout(feed_actions);
    market_body->addWidget(wrapping_label(
        QStringLiteral("Expected JSON: {\"price\":0.0123,\"currency\":\"USD\",\"change24h\":1.5,"
                       "\"volume24h\":1000,\"source\":\"Example\"}. CoinGecko-style single-coin responses "
                       "are also accepted."),
        QStringLiteral("fine")));
    settings->addWidget(market_card);

    QVBoxLayout* prefs_body{};
    auto* prefs_card = card(&prefs_body);
    prefs_body->addWidget(label(QStringLiteral("PREFERENCES & DATA"), QStringLiteral("cardTitle")));
    auto_sync_check_ = new QCheckBox(QStringLiteral("Sync with configured peers automatically every two minutes"));
    prefs_body->addWidget(auto_sync_check_);
    auto* data_actions = new QHBoxLayout;
    auto* open_folder = button(QStringLiteral("Open data folder"), QStringLiteral("ghost"));
    auto* demo = button(QStringLiteral("Open demo wallet"), QStringLiteral("ghost"));
    demo->setToolTip(QStringLiteral("Open a separate local test wallet without touching this profile"));
    data_actions->addWidget(open_folder);
    if (!demo_) data_actions->addWidget(demo);
    data_actions->addStretch();
    prefs_body->addLayout(data_actions);
    prefs_body->addWidget(wrapping_label(
        QStringLiteral("Chain: %1\nWallet: %2\nAddress book: %3").arg(chain_path_, wallet_path_, book_path_),
        QStringLiteral("fine")));
    settings->addWidget(prefs_card);

    QVBoxLayout* about_body{};
    auto* about = card(&about_body);
    about_body->addWidget(label(QStringLiteral("ABOUT"), QStringLiteral("cardTitle")));
    about_body->addWidget(wrapping_label(
        QStringLiteral("RevoCoin Wallet %1 · experimental currency\n"
                       "Separate from Bitcoin. No premine, no founder allocation, no token sale. "
                       "Proof-of-work is intentionally easy; there is no guarantee of a market, liquidity, "
                       "or any price. This software has not been audited.")
            .arg(version_text()),
        QStringLiteral("muted")));
    about_body->addWidget(wrapping_label(
        QStringLiteral("Never share your seed, private key, or wallet file. A peer can see your IP address, "
                       "so use a trusted relay or your own node."),
        QStringLiteral("fine")));
    settings->addWidget(about);
    settings->addStretch();

    scroll->setWidget(container);
    body->addWidget(scroll, 1);

    connect(backup_seed_, &QPushButton::clicked, this, [this] {
        if (hd_wallet_)
            backup_seed();
        else
            show_private_key();
    });
    connect(change_passphrase_, &QPushButton::clicked, this, [this] { change_passphrase(); });
    connect(create, &QPushButton::clicked, this, [this] { create_wallet(); });
    connect(import, &QPushButton::clicked, this, [this] { import_wallet(); });
    connect(save_feed, &QPushButton::clicked, this, [this] { save_market_url(); });
    connect(open_guide, &QPushButton::clicked, this, [] {
        QDesktopServices::openUrl(QUrl(QStringLiteral(
            "https://github.com/Coolblox/RevoCoin/blob/main/docs/MARKET.md")));
    });
    connect(open_folder, &QPushButton::clicked, this, [this] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(data_dir_));
    });
    connect(demo, &QPushButton::clicked, this, [] {
        QProcess::startDetached(QCoreApplication::applicationFilePath(), {QStringLiteral("--demo")});
    });
    connect(auto_sync_check_, &QCheckBox::toggled, this, [this](bool checked) {
        auto_sync_ = checked;
        save_preferences();
    });
    return page;
}

void MainWindow::load_preferences() {
    QSettings settings;
    peers_.clear();
    for (const auto& value : settings.value(QStringLiteral("network/peers")).toStringList()) {
        QString normalized;
        if (normalize_peer_url(value, &normalized, nullptr) &&
            !peers_.contains(normalized))
            peers_.push_back(normalized);
    }
    auto_sync_ = settings.value(QStringLiteral("network/autoSync"), true).toBool();
    market_url_ = settings.value(QStringLiteral("market/feedUrl")).toString().trimmed();
    if (!restoreGeometry(settings.value(QStringLiteral("window/geometry")).toByteArray()))
        resize(1240, 820);
}

void MainWindow::save_preferences() {
    QSettings settings;
    settings.setValue(QStringLiteral("network/peers"), peers_);
    settings.setValue(QStringLiteral("network/autoSync"), auto_sync_);
    settings.setValue(QStringLiteral("market/feedUrl"), market_url_);
}

void MainWindow::init_paths() {
    auto base = data_override_;
    if (base.isEmpty()) {
        base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        if (base.isEmpty()) base = QDir::homePath() + QStringLiteral("/.revocoin");
    }
    if (demo_) base += QStringLiteral("/demo");
    data_dir_ = base;
    QDir().mkpath(data_dir_);
    chain_path_ = data_dir_ + QStringLiteral("/revocoin-chain.dat");
    wallet_path_ = data_dir_ + QStringLiteral("/wallet.dat");
    book_path_ = data_dir_ + QStringLiteral("/addressbook.json");
}

void MainWindow::load_wallet() {
    if (!QFile::exists(wallet_path_)) return;

    try {
        if (revocoin::HdWallet::is_hd(wallet_path_.toStdString())) {
            if (!revocoin::HdWallet::is_encrypted(wallet_path_.toStdString())) {
                hd_wallet_ = revocoin::HdWallet::load(wallet_path_.toStdString());
                return;
            }
            while (!hd_wallet_) {
                bool accepted = false;
                const auto passphrase = QInputDialog::getText(
                    this, QStringLiteral("Unlock wallet"), QStringLiteral("Wallet passphrase:"),
                    QLineEdit::Password, QString(), &accepted);
                if (!accepted) break;
                try {
                    hd_wallet_ = revocoin::HdWallet::load(wallet_path_.toStdString(), passphrase.toStdString());
                    wallet_passphrase_ = passphrase;
                } catch (const std::exception& error) {
                    report_error(QStringLiteral("Could not open wallet"), QString::fromUtf8(error.what()));
                }
            }
            return;
        }
        if (!revocoin::Wallet::is_encrypted(wallet_path_.toStdString())) {
            wallet_ = revocoin::Wallet::load(wallet_path_.toStdString());
            return;
        }
        while (!wallet_) {
            bool accepted = false;
            const auto passphrase = QInputDialog::getText(
                this, QStringLiteral("Unlock wallet"), QStringLiteral("Wallet passphrase:"),
                QLineEdit::Password, QString(), &accepted);
            if (!accepted) break;
            try {
                wallet_ = revocoin::Wallet::load(wallet_path_.toStdString(), passphrase.toStdString());
                wallet_passphrase_ = passphrase;
            } catch (const std::exception& error) {
                report_error(QStringLiteral("Could not open wallet"), QString::fromUtf8(error.what()));
            }
        }
    } catch (const std::exception& error) {
        report_error(QStringLiteral("Could not load the wallet"), QString::fromUtf8(error.what()));
    }
}

void MainWindow::start_startup_job() {
    // The demo worker may extend the receive index; it gets a copy and hands
    // the updated wallet back when it finishes.
    startup_job_ = new StartupJob(demo_, chain_path_, wallet_path_, wallet_passphrase_,
                                  demo_ ? hd_wallet_ : std::nullopt);
    connect(startup_job_, &QThread::finished, this, [this] {
        if (startup_job_ != nullptr) apply_startup(startup_job_);
    });
    startup_job_->start();
}

void MainWindow::apply_startup(StartupJob* job) {
    if (job == nullptr || job != startup_job_) return;
    startup_job_ = nullptr;
    job->wait();
    const auto error = job->error;
    const auto demo_prepared = job->demo_prepared;
    auto loaded_chain = std::move(job->chain);
    auto loaded_wallet = job->wallet;
    job->deleteLater();
    if (closing_) return;

    if (!error.isEmpty()) {
        report_error(demo_ ? QStringLiteral("Could not prepare the demo wallet")
                           : QStringLiteral("Could not load the chain"),
                     error);
    }
    chain_ = std::move(loaded_chain);
    ++chain_epoch_;
    if (demo_ && demo_prepared && loaded_wallet.has_value()) hd_wallet_ = std::move(loaded_wallet);
    startup_busy_ = false;
    refresh();
    statusBar()->showMessage(demo_ ? QStringLiteral("Demo chain ready") : QStringLiteral("Local chain loaded"), 4000);
    if (!demo_ && !peers_.isEmpty() && auto_sync_) {
        QTimer::singleShot(0, this, [this] {
            if (!closing_ && !startup_busy_ && !mining_in_flight_ && !sync_in_flight_) sync_peers(false);
        });
    }
}

void MainWindow::save_state() {
    // chain_ is a placeholder until the startup worker finishes.
    if (startup_busy_) return;
    chain_.save(chain_path_.toStdString());
    if (hd_wallet_)
        hd_wallet_->save(wallet_path_.toStdString(), wallet_passphrase_.toStdString());
    else if (wallet_)
        wallet_->save(wallet_path_.toStdString(), wallet_passphrase_.toStdString());
}

void MainWindow::load_contacts() {
    contacts_.clear();
    QFile file(book_path_);
    if (!file.open(QIODevice::ReadOnly)) return;
    const auto document = QJsonDocument::fromJson(file.readAll());
    if (!document.isArray()) return;
    for (const auto& value : document.array()) {
        if (!value.isObject()) continue;
        const auto object = value.toObject();
        const auto label_text = object.value(QStringLiteral("label")).toString().trimmed();
        const auto address_text = object.value(QStringLiteral("address")).toString().trimmed();
        if (label_text.isEmpty() || !revocoin::is_valid_address(address_text.toStdString())) continue;
        contacts_.push_back({label_text, address_text});
    }
}

void MainWindow::save_contacts() {
    QJsonArray array;
    for (const auto& contact : contacts_) {
        array.append(QJsonObject{{QStringLiteral("label"), contact.label},
                                 {QStringLiteral("address"), contact.address}});
    }
    QFile file(book_path_);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        report_error(QStringLiteral("Could not save the address book"), file.errorString());
        return;
    }
    file.write(QJsonDocument(array).toJson(QJsonDocument::Indented));
}

std::string MainWindow::receive_address() const {
    if (hd_wallet_) return hd_wallet_->address(hd_wallet_->next_index());
    if (wallet_) return wallet_->address();
    return {};
}

std::int64_t MainWindow::balance_on(const revocoin::Blockchain& chain) const {
    if (hd_wallet_) return hd_wallet_->balance(chain);
    if (wallet_) return chain.balance(wallet_->address());
    return 0;
}

std::int64_t MainWindow::spendable_on(const revocoin::Blockchain& chain) const {
    if (hd_wallet_) return hd_wallet_->spendable_balance(chain);
    if (wallet_) return chain.spendable_balance(wallet_->address());
    return 0;
}

std::int64_t MainWindow::max_transaction_total_on(const revocoin::Blockchain& chain,
                                                  std::size_t payment_outputs) const {
    if (hd_wallet_) return revocoin::max_single_transaction_value(chain, *hd_wallet_, payment_outputs);
    if (wallet_) return revocoin::max_single_transaction_value(chain, wallet_->address(), payment_outputs);
    return 0;
}

QStringList MainWindow::owned_addresses() const {
    QStringList result;
    if (hd_wallet_) {
        const auto last = std::min<std::uint32_t>(hd_wallet_->next_index() + 20, 5'000);
        for (std::uint32_t index = 0; index <= last; ++index)
            result.push_back(QString::fromStdString(hd_wallet_->address(index)));
    } else if (wallet_) {
        result.push_back(QString::fromStdString(wallet_->address()));
    }
    return result;
}

QVector<MainWindow::ReceiveRow> MainWindow::receive_rows() const {
    const auto& view = view_chain();
    QVector<ReceiveRow> rows;
    if (hd_wallet_) {
        const auto current = hd_wallet_->next_index();
        std::uint32_t first = 0;
        if (current > 20) first = current - 12;
        const auto last = std::min<std::uint32_t>(current + 6, 5'000);
        for (std::uint32_t index = first; index <= last; ++index) {
            const auto address = hd_wallet_->address(index);
            rows.push_back({index, QString::fromStdString(address), view.balance(address), index < current});
        }
    } else if (wallet_) {
        const auto address = wallet_->address();
        rows.push_back({0, QString::fromStdString(address), view.balance(address), true});
    }
    return rows;
}

QVector<MainWindow::ActivityEntry> MainWindow::collect_activity() const {
    QVector<ActivityEntry> entries;
    if (!wallet_ready()) return entries;

    const auto owned = owned_addresses();
    const QSet<QString> owned_set(owned.begin(), owned.end());
    struct Previous {
        std::int64_t amount{};
        QString address;
    };
    std::map<revocoin::OutPoint, Previous> previous;
    const auto& view = view_chain();

    const auto remember = [&previous](const revocoin::SignedTransaction& transaction, const revocoin::Block& block) {
        for (std::size_t index = 0; index < transaction.outputs.size(); ++index) {
            const auto& output = transaction.outputs[index];
            previous[{transaction.id(), static_cast<std::uint32_t>(index)}] = {
                output.amount, QString::fromStdString(revocoin::encode_address(output.pubkey_hash))};
        }
    };
    for (const auto& block : view.chain())
        for (const auto& transaction : block.transactions) remember(transaction, block);

    const auto classify = [&](const revocoin::SignedTransaction& transaction, const revocoin::Block* block,
                              bool pending) -> std::optional<ActivityEntry> {
        std::int64_t inputs_total = 0;
        std::int64_t outputs_total = 0;
        std::int64_t received = 0;
        std::int64_t spent_ours = 0;
        bool spends_ours = false;
        QString sender;
        QSet<QString> recipients;

        if (transaction.is_coinbase()) {
            for (const auto& output : transaction.outputs) {
                outputs_total += output.amount;
                const auto address = QString::fromStdString(revocoin::encode_address(output.pubkey_hash));
                if (owned_set.contains(address)) received += output.amount;
            }
            if (received <= 0) return std::nullopt;
            ActivityEntry entry;
            entry.kind = QStringLiteral("Mining");
            entry.address = QStringLiteral("Block reward");
            entry.txid = QString::fromStdString(revocoin::hash_to_string(transaction.id()));
            entry.amount = received;
            entry.height = block != nullptr ? block->height : 0;
            entry.confirmations = block != nullptr ? view.height() - block->height + 1 : 0;
            entry.timestamp = block != nullptr ? block->header.timestamp
                                               : static_cast<std::uint32_t>(QDateTime::currentSecsSinceEpoch());
            entry.time = time_text(entry.timestamp);
            entry.pending = pending;
            return entry;
        }

        for (const auto& input : transaction.inputs) {
            const auto found = previous.find(input.previous_output);
            if (found == previous.end()) continue;
            inputs_total += found->second.amount;
            if (owned_set.contains(found->second.address)) {
                spends_ours = true;
                spent_ours += found->second.amount;
            }
            if (sender.isEmpty() && !input.public_key.empty())
                sender = QString::fromStdString(revocoin::encode_address(
                    revocoin::hash160(input.public_key)));
        }
        for (const auto& output : transaction.outputs) {
            outputs_total += output.amount;
            const auto address = QString::fromStdString(revocoin::encode_address(output.pubkey_hash));
            if (owned_set.contains(address)) received += output.amount;
            else recipients.insert(address);
        }

        ActivityEntry entry;
        entry.txid = QString::fromStdString(revocoin::hash_to_string(transaction.id()));
        entry.height = block != nullptr ? block->height : 0;
        entry.confirmations = block != nullptr ? view.height() - block->height + 1 : 0;
        entry.timestamp = block != nullptr ? block->header.timestamp
                                           : static_cast<std::uint32_t>(QDateTime::currentSecsSinceEpoch());
        entry.time = time_text(entry.timestamp);
        entry.pending = pending;

        if (spends_ours) {
            const auto sent = std::max<std::int64_t>(0, outputs_total - received);
            entry.fee = std::max<std::int64_t>(0, inputs_total - outputs_total);
            if (sent == 0) {
                entry.kind = QStringLiteral("Self-transfer");
                entry.address = QStringLiteral("Own wallet");
                entry.amount = 0;
            } else {
                entry.kind = QStringLiteral("Sent");
                entry.amount = sent;
                if (recipients.size() == 1)
                    entry.address = *recipients.begin();
                else
                    entry.address = QStringLiteral("%1 recipients").arg(recipients.size());
            }
            return entry;
        }

        if (received > 0) {
            entry.kind = QStringLiteral("Received");
            entry.amount = received;
            entry.address = sender.isEmpty() ? QStringLiteral("Unknown sender") : sender;
            return entry;
        }
        return std::nullopt;
    };

    for (const auto& block : view.chain())
        for (const auto& transaction : block.transactions) {
            if (auto entry = classify(transaction, &block, false)) entries.push_back(std::move(*entry));
        }
    for (const auto& [txid, transaction] : view.mempool()) {
        (void)txid;
        if (auto entry = classify(transaction, nullptr, true)) entries.push_back(std::move(*entry));
    }

    std::sort(entries.begin(), entries.end(), [](const ActivityEntry& left, const ActivityEntry& right) {
        if (left.pending != right.pending) return left.pending;
        if (left.height != right.height) return left.height > right.height;
        return left.timestamp > right.timestamp;
    });
    return entries;
}

void MainWindow::refresh_activity() {
    activity_ = collect_activity();
    const auto pending = std::count_if(activity_.begin(), activity_.end(),
                                       [](const ActivityEntry& entry) { return entry.pending; });
    activity_summary_->setText(QStringLiteral("%1 entries · %2 pending")
                                   .arg(activity_.size())
                                   .arg(pending));
    filter_activity();

    recent_table_->clearSpans();
    recent_table_->setRowCount(0);
    if (activity_.isEmpty()) {
        recent_table_->setRowCount(1);
        auto* item = new QTableWidgetItem(
            wallet_ready() ? QStringLiteral("No wallet activity yet. Mine a block or receive a payment.")
                           : QStringLiteral("Create a wallet to start using RevoCoin."));
        item->setForeground(QColor(QStringLiteral("#71829e")));
        recent_table_->setItem(0, 0, item);
        recent_table_->setSpan(0, 0, 1, recent_table_->columnCount());
        return;
    }
    const auto count = std::min<int>(4, static_cast<int>(activity_.size()));
    recent_table_->setRowCount(count);
    for (int row = 0; row < count; ++row) {
        const auto& entry = activity_[row];
        auto* time = new QTableWidgetItem(compact_time_text(entry.timestamp));
        time->setData(Qt::UserRole, row);
        recent_table_->setItem(row, 0, time);
        recent_table_->setItem(row, 1, new QTableWidgetItem(entry.kind));
        const auto prefix = entry.kind == QStringLiteral("Sent") ? QStringLiteral("−")
                            : entry.kind == QStringLiteral("Received") || entry.kind == QStringLiteral("Mining")
                                ? QStringLiteral("+")
                                : QString();
        auto* amount = new QTableWidgetItem(prefix + rvc(entry.amount));
        amount->setForeground(QColor(entry.kind == QStringLiteral("Sent") ? QStringLiteral("#ff8b8b")
                                     : entry.kind == QStringLiteral("Self-transfer") ? QStringLiteral("#93a5c2")
                                                                                     : QStringLiteral("#5fe0ad")));
        recent_table_->setItem(row, 2, amount);
        recent_table_->setItem(row, 3, new QTableWidgetItem(short_text(entry.address, 8)));
        auto* status = new QTableWidgetItem(entry.pending ? QStringLiteral("Pending") : QStringLiteral("Confirmed"));
        status->setForeground(QColor(entry.pending ? QStringLiteral("#ffb347") : QStringLiteral("#5fe0ad")));
        recent_table_->setItem(row, 4, status);
    }
}

void MainWindow::filter_activity() {
    if (activity_table_ == nullptr) return;
    const auto filter = activity_filter_->currentText();
    const auto search = activity_search_->text().trimmed().toLower();
    activity_table_->setRowCount(0);
    int visible = 0;
    for (int index = 0; index < activity_.size(); ++index) {
        const auto& entry = activity_[index];
        if (filter == QStringLiteral("Received") && entry.kind != QStringLiteral("Received")) continue;
        if (filter == QStringLiteral("Sent") && entry.kind != QStringLiteral("Sent")) continue;
        if (filter == QStringLiteral("Mining") && entry.kind != QStringLiteral("Mining")) continue;
        if (!search.isEmpty() && !entry.address.toLower().contains(search) &&
            !entry.txid.toLower().contains(search) && !entry.kind.toLower().contains(search))
            continue;

        const auto row = activity_table_->rowCount();
        activity_table_->insertRow(row);
        auto* time = new QTableWidgetItem(entry.time);
        time->setData(Qt::UserRole, index);
        activity_table_->setItem(row, 0, time);
        activity_table_->setItem(row, 1, new QTableWidgetItem(entry.kind));
        activity_table_->setItem(row, 2, new QTableWidgetItem(short_text(entry.address, 12)));
        const auto prefix = entry.kind == QStringLiteral("Sent") ? QStringLiteral("−")
                            : entry.kind == QStringLiteral("Received") || entry.kind == QStringLiteral("Mining")
                                ? QStringLiteral("+")
                                : QString();
        auto* amount = new QTableWidgetItem(prefix + rvc(entry.amount));
        amount->setForeground(QColor(entry.kind == QStringLiteral("Sent") ? QStringLiteral("#ff8b8b")
                                     : entry.kind == QStringLiteral("Self-transfer") ? QStringLiteral("#93a5c2")
                                                                                     : QStringLiteral("#5fe0ad")));
        activity_table_->setItem(row, 3, amount);
        auto* status = new QTableWidgetItem(entry.pending ? QStringLiteral("Pending") : QStringLiteral("Confirmed"));
        status->setForeground(QColor(entry.pending ? QStringLiteral("#ffb347") : QStringLiteral("#5fe0ad")));
        activity_table_->setItem(row, 4, status);
        activity_table_->setItem(row, 5, new QTableWidgetItem(QString::number(entry.confirmations)));
        ++visible;
    }
    if (activity_.isEmpty()) {
        activity_summary_->setText(QStringLiteral("No activity yet"));
    } else if (visible == 0) {
        activity_summary_->setText(QStringLiteral("No entries match this filter"));
    } else {
        const auto pending = std::count_if(activity_.begin(), activity_.end(),
                                           [](const ActivityEntry& entry) { return entry.pending; });
        activity_summary_->setText(QStringLiteral("%1 shown · %2 total · %3 pending")
                                       .arg(visible)
                                       .arg(activity_.size())
                                       .arg(pending));
    }
}

std::optional<MainWindow::ActivityEntry> MainWindow::activity_at(int row) const {
    if (row < 0 || row >= activity_table_->rowCount()) return std::nullopt;
    const auto* item = activity_table_->item(row, 0);
    if (item == nullptr) return std::nullopt;
    const auto index = item->data(Qt::UserRole).toInt();
    if (index < 0 || index >= activity_.size()) return std::nullopt;
    return activity_[index];
}

void MainWindow::show_activity_details(int row) {
    const auto entry = activity_at(row);
    if (!entry.has_value()) return;

    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("Transaction details"));
    dialog.setMinimumWidth(680);
    auto* layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(24, 22, 24, 20);
    layout->setSpacing(12);
    auto* title = label(QStringLiteral("%1 · %2").arg(entry->kind, rvc(entry->amount)),
                        QStringLiteral("pageTitle"));
    layout->addWidget(title);

    auto* form = new QFormLayout;
    form->setSpacing(10);
    form->addRow(QStringLiteral("Status"),
                 wrapping_label(entry->pending ? QStringLiteral("Pending in mempool — not confirmed; inputs locked out of Spendable")
                                               : QStringLiteral("Confirmed"),
                                QStringLiteral("muted")));
    form->addRow(QStringLiteral("Time"), wrapping_label(entry->time, QStringLiteral("muted")));
    form->addRow(QStringLiteral("Block"),
                 wrapping_label(entry->pending ? QStringLiteral("Not mined yet")
                                               : QStringLiteral("%1 · %2 confirmation(s)")
                                                     .arg(entry->height)
                                                     .arg(entry->confirmations),
                                QStringLiteral("muted")));
    form->addRow(QStringLiteral("Direction"), wrapping_label(entry->kind, QStringLiteral("muted")));
    form->addRow(QStringLiteral("Address"),
                 wrapping_label(short_text(entry->address, 22), QStringLiteral("mono")));
    if (entry->fee > 0)
        form->addRow(QStringLiteral("Fee"), wrapping_label(rvc(entry->fee), QStringLiteral("muted")));
    layout->addLayout(form);

    layout->addWidget(label(QStringLiteral("Transaction ID"), QStringLiteral("fine")));
    auto* txid = new QLineEdit(entry->txid);
    txid->setReadOnly(true);
    txid->setObjectName(QStringLiteral("monoInput"));
    txid->setCursorPosition(0);
    layout->addWidget(txid);

    auto* actions = new QHBoxLayout;
    auto* copy = button(QStringLiteral("Copy transaction ID"), QStringLiteral("ghost"));
    connect(copy, &QPushButton::clicked, &dialog, [entry] {
        QApplication::clipboard()->setText(entry->txid);
    });
    actions->addWidget(copy);
    actions->addStretch();
    auto* close = button(QStringLiteral("Close"), QStringLiteral("primary"));
    connect(close, &QPushButton::clicked, &dialog, &QDialog::accept);
    actions->addWidget(close);
    layout->addLayout(actions);
    dialog.exec();
}

void MainWindow::export_activity() {
    if (activity_.isEmpty()) {
        show_info(QStringLiteral("Nothing to export"), QStringLiteral("There is no wallet activity to export yet."));
        return;
    }
    const auto path = QFileDialog::getSaveFileName(
        this, QStringLiteral("Export activity"), QDir::homePath() + QStringLiteral("/revocoin-activity.csv"),
        QStringLiteral("CSV files (*.csv)"));
    if (path.isEmpty()) return;
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        report_error(QStringLiteral("Could not write the file"), file.errorString());
        return;
    }
    QTextStream stream(&file);
    stream.setEncoding(QStringConverter::Utf8);
    stream << "date,type,address,amount_rvc,fee_rvc,status,confirmations,block,txid\n";
    for (const auto& entry : activity_) {
        const auto date = QDateTime::fromSecsSinceEpoch(static_cast<qint64>(entry.timestamp)).toString(Qt::ISODate);
        stream << csv_field(date) << ',' << csv_field(entry.kind) << ',' << csv_field(entry.address) << ','
               << csv_field(QString::fromStdString(revocoin::format_amount(entry.amount))) << ','
               << csv_field(QString::fromStdString(revocoin::format_amount(entry.fee))) << ','
               << csv_field(entry.pending ? QStringLiteral("pending") : QStringLiteral("confirmed")) << ','
               << entry.confirmations << ',' << entry.height << ',' << csv_field(entry.txid) << '\n';
    }
    statusBar()->showMessage(QStringLiteral("Exported %1 entries").arg(activity_.size()), 4000);
}

void MainWindow::refresh_receive_page() {
    if (!wallet_ready()) {
        receive_address_->clear();
        receive_address_->setPlaceholderText(QStringLiteral("Create a wallet to generate an address"));
        addresses_table_->setRowCount(0);
        receive_uri_->clear();
        copy_receive_address_->setEnabled(false);
        new_receive_->setEnabled(false);
        copy_uri_->setEnabled(false);
        return;
    }
    const auto address = QString::fromStdString(receive_address());
    receive_address_->setText(address);
    copy_receive_address_->setEnabled(true);
    new_receive_->setEnabled(hd_wallet_.has_value());

    const auto rows = receive_rows();
    addresses_table_->setRowCount(0);
    for (const auto& row : rows) {
        const auto index = addresses_table_->rowCount();
        addresses_table_->insertRow(index);
        addresses_table_->setItem(index, 0, new QTableWidgetItem(QString::number(row.index)));
        auto* address_item = new QTableWidgetItem(short_text(row.address, 13));
        address_item->setToolTip(row.address);
        addresses_table_->setItem(index, 1, address_item);
        addresses_table_->setItem(index, 2, new QTableWidgetItem(rvc(row.balance)));
        QString status;
        if (hd_wallet_ && row.index == hd_wallet_->next_index())
            status = QStringLiteral("Current");
        else if (row.used)
            status = QStringLiteral("Used");
        else
            status = QStringLiteral("Unused");
        auto* status_item = new QTableWidgetItem(status);
        status_item->setForeground(QColor(status == QStringLiteral("Current") ? QStringLiteral("#ffb347")
                                           : status == QStringLiteral("Used") ? QStringLiteral("#93a5c2")
                                                                             : QStringLiteral("#5fe0ad")));
        addresses_table_->setItem(index, 3, status_item);
    }
    update_receive_uri();
}

void MainWindow::refresh_contacts() {
    if (contacts_table_ == nullptr) return;
    const QSignalBlocker blocker(contacts_table_);
    contacts_table_->setRowCount(0);
    for (const auto& contact : contacts_) {
        const auto row = contacts_table_->rowCount();
        contacts_table_->insertRow(row);
        contacts_table_->setItem(row, 0, new QTableWidgetItem(contact.label));
        auto* address = new QTableWidgetItem(short_text(contact.address, 16));
        address->setToolTip(contact.address);
        contacts_table_->setItem(row, 1, address);
    }
    contacts_table_->clearSelection();
    edit_contact_->setEnabled(false);
    remove_contact_->setEnabled(false);
    copy_contact_->setEnabled(false);
    if (contacts_empty_ != nullptr) contacts_empty_->setVisible(contacts_.isEmpty());

    if (send_book_ == nullptr) return;
    const QSignalBlocker combo_blocker(send_book_);
    send_book_->clear();
    send_book_->addItem(QStringLiteral("Address book…"), QString());
    for (const auto& contact : contacts_)
        send_book_->addItem(QStringLiteral("%1 — %2").arg(contact.label, short_text(contact.address, 7)),
                            contact.address);
}

void MainWindow::refresh_network() {
    if (node_info_ == nullptr) return;
    if (startup_busy_) {
        // chain_ is still a placeholder while the startup worker reads the
        // chain file; do not present genesis numbers as wallet state.
        node_summary_->setText(demo_ ? QStringLiteral("Preparing the demo local test chain…")
                                     : QStringLiteral("Loading the wallet chain…"));
        node_relation_label_->setText(
            QStringLiteral("Reading the chain file on a background thread. The window is already usable and "
                           "will update when loading finishes."));
        node_relation_label_->setStyleSheet(QString());
        follow_node_button_->setVisible(false);
        follow_node_button_->setEnabled(false);
        if (sync_button_ != nullptr) sync_button_->setEnabled(false);
        if (check_button_ != nullptr) check_button_->setEnabled(false);
        node_info_->setPlainText(QStringLiteral("Loading…\n\nChain file:    %1\nWallet file:   %2")
                                     .arg(chain_path_, wallet_path_));
        peers_table_->setRowCount(0);
        peers_table_->setEnabled(false);
        mine_one_->setEnabled(false);
        mine_hundred_->setEnabled(false);
        mine_one_->setToolTip(QStringLiteral("Loading the wallet chain…"));
        mine_hundred_->setToolTip(QStringLiteral("Loading the wallet chain…"));
        if (mine_stop_ != nullptr) mine_stop_->setVisible(false);
        if (mine_progress_ != nullptr) mine_progress_->setVisible(false);
        return;
    }
    peers_table_->setEnabled(true);
    const auto relation = node_relation();
    const auto viewing_node = node_view_active();
    const auto source = node_source_.isEmpty() ? QStringLiteral("the peer") : node_source_;

    QString summary;
    if (demo_) {
        summary = QStringLiteral("Demo local test chain · network sync disabled");
    } else if (viewing_node) {
        summary = QStringLiteral("Showing the node chain at height %1 · source %2")
                      .arg(node_chain_->height())
                      .arg(source);
    } else {
        summary = QStringLiteral("Local writable chain · %1 peer(s) configured").arg(peers_.size());
    }
    node_summary_->setText(summary);

    QString relation_text;
    if (demo_) {
        relation_text = QStringLiteral(
            "Demo mode runs on its own local test chain and never syncs with peers, so demo coins are not "
            "network coins.");
    } else if (!node_chain_.has_value()) {
        relation_text = peers_.isEmpty()
                            ? QStringLiteral("No peers configured. This page shows the local chain only.")
                            : QStringLiteral("Not synced with a peer yet. Click Sync now to compare with the node.");
    } else {
        switch (relation) {
            case NodeRelation::Same:
                relation_text = QStringLiteral("Local chain matches the node at height %1.")
                                    .arg(node_chain_->height());
                break;
            case NodeRelation::LocalAhead:
                relation_text = QStringLiteral(
                    "Local chain is ahead of the node (local height %1, node height %2). Mined blocks are "
                    "broadcast to the node.")
                                    .arg(chain_.height())
                                    .arg(node_chain_->height());
                break;
            case NodeRelation::LocalBehind:
                relation_text = QStringLiteral(
                    "Local chain (height %1, %2) is behind the node (height %3, %4). This wallet is showing the "
                    "node chain instead of the older local chain.")
                                    .arg(chain_.height())
                                    .arg(rvc(balance_on(chain_)))
                                    .arg(node_chain_->height())
                                    .arg(rvc(balance_on(*node_chain_)));
                break;
            case NodeRelation::Fork: {
                const auto divergence = first_divergence(chain_, *node_chain_);
                relation_text = QStringLiteral(
                    "Local chain (height %1, %2) diverged from the node at block %3, so its coins are not on the "
                    "node. This wallet is showing the node chain (height %4, %5). Use the node chain to switch; "
                    "the local chain file is backed up first.")
                                    .arg(chain_.height())
                                    .arg(rvc(balance_on(chain_)))
                                    .arg(divergence.has_value() ? QString::number(*divergence) : QStringLiteral("?"))
                                    .arg(node_chain_->height())
                                    .arg(rvc(balance_on(*node_chain_)));
                break;
            }
            case NodeRelation::Checking:
                relation_text = QStringLiteral("Waiting for the first sync result.");
                break;
        }
    }
    node_relation_label_->setText(relation_text);
    node_relation_label_->setStyleSheet(viewing_node ? QStringLiteral("color: #ffb347;") : QString());

    follow_node_button_->setVisible(viewing_node && !demo_);
    follow_node_button_->setEnabled(viewing_node && !demo_ && !mining_in_flight_ && !sync_in_flight_);
    if (sync_button_ != nullptr) sync_button_->setEnabled(!sync_in_flight_ && !mining_in_flight_);
    if (check_button_ != nullptr) check_button_->setEnabled(!sync_in_flight_ && !mining_in_flight_);

    QString info;
    info += QStringLiteral("Chain file:    %1\n").arg(chain_path_);
    info += QStringLiteral("Wallet file:   %1\n").arg(wallet_path_);
    info += QStringLiteral("Wallet type:   %1\n\n")
                .arg(hd_wallet_ ? QStringLiteral("HD (rotating receive chain)")
                                : wallet_ ? QStringLiteral("single-key") : QStringLiteral("none"));
    if (demo_) {
        info += QStringLiteral("NODE CHAIN     network sync disabled in demo mode\n\n");
    } else if (node_chain_.has_value()) {
        info += QStringLiteral("NODE CHAIN     %1\n").arg(node_source_);
        info += QStringLiteral("Height:        %1\n").arg(node_chain_->height());
        info += QStringLiteral("Best block:    %1\n")
                    .arg(QString::fromStdString(revocoin::hash_to_string(node_chain_->tip().hash())));
        info += QStringLiteral("UTXOs:         %1\n").arg(static_cast<qulonglong>(node_chain_->utxos().size()));
        info += QStringLiteral("Unspent total: %1\n").arg(rvc(node_chain_->total_unspent()));
        info += QStringLiteral("Mempool:       %1 transaction(s)\n\n")
                    .arg(static_cast<qulonglong>(node_chain_->mempool().size()));
    } else {
        info += QStringLiteral("NODE CHAIN     not synced yet\n\n");
    }

    QString relation_short;
    switch (relation) {
        case NodeRelation::Same:
            relation_short = QStringLiteral("matches node");
            break;
        case NodeRelation::LocalAhead:
            relation_short = QStringLiteral("ahead of node");
            break;
        case NodeRelation::LocalBehind:
            relation_short = QStringLiteral("behind node");
            break;
        case NodeRelation::Fork: {
            const auto divergence = first_divergence(chain_, *node_chain_);
            relation_short = divergence.has_value()
                                 ? QStringLiteral("differs from node at block %1").arg(*divergence)
                                 : QStringLiteral("differs from node");
            break;
        }
        case NodeRelation::Checking:
            relation_short = demo_ ? QStringLiteral("demo chain") : QStringLiteral("not compared yet");
            break;
    }
    info += QStringLiteral("LOCAL CHAIN    %1\n").arg(relation_short);
    info += QStringLiteral("Height:        %1\n").arg(chain_.height());
    info += QStringLiteral("Best block:    %1\n")
                .arg(QString::fromStdString(revocoin::hash_to_string(chain_.tip().hash())));
    info += QStringLiteral("UTXOs:         %1\n").arg(static_cast<qulonglong>(chain_.utxos().size()));
    info += QStringLiteral("Unspent total: %1\n").arg(rvc(chain_.total_unspent()));
    info += QStringLiteral("Mempool:       %1 transaction(s)\n")
                .arg(static_cast<qulonglong>(chain_.mempool().size()));
    info += QStringLiteral("Next bits:     0x%1\n").arg(chain_.next_bits(), 8, 16, QChar('0'));
    info += QStringLiteral("Genesis:       %1\n")
                .arg(QString::fromStdString(revocoin::hash_to_string(revocoin::Blockchain::genesis_hash())));
    info += QStringLiteral("Peers:         %1 configured, outbound only\n").arg(peers_.size());
    node_info_->setPlainText(info);

    peers_table_->setRowCount(0);
    for (const auto& peer : peers_) {
        const auto row = peers_table_->rowCount();
        peers_table_->insertRow(row);
        auto* peer_item = new QTableWidgetItem(peer);
        peer_item->setToolTip(peer);
        peers_table_->setItem(row, 0, peer_item);
        peers_table_->setItem(row, 1, new QTableWidgetItem(
            peer_heights_.contains(peer) ? QString::number(peer_heights_.value(peer)) : QStringLiteral("—")));
        peers_table_->setItem(row, 2, new QTableWidgetItem(peer_modes_.value(peer, QStringLiteral("—"))));
        auto* state = new QTableWidgetItem(peer_states_.value(peer, QStringLiteral("Not checked")));
        state->setForeground(QColor(peer_states_.value(peer) == QStringLiteral("Online")
                                        ? QStringLiteral("#5fe0ad")
                                        : peer_states_.value(peer) == QStringLiteral("Offline")
                                              ? QStringLiteral("#ff8b8b")
                                              : QStringLiteral("#93a5c2")));
        peers_table_->setItem(row, 3, state);
    }

    const auto ready = wallet_ready() && !viewing_node && !mining_in_flight_;
    mine_one_->setEnabled(ready);
    mine_hundred_->setEnabled(ready);
    QString mine_tip;
    if (viewing_node) {
        mine_tip = QStringLiteral("Use the node chain first: local blocks would build on a different branch");
    } else if (demo_ || peers_.isEmpty()) {
        mine_tip = QStringLiteral("Mine on the local chain");
    } else {
        mine_tip = QStringLiteral(
            "Mine on the peer's latest block, include pending payments, and submit the finished block");
    }
    mine_one_->setToolTip(mine_tip);
    mine_hundred_->setToolTip(mine_tip);
    if (mine_stop_ != nullptr) {
        mine_stop_->setVisible(mining_in_flight_);
        mine_stop_->setEnabled(mining_in_flight_ && !mining_cancelled_);
    }
    if (mine_progress_ != nullptr) mine_progress_->setVisible(mining_in_flight_);
}

void MainWindow::refresh_settings() {
    if (settings_wallet_ == nullptr) return;
    if (!wallet_ready()) {
        settings_wallet_->setText(
            QStringLiteral("No wallet in this profile. Create one or import a seed to receive RVC.\n"
                           "Wallet file: %1")
                .arg(wallet_path_));
        backup_seed_->setEnabled(false);
        change_passphrase_->setEnabled(false);
    } else {
        const auto address = QString::fromStdString(receive_address());
        settings_wallet_->setText(
            QStringLiteral("%1 · %2\nReceive address: %3\nWallet file: %4")
                .arg(hd_wallet_ ? QStringLiteral("HD wallet") : QStringLiteral("Single-key wallet"),
                     wallet_passphrase_.isEmpty() ? QStringLiteral("unencrypted")
                                                  : QStringLiteral("passphrase-encrypted"),
                     address, wallet_path_));
        backup_seed_->setEnabled(true);
        backup_seed_->setText(hd_wallet_ ? QStringLiteral("Backup seed")
                                         : QStringLiteral("Backup private key"));
        change_passphrase_->setEnabled(true);
    }
    if (auto_sync_check_ != nullptr) {
        const QSignalBlocker blocker(auto_sync_check_);
        auto_sync_check_->setChecked(auto_sync_);
    }
    if (feed_input_ != nullptr && !feed_input_->hasFocus()) feed_input_->setText(market_url_);
}

MainWindow::NodeRelation MainWindow::node_relation() const {
    if (demo_ || !node_chain_.has_value()) return NodeRelation::Checking;
    if (chain_.tip().hash() == node_chain_->tip().hash()) return NodeRelation::Same;
    if (compare_chain_work(chain_.chain_work(), node_chain_->chain_work()) < 0) return NodeRelation::LocalBehind;
    // The local chain claims at least as much work as the node's best chain.
    // It only extends the node's chain when the local block at the node's
    // height is the node's tip; otherwise the two chains have diverged.
    if (node_chain_->height() <= chain_.height() &&
        chain_.chain()[node_chain_->height()].hash() == node_chain_->tip().hash())
        return NodeRelation::LocalAhead;
    return NodeRelation::Fork;
}

bool MainWindow::node_view_active() const {
    if (demo_ || !node_chain_.has_value()) return false;
    const auto relation = node_relation();
    return relation == NodeRelation::Fork || relation == NodeRelation::LocalBehind;
}

const revocoin::Blockchain& MainWindow::view_chain() const {
    return node_view_active() ? *node_chain_ : chain_;
}

bool MainWindow::chain_matches_node() const {
    return node_chain_.has_value() && chain_.tip().hash() == node_chain_->tip().hash();
}

void MainWindow::refresh() {
    if (startup_busy_) {
        if (onboarding_ != nullptr) onboarding_->setVisible(!wallet_ready());
        balance_->setText(QStringLiteral("…"));
        if (balance_source_ != nullptr) balance_source_->clear();
        spendable_->setText(QStringLiteral("…"));
        pending_->setText(QStringLiteral("…"));
        fiat_->setText(QStringLiteral("Loading wallet…"));
        height_->setText(QStringLiteral("…"));
        peers_stat_->setText(demo_ ? QStringLiteral("Off") : QString::number(peers_.size()));
        sync_label_->setText(QStringLiteral("Loading…"));
        sidebar_detail_->setText(demo_ ? QStringLiteral("Demo · preparing local chain…")
                                       : QStringLiteral("Loading chain file…"));
        sidebar_connection_->setText(demo_ ? QStringLiteral("● Preparing demo chain…")
                                           : QStringLiteral("● Loading wallet…"));
        sidebar_connection_->setStyleSheet(QString());
        if (fork_notice_ != nullptr) fork_notice_->setVisible(false);
        overview_status_->setText(QStringLiteral("Loading the wallet chain from disk on a background thread…"));
        refresh_receive_page();
        refresh_network();
        refresh_contacts();
        refresh_settings();
        refresh_market_labels();
        refresh_send_nodes();
        return;
    }
    refresh_activity();
    if (onboarding_ != nullptr) onboarding_->setVisible(!wallet_ready());
    apply_balance_and_price();

    const auto relation = node_relation();
    const auto viewing_node = node_view_active();
    const auto& view = view_chain();
    height_->setText(QString::number(view.height()));
    peers_stat_->setText(demo_ ? QStringLiteral("Off") : QString::number(peers_.size()));
    sync_label_->setText(QStringLiteral("Last sync — ") + last_sync_text_);
    sidebar_detail_->setText(demo_ ? QStringLiteral("Demo · network sync disabled")
                                   : peers_.isEmpty()
                                         ? QStringLiteral("No peers configured")
                                         : QStringLiteral("%1 peer(s) · last sync %2")
                                               .arg(peers_.size())
                                               .arg(last_sync_text_));
    if (demo_) {
        sidebar_connection_->setText(QStringLiteral("● Local demo chain"));
        sidebar_connection_->setStyleSheet(QString());
    } else if (peers_.isEmpty()) {
        sidebar_connection_->setText(QStringLiteral("● Local chain"));
        sidebar_connection_->setStyleSheet(QString());
    } else if (viewing_node) {
        sidebar_connection_->setText(QStringLiteral("● Node view · height %1").arg(view.height()));
        sidebar_connection_->setStyleSheet(QStringLiteral("color: #ffb347;"));
    } else if (relation == NodeRelation::Same || relation == NodeRelation::LocalAhead) {
        sidebar_connection_->setText(QStringLiteral("● Synced · height %1").arg(chain_.height()));
        sidebar_connection_->setStyleSheet(QStringLiteral("color: #5fe0ad;"));
    } else {
        sidebar_connection_->setText(QStringLiteral("● Syncing…"));
        sidebar_connection_->setStyleSheet(QStringLiteral("color: #ffb347;"));
    }

    // Overview notice when the wallet displays the node chain instead of a
    // forked or stale local chain.
    if (fork_notice_ != nullptr) {
        const auto show_notice = viewing_node && !demo_ && node_chain_.has_value();
        fork_notice_->setVisible(show_notice);
        if (show_notice && fork_notice_text_ != nullptr) {
            if (relation == NodeRelation::Fork) {
                const auto divergence = first_divergence(chain_, *node_chain_);
                fork_notice_text_->setText(QStringLiteral(
                    "Showing the node chain (height %4, balance %5). Your local chain (height %1, balance %2) "
                    "diverged at block %3, so its coins are not on the node. Sync keeps the local fork; nothing "
                    "is deleted. The button backs up the local chain file and switches to the node.")
                                               .arg(chain_.height())
                                               .arg(rvc(balance_on(chain_)))
                                               .arg(divergence.has_value() ? QStringLiteral("%1").arg(*divergence)
                                                                           : QStringLiteral("?"))
                                               .arg(node_chain_->height())
                                               .arg(rvc(balance_on(*node_chain_))));
            } else {
                fork_notice_text_->setText(QStringLiteral(
                    "Showing the node chain (height %3, balance %4). Your local chain (height %1, balance %2) "
                    "is behind. The button backs up the local chain file and switches to the node.")
                                               .arg(chain_.height())
                                               .arg(rvc(balance_on(chain_)))
                                               .arg(node_chain_->height())
                                               .arg(rvc(balance_on(*node_chain_))));
            }
        }
    }

    QString feed;
    if (market_url_.isEmpty()) feed = QStringLiteral("Not configured");
    else if (quote_.has_value()) feed = QStringLiteral("%1 feed · %2").arg(
        QString::fromStdString(quote_->currency),
        quote_->source.empty() ? QUrl(market_url_).host() : QString::fromStdString(quote_->source));
    else if (!market_error_.isEmpty()) feed = QStringLiteral("Unavailable");
    else feed = QStringLiteral("Connecting…");

    QString sync_line;
    if (demo_) {
        sync_line = QStringLiteral("Demo local test chain (network sync disabled)");
    } else if (!node_chain_.has_value()) {
        sync_line = peers_.isEmpty() ? QStringLiteral("Local chain only (no peers configured)")
                                     : QStringLiteral("Not synced with a peer yet");
    } else if (relation == NodeRelation::Fork) {
        const auto divergence = first_divergence(chain_, *node_chain_);
        sync_line = QStringLiteral("Showing node chain at height %1 (local chain at %2 differs at block %3)")
                        .arg(node_chain_->height())
                        .arg(chain_.height())
                        .arg(divergence.has_value() ? QString::number(*divergence) : QStringLiteral("?"));
    } else if (relation == NodeRelation::LocalBehind) {
        sync_line = QStringLiteral("Showing node chain at height %1 (local chain at %2 is behind)")
                        .arg(node_chain_->height())
                        .arg(chain_.height());
    } else if (relation == NodeRelation::LocalAhead) {
        sync_line = QStringLiteral("Local chain ahead of node (local %1, node %2)")
                        .arg(chain_.height())
                        .arg(node_chain_->height());
    } else if (relation == NodeRelation::Same) {
        sync_line = QStringLiteral("Local chain matches node at height %1").arg(node_chain_->height());
    } else {
        sync_line = QStringLiteral("Waiting for the first sync result");
    }
    overview_status_->setText(QStringLiteral("Chain height      %1%2\n%3\nPeers configured  %4\nLast sync         %5\n"
                                             "Price feed        %6")
                                  .arg(view.height())
                                  .arg(viewing_node ? QStringLiteral(" (node)") : QString())
                                  .arg(sync_line)
                                  .arg(demo_ ? QStringLiteral("Off (demo)") : QString::number(peers_.size()))
                                  .arg(last_sync_text_, feed));

    refresh_receive_page();
    refresh_network();
    refresh_contacts();
    refresh_settings();
    refresh_market_labels();
    refresh_send_nodes();
}

void MainWindow::apply_balance_and_price() {
    const auto relation = node_relation();
    const auto viewing_node = node_view_active();
    if (!wallet_ready()) {
        balance_->setText(QStringLiteral("0.00000000 RVC"));
        spendable_->setText(QStringLiteral("0.00000000 RVC"));
        pending_->setText(QStringLiteral("0 tx"));
        fiat_->setText(QStringLiteral("No market price yet"));
        address_->clear();
        address_->setPlaceholderText(QStringLiteral("Create a wallet to generate an address"));
        copy_address_->setEnabled(false);
        send_available_->setText(QStringLiteral("Spendable: create a wallet first"));
        if (balance_source_ != nullptr) {
            balance_source_->setText(demo_ ? QStringLiteral("Demo local test chain · not connected to the RVC network")
                                           : QStringLiteral("Local chain · no wallet yet"));
            balance_source_->setStyleSheet(QString());
        }
        return;
    }
    // Display only the coins of the chain this wallet is showing: the node's
    // best chain when the local chain is forked or behind, otherwise local.
    const auto& view = view_chain();
    const auto balance = balance_on(view);
    const auto spendable = spendable_on(view);
    const auto max_total = max_transaction_total_on(view);
    const auto locked = std::max<std::int64_t>(0, balance - spendable);
    balance_->setText(rvc(balance));
    spendable_->setText(rvc(spendable));
    const auto pending = std::count_if(activity_.begin(), activity_.end(),
                                       [](const ActivityEntry& entry) { return entry.pending; });
    pending_->setText(QStringLiteral("%1 tx").arg(pending));
    address_->setText(QString::fromStdString(receive_address()));
    copy_address_->setEnabled(true);
    {
        // Spendable excludes coins already spent by pending transactions and
        // immature coinbase rewards.  A single payment is additionally capped
        // by the number of inputs that fit in the 100,000-byte transaction.
        QString text = QStringLiteral("Spendable%1: %2 · Max one payment: %3 (incl. fee)")
                           .arg(viewing_node ? QStringLiteral(" on node chain") : QString(),
                                rvc(spendable), rvc(max_total));
        if (locked > 0) {
            text += QStringLiteral("\nLocked: %1 (pending payments or immature coinbase rewards)")
                        .arg(rvc(locked));
        }
        send_available_->setText(text);
    }

    if (balance_source_ != nullptr) {
        QString source_text;
        if (demo_) {
            source_text = QStringLiteral("Demo local test chain · not connected to the RVC network");
        } else if (viewing_node) {
            if (relation == NodeRelation::Fork)
                source_text = QStringLiteral("Node view · showing coins from the node at height %1. Local chain "
                                             "(%2) differs and is not shown.")
                                  .arg(node_chain_->height())
                                  .arg(chain_.height());
            else
                source_text = QStringLiteral("Node view · showing coins from the node at height %1. Local chain "
                                             "(%2) is behind and is not shown.")
                                  .arg(node_chain_->height())
                                  .arg(chain_.height());
        } else if (node_chain_.has_value() && relation == NodeRelation::Same) {
            source_text = QStringLiteral("Local chain · synced with node at height %1").arg(node_chain_->height());
        } else if (node_chain_.has_value() && relation == NodeRelation::LocalAhead) {
            source_text = QStringLiteral("Local chain · ahead of node (node at height %1)").arg(node_chain_->height());
        } else if (peers_.isEmpty()) {
            source_text = QStringLiteral("Local chain · no peers configured");
        } else {
            source_text = QStringLiteral("Local chain · not synced with a peer yet");
        }
        balance_source_->setText(source_text);
        balance_source_->setStyleSheet(viewing_node ? QStringLiteral("color: #ffb347;") : QString());
    }

    if (quote_.has_value()) {
        const auto value = quote_->price * static_cast<double>(balance) / static_cast<double>(revocoin::COIN);
        fiat_->setText(QStringLiteral("≈ %1 at feed price")
                           .arg(fiat_text(value, QString::fromStdString(quote_->currency))));
    } else {
        fiat_->setText(QStringLiteral("No market price yet"));
    }
}

void MainWindow::refresh_market_labels() {
    if (market_price_ == nullptr) return;
    if (price_in_flight_ && !quote_.has_value()) {
        market_price_->setText(QStringLiteral("Fetching…"));
        market_change_->setText(QStringLiteral("Contacting the configured feed"));
        market_change_->setStyleSheet(QString());
        market_detail_->setText(QUrl(market_url_).host());
    } else if (quote_.has_value()) {
        market_price_->setText(price_text(quote_->price, QString::fromStdString(quote_->currency)));
        if (quote_->change_24h.has_value()) {
            const auto change = *quote_->change_24h;
            market_change_->setText(QStringLiteral("%1%2% 24h")
                                        .arg(change >= 0.0 ? QStringLiteral("+") : QString())
                                        .arg(QString::number(change, 'f', 2)));
            market_change_->setStyleSheet(change >= 0.0 ? QStringLiteral("color: #5fe0ad;")
                                                        : QStringLiteral("color: #ff8b8b;"));
        } else {
            market_change_->setText(QStringLiteral("Indicative quote"));
            market_change_->setStyleSheet(QString());
        }
        QString detail = QString::fromStdString(quote_->currency);
        if (!quote_->source.empty()) detail += QStringLiteral(" · ") + QString::fromStdString(quote_->source);
        else detail += QStringLiteral(" · ") + QUrl(market_url_).host();
        if (quote_->volume_24h.has_value())
            detail += QStringLiteral(" · 24h vol ") + QString::number(*quote_->volume_24h, 'f', 0);
        if (!quote_->updated_at.empty()) detail += QStringLiteral(" · ") + QString::fromStdString(quote_->updated_at);
        market_detail_->setText(detail);
    } else if (market_url_.isEmpty()) {
        market_price_->setText(QStringLiteral("—"));
        market_change_->setText(QStringLiteral("No venue configured"));
        market_change_->setStyleSheet(QString());
        market_detail_->setText(
            QStringLiteral("RVC has no exchange listing yet. The wallet never invents a price."));
    } else {
        market_price_->setText(QStringLiteral("Unavailable"));
        market_change_->setText(QStringLiteral("Feed error"));
        market_change_->setStyleSheet(QStringLiteral("color: #ff8b8b;"));
        market_detail_->setText(market_error_.isEmpty()
                                    ? QStringLiteral("The configured feed did not return a quote.")
                                    : short_text(market_error_, 50));
    }
    apply_balance_and_price();
}

void MainWindow::refresh_send_nodes() {
    if (send_node_ == nullptr) return;
    const QSignalBlocker blocker(send_node_);
    const auto previous = send_node_->currentData().toString();
    send_node_->clear();
    if (demo_) {
        send_node_->addItem(QStringLiteral("Demo mode — no network nodes"), QString());
        send_node_->setEnabled(false);
    } else if (peers_.isEmpty()) {
        send_node_->addItem(QStringLiteral("No nodes configured — add one on Network"), QString());
        send_node_->setEnabled(false);
    } else {
        send_node_->setEnabled(true);
        for (const auto& peer : peers_)
            send_node_->addItem(send_node_text(peer, peer_policies_.value(peer)), peer);
        QString selected;
        if (send_node_touched_ && peers_.contains(previous)) {
            selected = previous;
        } else {
            // Until the user picks a node explicitly, prefer one that accepts
            // transactions (writable first, then public relay, then any other
            // node that is not read-only). Never switch away from an explicit
            // choice.
            int best_rank = 4;
            for (const auto& peer : peers_) {
                const auto policy = peer_policies_.value(peer);
                const int rank = policy == QStringLiteral("writable")   ? 0
                                 : policy == QStringLiteral("public")   ? 1
                                 : policy == QStringLiteral("read-only") ? 3
                                                                        : 2;
                if (rank < best_rank) {
                    best_rank = rank;
                    selected = peer;
                }
            }
            if (selected.isEmpty() && peers_.contains(previous)) selected = previous;
            if (selected.isEmpty()) selected = peers_.first();
        }
        const auto index = send_node_->findData(selected);
        if (index >= 0) send_node_->setCurrentIndex(index);
    }
    update_send_summary();
}

void MainWindow::update_send_summary() {
    if (send_summary_ == nullptr) return;
    if (startup_busy_ || sync_in_flight_) {
        send_summary_->setText(startup_busy_ ? QStringLiteral("Loading the wallet chain…")
                                             : QStringLiteral("Syncing with peers… sending is available when the "
                                                              "sync finishes."));
        send_summary_->setStyleSheet(QStringLiteral("color:#8fa0bd;"));
        send_button_->setEnabled(false);
        return;
    }
    if (!wallet_ready()) {
        send_summary_->setText(QStringLiteral("Create a wallet before sending RVC."));
        send_button_->setEnabled(false);
        return;
    }
    if (mining_in_flight_) {
        send_summary_->setText(QStringLiteral("Mining in progress. Sending is available when mining finishes."));
        send_summary_->setStyleSheet(QStringLiteral("color:#ffb347;"));
        send_button_->setEnabled(false);
        return;
    }
    if (node_view_active()) {
        const auto node_height = node_chain_.has_value() ? node_chain_->height() : 0u;
        send_summary_->setText(QStringLiteral(
            "This wallet is showing the node chain at height %1 because your local chain does not match it. "
            "Open Overview and click <b>Use node chain</b> before sending, so the payment is built on the same "
            "chain the node sees.")
                                   .arg(node_height));
        send_summary_->setStyleSheet(QStringLiteral("color:#ffb347;"));
        send_button_->setEnabled(false);
        return;
    }
    send_summary_->setStyleSheet(QString());
    const auto available = spendable_on(view_chain());
    const auto max_total = max_transaction_total_on(view_chain());
    const auto destination_text = send_to_->text().trimmed();
    std::string error;
    const auto request = revocoin::parse_payment_request(destination_text.toStdString(), &error);
    std::int64_t amount = 0;
    bool amount_ok = false;
    const auto amount_text = send_amount_->text().trimmed();
    if (amount_text.isEmpty() && request.has_value() && request->amount.has_value()) {
        amount = *request->amount;
        amount_ok = true;
    } else if (!amount_text.isEmpty()) {
        try {
            amount = revocoin::parse_amount(amount_text.toStdString());
            amount_ok = amount > 0;
        } catch (const std::exception&) {
            amount_ok = false;
        }
    }
    std::int64_t fee = 0;
    bool fee_ok = true;
    try {
        fee = revocoin::parse_fee(send_fee_->text().toStdString());
    } catch (const std::exception&) {
        fee_ok = false;
    }
    const auto total = amount + fee;
    const auto valid_destination = request.has_value();
    const auto enough = total <= available;
    const auto fits_size = total <= max_total;
    const auto ready = valid_destination && amount_ok && fee_ok && enough && fits_size && total > 0;
    send_button_->setEnabled(ready && !mining_in_flight_);

    const auto muted = QStringLiteral("color:#8fa0bd;");
    QString destination = valid_destination
                              ? short_text(QString::fromStdString(request->address), 14)
                              : QStringLiteral("Enter a valid address or payment link");
    QString amount_text_display = amount_ok ? rvc(amount) : QStringLiteral("Enter a positive amount");
    QString fee_text_display = fee_ok ? rvc(fee) : QStringLiteral("Invalid fee");
    QString total_text = (amount_ok && fee_ok) ? rvc(total) : QStringLiteral("—");
    if (amount_ok && fee_ok && !enough) {
        total_text += QStringLiteral(" · exceeds spendable");
    } else if (amount_ok && fee_ok && !fits_size) {
        total_text += QStringLiteral(" · too large for one transaction (max %1 incl. fee)").arg(rvc(max_total));
    }
    QString node_display = QStringLiteral("No node configured");
    if (demo_) {
        node_display = QStringLiteral("Demo mode (local chain only)");
    } else if (send_node_ != nullptr) {
        const auto selected_node = send_node_->currentData().toString();
        if (!selected_node.isEmpty()) {
            const auto policy = peer_policies_.value(selected_node);
            node_display = short_text(selected_node, 36);
            if (policy == QStringLiteral("writable"))
                node_display += QStringLiteral(" · accepts transactions");
            else if (policy == QStringLiteral("public"))
                node_display += QStringLiteral(" · public relay: accepts transactions");
            else if (policy == QStringLiteral("read-only"))
                node_display += QStringLiteral(" · read-only: cannot send");
        }
    }
    destination = destination.toHtmlEscaped();
    node_display = node_display.toHtmlEscaped();
    send_summary_->setText(QStringLiteral(
                               "<div style='%1'>Destination</div><div style='font-size:15px;color:#e7eefc;'>%2</div>"
                               "<div style='%1;margin-top:8px;'>Amount</div><div style='font-size:15px;color:#e7eefc;'>%3</div>"
                               "<div style='%1;margin-top:8px;'>Fee</div><div style='font-size:15px;color:#e7eefc;'>%4</div>"
                               "<div style='%1;margin-top:8px;'>Total</div><div style='font-size:18px;color:#ffb347;font-weight:bold;'>%5</div>"
                               "<div style='%1;margin-top:8px;'>Node</div><div style='font-size:14px;color:#e7eefc;'>%6</div>")
                               .arg(muted, destination, amount_text_display, fee_text_display, total_text, node_display));
}

void MainWindow::update_receive_uri() {
    if (receive_uri_ == nullptr) return;
    if (!wallet_ready()) {
        receive_uri_->clear();
        receive_uri_->setPlaceholderText(QStringLiteral("Create a wallet first"));
        copy_uri_->setEnabled(false);
        return;
    }
    try {
        std::optional<std::int64_t> amount;
        const auto amount_text = receive_amount_->text().trimmed();
        if (!amount_text.isEmpty()) {
            const auto parsed = revocoin::parse_amount(amount_text.toStdString());
            if (parsed <= 0) throw std::invalid_argument("amount must be positive");
            amount = parsed;
        }
        const auto uri = revocoin::make_payment_request(
            receive_address(), amount, receive_label_->text().trimmed().toStdString());
        receive_uri_->setText(QString::fromStdString(uri));
        copy_uri_->setEnabled(true);
    } catch (const std::exception&) {
        receive_uri_->clear();
        receive_uri_->setPlaceholderText(QStringLiteral("Enter a valid positive amount"));
        copy_uri_->setEnabled(false);
    }
}

void MainWindow::copy_payment_request() {
    if (receive_uri_->text().isEmpty()) return;
    QApplication::clipboard()->setText(receive_uri_->text());
    statusBar()->showMessage(QStringLiteral("Payment request copied"), 2500);
}

void MainWindow::create_wallet() {
    if (startup_busy_) {
        statusBar()->showMessage(QStringLiteral("Still loading the wallet…"), 3000);
        return;
    }
    if (wallet_ready() &&
        QMessageBox::question(this, QStringLiteral("Replace wallet"),
                              QStringLiteral("This profile already has a wallet. Create a new one and replace the "
                                             "wallet file? Back up the current seed first; the old wallet cannot "
                                             "be recovered without it.")) != QMessageBox::Yes)
        return;

    CreateWalletDialog dialog(this);
    if (dialog.exec() != QDialog::Accepted) return;

    try {
        wallet_.reset();
        hd_wallet_.reset();
        if (dialog.hd()) {
            hd_wallet_ = revocoin::HdWallet::generate();
        } else {
            wallet_ = revocoin::Wallet::create();
        }
        wallet_passphrase_ = dialog.passphrase();
        save_state();
        refresh();
        statusBar()->showMessage(QStringLiteral("Wallet created"), 4000);
        if (hd_wallet_) {
            show_secret(this, QStringLiteral("Back up your seed"),
                        QString::fromStdString(hd_wallet_->seed_hex()),
                        QStringLiteral("This 32-byte seed recovers every address in this wallet. Write it down "
                                       "offline and never share it. Anyone who has the seed can spend your RVC."));
        }
    } catch (const std::exception& error) {
        report_error(QStringLiteral("Could not create the wallet"), QString::fromUtf8(error.what()));
    }
}

void MainWindow::import_wallet() {
    if (startup_busy_) {
        statusBar()->showMessage(QStringLiteral("Still loading the wallet…"), 3000);
        return;
    }
    if (wallet_ready() &&
        QMessageBox::question(this, QStringLiteral("Replace wallet"),
                              QStringLiteral("Importing a seed replaces the wallet file in this profile. Back up "
                                             "the current wallet first. Continue?")) != QMessageBox::Yes)
        return;

    bool accepted = false;
    const auto seed = QInputDialog::getMultiLineText(
        this, QStringLiteral("Import HD wallet"),
        QStringLiteral("Enter the 64-character hex seed:"), QString(), &accepted);
    if (!accepted) return;
    try {
        auto imported = revocoin::HdWallet::from_seed_hex(seed.trimmed().toStdString());

        bool passphrase_accepted = false;
        const auto passphrase = QInputDialog::getText(
            this, QStringLiteral("Wallet passphrase"),
            QStringLiteral("Optional passphrase for the wallet file (leave blank for unencrypted):"),
            QLineEdit::Password, QString(), &passphrase_accepted);
        if (!passphrase_accepted) return;
        if (!passphrase.isEmpty()) {
            bool confirm_accepted = false;
            const auto confirm = QInputDialog::getText(
                this, QStringLiteral("Confirm passphrase"), QStringLiteral("Repeat the passphrase:"),
                QLineEdit::Password, QString(), &confirm_accepted);
            if (!confirm_accepted) return;
            if (confirm != passphrase) {
                report_error(QStringLiteral("Passphrase mismatch"), QStringLiteral("The passphrases do not match."));
                return;
            }
        }

        wallet_.reset();
        hd_wallet_ = imported;
        wallet_passphrase_ = passphrase;
        save_state();
        refresh();
        statusBar()->showMessage(QStringLiteral("Wallet imported"), 4000);
        show_info(QStringLiteral("Wallet imported"),
                  QStringLiteral("Receive address: %1\n\nBack up the seed again and keep it offline.")
                      .arg(QString::fromStdString(hd_wallet_->default_address())));
    } catch (const std::exception& error) {
        report_error(QStringLiteral("Could not import the wallet"), QString::fromUtf8(error.what()));
    }
}

void MainWindow::change_passphrase() {
    if (startup_busy_) {
        statusBar()->showMessage(QStringLiteral("Still loading the wallet…"), 3000);
        return;
    }
    if (!wallet_ready()) return;
    if (!wallet_passphrase_.isEmpty()) {
        bool accepted = false;
        const auto current = QInputDialog::getText(
            this, QStringLiteral("Current passphrase"), QStringLiteral("Enter the current passphrase:"),
            QLineEdit::Password, QString(), &accepted);
        if (!accepted) return;
        if (current != wallet_passphrase_) {
            report_error(QStringLiteral("Wrong passphrase"), QStringLiteral("The current passphrase is not correct."));
            return;
        }
    }

    bool accepted = false;
    const auto passphrase = QInputDialog::getText(
        this, QStringLiteral("New passphrase"),
        QStringLiteral("New passphrase (leave blank to remove encryption):"),
        QLineEdit::Password, QString(), &accepted);
    if (!accepted) return;
    if (!passphrase.isEmpty()) {
        bool confirm_accepted = false;
        const auto confirm = QInputDialog::getText(
            this, QStringLiteral("Confirm passphrase"), QStringLiteral("Repeat the new passphrase:"),
            QLineEdit::Password, QString(), &confirm_accepted);
        if (!confirm_accepted) return;
        if (confirm != passphrase) {
            report_error(QStringLiteral("Passphrase mismatch"), QStringLiteral("The passphrases do not match."));
            return;
        }
    } else if (QMessageBox::question(this, QStringLiteral("Remove encryption"),
                                     QStringLiteral("Without a passphrase the wallet file is stored in "
                                                    "plaintext. Continue?")) != QMessageBox::Yes) {
        return;
    }

    try {
        wallet_passphrase_ = passphrase;
        save_state();
        refresh_settings();
        statusBar()->showMessage(passphrase.isEmpty() ? QStringLiteral("Wallet encryption removed")
                                                      : QStringLiteral("Wallet passphrase changed"),
                                 4000);
    } catch (const std::exception& error) {
        report_error(QStringLiteral("Could not save the wallet"), QString::fromUtf8(error.what()));
    }
}

void MainWindow::backup_seed() {
    if (!hd_wallet_) return;
    show_secret(this, QStringLiteral("HD wallet seed"),
                QString::fromStdString(hd_wallet_->seed_hex()),
                QStringLiteral("The seed recovers every address in this wallet. Write it down offline. "
                               "Never share it, and never type it into a website."));
}

void MainWindow::show_private_key() {
    if (!wallet_) return;
    show_secret(this, QStringLiteral("Private key"),
                QString::fromStdString(wallet_->key().secret_hex()),
                QStringLiteral("This key controls the wallet's single address. Anyone who has it can spend "
                               "the funds. Never share it."));
}

void MainWindow::new_receive_address() {
    if (startup_busy_) {
        statusBar()->showMessage(QStringLiteral("Still loading the wallet…"), 3000);
        return;
    }
    if (!hd_wallet_) {
        show_info(QStringLiteral("Single-key wallet"),
                  QStringLiteral("This wallet has one fixed address. Create an HD wallet for rotating addresses."));
        return;
    }
    try {
        const auto next = hd_wallet_->next_index();
        hd_wallet_->set_next_index(next + 1);
        save_state();
        refresh();
        statusBar()->showMessage(QStringLiteral("New receive address generated"), 3000);
    } catch (const std::exception& error) {
        report_error(QStringLiteral("Could not derive a new address"), QString::fromUtf8(error.what()));
    }
}

void MainWindow::set_mining_progress(const QString& text) {
    if (!mining_in_flight_ || mine_progress_ == nullptr) return;
    mine_progress_->setText(text);
    mine_progress_->setVisible(true);
}

void MainWindow::stop_mining() {
    if (!mining_in_flight_ || mine_job_ == nullptr) return;
    mining_cancelled_ = true;
    if (mine_cancel_) mine_cancel_->store(true);
    if (mine_progress_ != nullptr) mine_progress_->setText(QStringLiteral("Stopping mining…"));
    if (mine_stop_ != nullptr) mine_stop_->setEnabled(false);
    statusBar()->showMessage(QStringLiteral("Stopping mining…"), 3000);
}

void MainWindow::mine_blocks(int count) {
    if (startup_busy_) {
        statusBar()->showMessage(QStringLiteral("Still loading the wallet…"), 3000);
        return;
    }
    if (!wallet_ready()) {
        show_info(QStringLiteral("Create a wallet first"),
                  QStringLiteral("Mining credits the block reward to a wallet address."));
        return;
    }
    if (mining_in_flight_) {
        statusBar()->showMessage(QStringLiteral("Mining is already in progress"), 3000);
        return;
    }
    if (node_view_active()) {
        show_info(QStringLiteral("Use the node chain first"),
                  QStringLiteral("Your local chain does not match the node, so blocks mined here would build on "
                                 "a different branch. Open Overview and click \"Use node chain\" before mining."));
        return;
    }
    if (count <= 0 || closing_) return;

    const auto miner = receive_address();
    // Demo wallets and wallets without a peer mine locally.  With a peer
    // configured, mining builds on the peer's freshest tip and submits the
    // finished block, so pending local payments are confirmed instead of being
    // dropped by the next sync.
    const bool local_mode = demo_ || peers_.isEmpty();

    // Mining starts from the current chain.  Cancel any sync still running so
    // its older snapshot cannot overwrite the chain once a block is accepted.
    if (sync_in_flight_) cancel_sync_jobs();

    mining_in_flight_ = true;
    mining_cancelled_ = false;
    mine_cancel_ = std::make_shared<std::atomic<bool>>(false);
    mine_job_ = new MineJob(this, chain_, miner, count, local_mode, peers_, chain_epoch_, mine_cancel_);
    connect(mine_job_, &QThread::finished, this, [this] {
        if (mine_job_ != nullptr) finish_mining(mine_job_);
    });
    if (mine_progress_ != nullptr) {
        mine_progress_->setText(local_mode
                                    ? QStringLiteral("Mining block 1 of %1…").arg(count)
                                    : QStringLiteral("Contacting the relay for block 1 of %1…").arg(count));
    }
    refresh();
    statusBar()->showMessage(local_mode ? QStringLiteral("Mining on the local chain…")
                                         : QStringLiteral("Mining against the relay…"));
    mine_job_->start();
}

void MainWindow::finish_mining(MineJob* job) {
    if (job == nullptr || job != mine_job_) return;
    if (job->isRunning()) job->wait();
    mine_job_ = nullptr;
    auto& outcome = job->result;
    const int accepted = outcome.accepted_count;
    const int requested = outcome.requested > 0 ? outcome.requested : 1;
    const bool local_mode = outcome.local_mode;
    const bool cancelled = outcome.cancelled || mining_cancelled_;
    const bool epoch_ok = outcome.epoch == chain_epoch_;
    const QString peer = outcome.peer;
    QString error = outcome.error;
    const int pending_in_block = outcome.pending_in_block;
    const int pending_already_confirmed = outcome.pending_already_confirmed;
    const int pending_dropped = outcome.pending_dropped;
    const QStringList pending_dropped_lines = outcome.pending_dropped_lines;
    const std::uint32_t height = outcome.height;
    auto mined_chain = std::move(outcome.chain);
    job->deleteLater();

    mining_in_flight_ = false;
    mining_cancelled_ = false;
    if (mine_progress_ != nullptr) {
        mine_progress_->clear();
        mine_progress_->setVisible(false);
    }
    if (closing_) return;

    if (accepted > 0 && epoch_ok) {
        chain_ = std::move(mined_chain);
        ++chain_epoch_;
        if (!local_mode) {
            node_chain_ = chain_;
            node_source_ = peer;
            peer_heights_[peer] = chain_.height();
            peer_states_[peer] = QStringLiteral("Online");
            peer_modes_[peer] = peer_mode_text(peer_policies_.value(peer), loopback_host(QUrl(peer).host()));
            last_sync_text_ = QDateTime::currentDateTime().toString(QStringLiteral("MMM d, h:mm AP"));
            outbound_blocks_.clear();
        }
        try {
            save_state();
        } catch (const std::exception& exception) {
            const auto save_error = QString::fromUtf8(exception.what());
            if (error.isEmpty())
                error = QStringLiteral("The block was accepted by the peer, but saving the wallet failed: ") +
                        save_error;
            else
                error += QStringLiteral(" (saving the wallet also failed: ") + save_error + QStringLiteral(")");
        }
    }

    refresh();

    if (accepted > 0 && epoch_ok) {
        const bool all = accepted == requested;
        if (local_mode) {
            statusBar()->showMessage(
                QStringLiteral("Mined %1 block(s) · height %2").arg(accepted).arg(chain_.height()), 5000);
        } else {
            statusBar()->showMessage(
                QStringLiteral("Mined and submitted %1 block(s) to %2 · height %3")
                    .arg(accepted)
                    .arg(peer)
                    .arg(chain_.height()),
                7000);
            if (pending_dropped > 0) {
                send_status_->setText(
                    QStringLiteral("%1 pending payment(s) could not be included on %2's chain and were removed "
                                   "from the local mempool: %3")
                        .arg(pending_dropped)
                        .arg(peer, pending_dropped_lines.join(QStringLiteral("; "))));
                send_status_->setStyleSheet(QStringLiteral("color: #ffcf7a;"));
            } else if (pending_in_block > 0) {
                send_status_->setText(
                    QStringLiteral("%1 pending payment(s) confirmed in block #%2 accepted by %3.")
                        .arg(pending_in_block)
                        .arg(height)
                        .arg(peer));
                send_status_->setStyleSheet(QStringLiteral("color: #5fe0ad;"));
            } else if (pending_already_confirmed > 0) {
                send_status_->setText(
                    QStringLiteral("The pending payment was already confirmed on %1. The wallet now shows it "
                                   "confirmed at block #%2.")
                        .arg(peer)
                        .arg(chain_.height()));
                send_status_->setStyleSheet(QStringLiteral("color: #5fe0ad;"));
            }
        }

        const auto dropped_summary = QStringLiteral("%1 pending payment(s) could not be included on %2's chain "
                                                    "and were removed from the local mempool:\n%3")
                                         .arg(pending_dropped)
                                         .arg(peer, pending_dropped_lines.join(QStringLiteral("\n")));
        if (!all) {
            const auto pending_note =
                pending_dropped > 0
                    ? dropped_summary +
                          QStringLiteral("\n\nOther pending payments that were not confirmed remain in your local "
                                         "mempool.")
                    : QStringLiteral("Pending payments that were not confirmed remain in your local mempool.");
            report_error(QStringLiteral("Mining stopped"),
                         QStringLiteral("Mined %1 of %2 block(s) before stopping: %3\n\n%4")
                             .arg(accepted)
                             .arg(requested)
                             .arg(error.isEmpty() ? QStringLiteral("cancelled") : error, pending_note));
        } else if (!error.isEmpty()) {
            report_error(QStringLiteral("Could not save the wallet"), error);
        } else if (requested == 1 || pending_dropped > 0) {
            QString detail =
                requested == 1
                    ? QStringLiteral(
                          "The block reward needs %1 confirmations before it is spendable. Mine more blocks or "
                          "wait for the network to extend the chain.")
                          .arg(revocoin::COINBASE_MATURITY)
                    : QStringLiteral("Mined %1 block(s) to height %2.").arg(accepted).arg(chain_.height());
            if (!local_mode) {
                QString accepted_text = QStringLiteral("Block #%1 was accepted by %2.").arg(height).arg(peer);
                if (pending_dropped > 0)
                    accepted_text += QStringLiteral("\n\n") + dropped_summary;
                else if (pending_in_block > 0)
                    accepted_text += QStringLiteral("\n%1 pending payment(s) were confirmed in this block.")
                                         .arg(pending_in_block);
                else if (pending_already_confirmed > 0)
                    accepted_text += QStringLiteral("\nThe pending payment was already confirmed on %1.")
                                         .arg(peer);
                detail = accepted_text + QStringLiteral("\n\n") + detail;
            }
            show_info(requested == 1 ? QStringLiteral("Block mined") : QStringLiteral("Mining complete"), detail);
        }

        if (!local_mode) {
            // Refresh peer status after the mining pass so the node view and
            // peer heights reflect the new tip.
            QTimer::singleShot(0, this, [this] {
                if (!closing_ && !mining_in_flight_ && !sync_in_flight_) sync_peers(false);
            });
        }
    } else if (epoch_ok) {
        if (cancelled && error.isEmpty()) {
            // The user pressed Stop before a block was accepted.
            statusBar()->showMessage(QStringLiteral("Mining stopped"), 4000);
            return;
        }
        const auto message = error.isEmpty() ? QStringLiteral("Could not mine a block.") : error;
        if (!local_mode && !chain_.mempool().empty()) {
            send_status_->setText(
                QStringLiteral("Nothing was confirmed: the block was not accepted. Pending payments stay in your "
                               "local mempool. ") + message);
            send_status_->setStyleSheet(QStringLiteral("color: #ffcf7a;"));
        }
        report_error(QStringLiteral("Mining failed"),
                     message + (local_mode ? QString()
                                           : QStringLiteral("\n\nYour local chain and pending payments were not "
                                                            "changed. Check the relay and try again.")));
    }
}

void MainWindow::send_payment() {
    if (!wallet_ready() || mining_in_flight_ || startup_busy_ || sync_in_flight_ || closing_) return;
    if (node_view_active()) {
        report_error(QStringLiteral("Use the node chain first"),
                     QStringLiteral("Your local chain does not match the node. Open Overview and click "
                                    "\"Use node chain\" so payments are built on the chain the node sees."));
        return;
    }

    try {
        std::string parse_error;
        const auto request =
            revocoin::parse_payment_request(send_to_->text().trimmed().toStdString(), &parse_error);
        if (!request.has_value()) {
            report_error(QStringLiteral("Invalid destination"), QString::fromStdString(parse_error));
            return;
        }
        std::int64_t amount = 0;
        const auto amount_text = send_amount_->text().trimmed();
        if (!amount_text.isEmpty()) {
            amount = revocoin::parse_amount(amount_text.toStdString());
        } else if (request->amount.has_value()) {
            amount = *request->amount;
        }
        if (amount <= 0) {
            report_error(QStringLiteral("Invalid amount"), QStringLiteral("Enter an amount greater than zero."));
            return;
        }
        const auto fee = revocoin::parse_fee(send_fee_->text().toStdString());
        const auto total = amount + fee;
        const auto available = spendable_on(chain_);
        if (total > available) {
            report_error(QStringLiteral("Not enough spendable RVC"),
                         QStringLiteral("The payment plus fee is %1, but only %2 is spendable. Pending "
                                        "payments lock their inputs until a miner confirms them, and coinbase "
                                        "rewards need %3 confirmations.")
                             .arg(rvc(total), rvc(available))
                             .arg(revocoin::COINBASE_MATURITY));
            return;
        }
        const auto max_total = max_transaction_total_on(chain_);
        if (total > max_total) {
            report_error(QStringLiteral("Payment too large for one transaction"),
                         QStringLiteral("The payment plus fee is %1, but one transaction can move at most %2 "
                                        "with the current spendable coins (the 100,000-byte transaction limit). "
                                        "Send a smaller amount.")
                             .arg(rvc(total), rvc(max_total)));
            return;
        }

        const auto destination = QString::fromStdString(request->address);
        const auto selected_node = send_node_ != nullptr ? send_node_->currentData().toString() : QString();
        QString node_line;
        if (!selected_node.isEmpty())
            node_line = send_node_text(selected_node, peer_policies_.value(selected_node));
        else if (demo_)
            node_line = QStringLiteral("Demo mode (local test chain only)");
        else
            node_line = QStringLiteral("No node selected — payment stays in your local mempool");
        if (QMessageBox::question(
                this, QStringLiteral("Send payment"),
                QStringLiteral("Send %1 to\n%2\n\nNetwork fee: %3\nTotal: %4\nNode: %5\n\nThis cannot be reversed.")
                    .arg(rvc(amount), destination, rvc(fee), rvc(total), node_line)) != QMessageBox::Yes)
            return;

        revocoin::SignedTransaction transaction;
        if (hd_wallet_) {
            auto next = hd_wallet_->next_index();
            transaction = revocoin::create_hd_transaction(chain_, *hd_wallet_,
                                                          {{request->address, amount}}, fee, &next);
            std::string error;
            if (!chain_.submit_transaction(transaction, &error))
                throw std::runtime_error(error.empty() ? "the transaction was rejected" : error);
            hd_wallet_->set_next_index(next);
        } else {
            transaction = revocoin::create_transaction(chain_, wallet_->key(),
                                                       {{request->address, amount}}, fee);
            std::string error;
            if (!chain_.submit_transaction(transaction, &error))
                throw std::runtime_error(error.empty() ? "the transaction was rejected" : error);
        }

        save_state();
        refresh();
        const auto txid = QString::fromStdString(revocoin::hash_to_string(transaction.id()));
        send_status_->setText(QStringLiteral("Pending: transaction %1 is in the mempool and not confirmed yet. "
                                             "Its inputs are already locked out of Spendable until a miner "
                                             "includes it in a block.")
                                  .arg(short_text(txid, 12)));
        send_status_->setStyleSheet(QStringLiteral("color: #ffcf7a;"));
        send_amount_->clear();
        send_to_->clear();
        update_send_summary();
        if (selected_node.isEmpty()) {
            send_status_->setText(demo_ ? QStringLiteral("Pending: payment is in your local mempool (not confirmed). "
                                                         "Demo mode has no network nodes.")
                                        : QStringLiteral("Pending: payment is in your local mempool (not confirmed). "
                                                         "No node is configured."));
            send_status_->setStyleSheet(QStringLiteral("color: #ffcf7a;"));
            statusBar()->showMessage(QStringLiteral("No node configured; the payment stays in the local mempool"), 8000);
            return;
        }
        statusBar()->showMessage(QStringLiteral("Broadcasting transaction to %1…").arg(selected_node), 5000);
        broadcast_transaction(transaction, selected_node,
                              [this, selected_node](bool accepted, int http_status, const QString& error) {
            if (closing_) return;
            if (accepted) {
                send_status_->setText(
                    QStringLiteral("Pending, not confirmed yet: %1 accepted the payment and it is waiting in the "
                                   "mempool. Its inputs are already deducted from Spendable. It becomes Confirmed "
                                   "only after a miner includes it in a block.")
                        .arg(selected_node));
                send_status_->setStyleSheet(QStringLiteral("color: #ffcf7a;"));
                statusBar()->showMessage(
                    QStringLiteral("Transaction accepted by %1 — pending until a miner confirms it")
                        .arg(selected_node),
                    6000);
                return;
            }
            const auto policy = peer_policies_.value(selected_node);
            const auto lower_error = error.toLower();
            QString message;
            if (http_status <= 0) {
                message = QStringLiteral("Could not reach %1 (%2). Payment is in your local mempool; it was not broadcast.")
                              .arg(selected_node, error.isEmpty() ? QStringLiteral("no response") : error);
            } else if (policy == QStringLiteral("read-only") ||
                       lower_error.contains(QStringLiteral("read-only"))) {
                message = QStringLiteral("Payment is in your local mempool. %1 is read-only and does not accept transactions.")
                              .arg(selected_node);
            } else {
                message = QStringLiteral("Payment is in your local mempool. %1 rejected it: %2")
                              .arg(selected_node, error.isEmpty() ? QStringLiteral("unknown error") : error);
            }
            send_status_->setText(message);
            send_status_->setStyleSheet(QStringLiteral("color: #ffcf7a;"));
            statusBar()->showMessage(
                QStringLiteral("Transaction was not accepted by %1; the payment stays in the local mempool")
                    .arg(selected_node),
                8000);
        });
    } catch (const std::exception& error) {
        send_status_->setText(QStringLiteral("Payment failed: ") + QString::fromUtf8(error.what()));
        send_status_->setStyleSheet(QStringLiteral("color: #ff8b8b;"));
        report_error(QStringLiteral("Could not send the payment"), QString::fromUtf8(error.what()));
    }
}

void MainWindow::set_sync_busy(bool busy) {
    sync_in_flight_ = busy;
    refresh_network();
    update_send_summary();
}

void MainWindow::cancel_sync_jobs() {
    if (!sync_in_flight_) return;
    sync_interrupted_ = true;
    if (sync_cancel_) sync_cancel_->store(true);
}

void MainWindow::sync_peers(bool manual) {
    if (demo_) {
        if (manual)
            show_info(QStringLiteral("Demo mode"),
                      QStringLiteral("The demo wallet runs on its own local test chain and never syncs with the "
                                     "network. Open the regular wallet to sync with peers."));
        return;
    }
    if (startup_busy_) {
        if (manual) statusBar()->showMessage(QStringLiteral("Still loading the wallet…"), 3000);
        return;
    }
    if (mining_in_flight_) return;
    if (peers_.isEmpty()) {
        if (manual)
            show_info(QStringLiteral("No peers configured"),
                      QStringLiteral("Add a relay or node URL on the Network page. The wallet only makes "
                                     "outbound connections."));
        return;
    }
    if (sync_in_flight_ || closing_) return;

    sync_stale_ = false;
    sync_interrupted_ = false;
    sync_updated_ = false;
    sync_broadcasts_ = 0;
    sync_notes_.clear();
    sync_pending_ = static_cast<int>(peers_.size());
    sync_cancel_ = std::make_shared<std::atomic<bool>>(false);
    set_sync_busy(true);
    const auto snapshot = std::make_shared<const revocoin::Blockchain>(chain_);
    const auto epoch = chain_epoch_;
    statusBar()->showMessage(QStringLiteral("Syncing with %1 peer(s)…").arg(peers_.size()));

    for (const auto& peer : peers_) {
        auto* job = new SyncJob(peer, epoch, snapshot, sync_cancel_);
        sync_jobs_.push_back(job);
        connect(job, &QThread::finished, this, [this, job] {
            if (closing_) return;
            if (sync_jobs_.contains(job)) apply_sync_result(job);
        });
        job->start();
    }
}

void MainWindow::apply_sync_result(SyncJob* job) {
    if (job == nullptr || !sync_jobs_.contains(job)) return;
    if (job->isRunning()) job->wait();
    sync_jobs_.removeOne(job);
    sync_pending_ = static_cast<int>(sync_jobs_.size());
    auto& result = job->result;
    job->deleteLater();
    if (closing_) return;

    const auto peer = result.peer;
    if (!result.peer_mode.isEmpty()) peer_policies_[peer] = result.peer_mode;
    const auto mode = peer_mode_text(peer_policies_.value(peer), loopback_host(QUrl(peer).host()));

    if (!result.cancelled && !sync_interrupted_ && !result.protocol_error && result.ok) {
        peer_states_[peer] = QStringLiteral("Online");
        peer_modes_[peer] = mode;
        peer_heights_[peer] = result.peer_height;
        if (result.imported_blocks > 0)
            sync_notes_.push_back(QStringLiteral("%1: %2 new block(s)").arg(peer).arg(result.imported_blocks));
        if (result.updated && result.merged.has_value()) {
            const auto same_epoch = result.epoch == chain_epoch_;
            const auto more_work = !same_epoch && !mining_in_flight_ &&
                                   compare_chain_work(result.merged->chain_work(), chain_.chain_work()) > 0;
            if (same_epoch || more_work) {
                chain_ = std::move(*result.merged);
                ++chain_epoch_;
                sync_updated_ = true;
            } else {
                // Another operation replaced the chain while this result was
                // computed; discard the stale candidate and ask for a fresh
                // sync once this batch finishes.
                sync_stale_ = true;
            }
        }
        // Keep a clean snapshot of the peer's chain.  The wallet shows this
        // node view whenever the local chain is forked or behind, so it only
        // displays coins that exist on the node.
        if (result.snapshot.has_value() &&
            (!node_chain_.has_value() ||
             compare_chain_work(result.snapshot->chain_work(), node_chain_->chain_work()) > 0)) {
            node_chain_ = std::move(*result.snapshot);
            node_source_ = peer;
        }
    } else if (result.cancelled || sync_interrupted_) {
        // Cancelled so another chain operation can take over; do not report a
        // fake offline result.
    } else if (result.protocol_error) {
        peer_states_[peer] = QStringLiteral("Error");
        peer_modes_[peer] = mode;
        sync_notes_.push_back(QStringLiteral("%1: %2").arg(peer, result.error));
    } else {
        peer_states_[peer] = QStringLiteral("Offline");
        peer_modes_[peer] = mode;
        sync_notes_.push_back(QStringLiteral("%1: %2").arg(
            peer, result.error.isEmpty() ? QStringLiteral("no response") : result.error));
    }

    if (sync_jobs_.isEmpty()) finish_sync();
}

void MainWindow::finish_sync() {
    const bool interrupted = sync_interrupted_;
    const bool stale = sync_stale_;
    sync_interrupted_ = false;
    sync_stale_ = false;
    if (closing_) {
        sync_in_flight_ = false;
        return;
    }
    set_sync_busy(false);
    if (interrupted) {
        // Mining took over while this sync was in flight; it refreshes the
        // view and starts a fresh sync when it completes.
        return;
    }
    last_sync_text_ = QDateTime::currentDateTime().toString(QStringLiteral("MMM d, h:mm AP"));
    try {
        save_state();
    } catch (const std::exception& error) {
        report_error(QStringLiteral("Could not save the synced chain"), QString::fromUtf8(error.what()));
    }
    refresh();
    const auto online = std::count_if(peer_states_.begin(), peer_states_.end(),
                                      [](const QString& state) { return state == QStringLiteral("Online"); });
    const auto relation = node_relation();
    QString message;
    if (online == 0) {
        message = QStringLiteral("No peer responded");
    } else if (node_view_active() && node_chain_.has_value()) {
        if (relation == NodeRelation::Fork) {
            message = QStringLiteral("Showing node chain at height %1; local chain at height %2 differs")
                          .arg(node_chain_->height())
                          .arg(chain_.height());
        } else {
            message = QStringLiteral("Showing node chain at height %1; local chain at height %2 is behind")
                          .arg(node_chain_->height())
                          .arg(chain_.height());
        }
    } else if (sync_updated_) {
        message = QStringLiteral("Chain updated to height %1").arg(view_chain().height());
    } else {
        message = QStringLiteral("Up to date at height %1").arg(view_chain().height());
    }
    statusBar()->showMessage(message, 7000);
    if (!sync_notes_.isEmpty()) node_summary_->setToolTip(sync_notes_.join('\n'));
    if (stale) {
        QTimer::singleShot(0, this, [this] {
            if (!closing_ && !mining_in_flight_ && !sync_in_flight_ && !startup_busy_ && auto_sync_)
                sync_peers(false);
        });
    }
}

void MainWindow::adopt_node_chain() {
    if (mining_in_flight_ || sync_in_flight_ || startup_busy_ || closing_) return;
    if (demo_) {
        show_info(QStringLiteral("Demo mode"),
                  QStringLiteral("The demo wallet is a local test chain and has no node chain to adopt."));
        return;
    }
    if (!node_chain_.has_value()) {
        show_info(QStringLiteral("No node chain yet"),
                  QStringLiteral("Sync with a peer first so the wallet knows which chain the node has."));
        return;
    }
    if (chain_matches_node()) {
        show_info(QStringLiteral("Already on the node chain"),
                  QStringLiteral("Your local chain already matches the node at height %1.")
                      .arg(node_chain_->height()));
        return;
    }
    const auto relation = node_relation();
    const auto source = node_source_.isEmpty() ? QStringLiteral("the node") : node_source_;
    QString detail;
    if (relation == NodeRelation::Fork) {
        const auto divergence = first_divergence(chain_, *node_chain_);
        detail = QStringLiteral(
            "Your local chain (height %1, wallet balance %2) diverged from %3 at block %4, so its coins do not "
            "exist on the node.\n\n")
                     .arg(chain_.height())
                     .arg(rvc(balance_on(chain_)))
                     .arg(source)
                     .arg(divergence.has_value() ? QString::number(*divergence) : QStringLiteral("?"));
    } else {
        detail = QStringLiteral("Your local chain (height %1, wallet balance %2) is behind %3 (height %4).\n\n")
                     .arg(chain_.height())
                     .arg(rvc(balance_on(chain_)))
                     .arg(source)
                     .arg(node_chain_->height());
    }
    const auto target_balance = balance_on(*node_chain_);
    const auto question = detail + QStringLiteral(
        "Switch this wallet to the node chain?\n\n"
        "New chain height: %1\n"
        "Wallet balance on the node chain: %2\n"
        "The local chain file is backed up first as revocoin-chain.dat.backup-<timestamp>.\n"
        "Wallet keys are not changed; coins that exist only on the local fork will no longer be shown or "
        "spendable in this wallet.")
                             .arg(node_chain_->height())
                             .arg(rvc(target_balance));
    if (QMessageBox::question(this, QStringLiteral("Use node chain"), question,
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;

    try {
        // Persist whatever the local chain currently holds, then back up that
        // exact file before replacing it with the node's chain.
        chain_.save(chain_path_.toStdString());
        const auto stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
        auto backup_path = chain_path_ + QStringLiteral(".backup-") + stamp;
        for (int suffix = 2; QFile::exists(backup_path); ++suffix)
            backup_path = chain_path_ + QStringLiteral(".backup-") + stamp + QStringLiteral("-%1").arg(suffix);
        if (!QFile::copy(chain_path_, backup_path)) {
            report_error(QStringLiteral("Could not back up the local chain"),
                         QStringLiteral("Nothing was changed. Could not copy %1 to %2.")
                             .arg(chain_path_, backup_path));
            return;
        }
        auto adopted = *node_chain_;
        const auto previous = chain_;
        chain_ = std::move(adopted);
        ++chain_epoch_;
        try {
            chain_.save(chain_path_.toStdString());
        } catch (...) {
            chain_ = previous;
            QFile::remove(chain_path_);
            QFile::copy(backup_path, chain_path_);
            throw;
        }
        outbound_blocks_.clear();
        outbound_accepted_ = 0;
        outbound_sent_ = 0;
        refresh();
        statusBar()->showMessage(
            QStringLiteral("Using node chain at height %1 · local chain backed up").arg(chain_.height()), 7000);
        show_info(QStringLiteral("Node chain adopted"),
                  QStringLiteral("This wallet now uses the node chain at height %1.\n\nWallet balance: %2\n"
                                 "Local chain backup: %3")
                      .arg(chain_.height())
                      .arg(rvc(balance_on(chain_)))
                      .arg(backup_path));
    } catch (const std::exception& error) {
        report_error(QStringLiteral("Could not switch to the node chain"), QString::fromUtf8(error.what()));
    }
}

void MainWindow::check_peers() {
    if (mining_in_flight_ || sync_in_flight_ || startup_busy_ || closing_) return;
    if (peers_.isEmpty()) {
        show_info(QStringLiteral("No peers configured"),
                  QStringLiteral("Add a relay or node URL on the Network page first."));
        return;
    }
    auto remaining = QSharedPointer<int>::create(static_cast<int>(peers_.size()));
    statusBar()->showMessage(QStringLiteral("Checking peers…"));
    for (const auto& peer : peers_) {
        QNetworkRequest request{QUrl(peer + QStringLiteral("/status"))};
        request.setTransferTimeout(20'000);
        request.setRawHeader("Accept", "application/json");
        auto* reply = network_->get(request);
        reply->setProperty("peer", peer);
        connect(reply, &QNetworkReply::finished, this, [this, reply, remaining] {
            const auto peer = reply->property("peer").toString();
            const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const auto ok = reply->error() == QNetworkReply::NoError && status >= 200 && status < 300;
            if (ok) {
                const auto document = QJsonDocument::fromJson(reply->readAll());
                if (document.isObject()) {
                    const auto object = document.object();
                    const auto policy = peer_policy_from_status(object);
                    if (policy.isEmpty())
                        peer_policies_.remove(peer);
                    else
                        peer_policies_[peer] = policy;
                    if (object.value(QStringLiteral("height")).isDouble())
                        peer_heights_[peer] = static_cast<quint32>(object.value(QStringLiteral("height")).toDouble());
                } else {
                    peer_policies_.remove(peer);
                }
            }
            peer_states_[peer] = ok ? QStringLiteral("Online") : QStringLiteral("Offline");
            peer_modes_[peer] = peer_mode_text(peer_policies_.value(peer), loopback_host(QUrl(peer).host()));
            reply->deleteLater();
            if (--(*remaining) <= 0) {
                refresh_network();
                refresh_send_nodes();
                const auto online = std::count_if(peer_states_.begin(), peer_states_.end(),
                                                  [](const QString& state) {
                                                      return state == QStringLiteral("Online");
                                                  });
                statusBar()->showMessage(
                    QStringLiteral("%1 of %2 peer(s) responded").arg(online).arg(peers_.size()), 5000);
            }
        });
    }
}

void MainWindow::add_peer() {
    QString normalized;
    QString error;
    if (!normalize_peer_url(peer_input_->text(), &normalized, &error)) {
        report_error(QStringLiteral("Invalid peer"), error);
        return;
    }
    if (peers_.contains(normalized)) {
        show_info(QStringLiteral("Peer already added"), QStringLiteral("%1 is already in the peer list.").arg(normalized));
        return;
    }
    peers_.push_back(normalized);
    save_preferences();
    peer_input_->clear();
    refresh();
    statusBar()->showMessage(QStringLiteral("Peer added"), 3000);
    if (!demo_) check_peers();
}

void MainWindow::remove_peer() {
    const auto row = peers_table_->currentRow();
    if (row < 0 || row >= peers_.size()) return;
    const auto peer = peers_[row];
    if (QMessageBox::question(this, QStringLiteral("Remove peer"),
                              QStringLiteral("Remove %1 from the peer list?").arg(peer)) != QMessageBox::Yes)
        return;
    peers_.removeAt(row);
    peer_states_.remove(peer);
    peer_modes_.remove(peer);
    peer_policies_.remove(peer);
    peer_heights_.remove(peer);
    if (peers_.isEmpty()) {
        // Without any peer there is no node chain to compare against.
        node_chain_.reset();
        node_source_.clear();
    }
    save_preferences();
    refresh();
    statusBar()->showMessage(QStringLiteral("Peer removed"), 3000);
}

void MainWindow::queue_broadcast_blocks(const std::vector<revocoin::Block>& blocks) {
    if (blocks.empty() || peers_.isEmpty()) return;
    if (outbound_blocks_.empty() && !outbound_in_flight_) {
        outbound_accepted_ = 0;
        outbound_sent_ = 0;
    }
    outbound_blocks_.insert(outbound_blocks_.end(), blocks.begin(), blocks.end());
    if (!outbound_in_flight_) broadcast_next_queued_block();
}

void MainWindow::broadcast_next_queued_block() {
    if (peers_.isEmpty()) {
        outbound_blocks_.clear();
        outbound_in_flight_ = false;
        return;
    }
    if (outbound_blocks_.empty()) {
        outbound_in_flight_ = false;
        if (outbound_sent_ > 0) {
            statusBar()->showMessage(
                QStringLiteral("Broadcast %1 mined block(s) · accepted by %2 of %3 peer(s)")
                    .arg(outbound_sent_)
                    .arg(outbound_accepted_)
                    .arg(peers_.size()),
                7000);
            outbound_sent_ = 0;
            outbound_accepted_ = 0;
            // Ask the peers for their chain again so the wallet reflects whether
            // they accepted the blocks and picks up any competing branch.
            if (!demo_ && !sync_in_flight_ && !mining_in_flight_ && !startup_busy_) sync_peers(false);
        }
        return;
    }
    outbound_in_flight_ = true;
    const auto block = outbound_blocks_.front();
    outbound_blocks_.erase(outbound_blocks_.begin());
    const auto body = QByteArray::fromStdString(revocoin::p2p::encode_block(block));
    const int total = static_cast<int>(peers_.size());
    auto remaining = std::make_shared<int>(total);
    auto accepted = std::make_shared<int>(0);
    for (const auto& peer : peers_) {
        QNetworkRequest request{QUrl(peer + QStringLiteral("/blocks"))};
        request.setTransferTimeout(20'000);
        request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        auto* reply = network_->post(request, body);
        connect(reply, &QNetworkReply::finished, this, [this, reply, remaining, accepted] {
            const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if (reply->error() == QNetworkReply::NoError && status >= 200 && status < 300) {
                ++*accepted;
                ++outbound_accepted_;
            } else {
                ++sync_broadcasts_;
            }
            reply->deleteLater();
            if (--*remaining == 0) {
                ++outbound_sent_;
                // If no peer accepted this block, blocks on top of it cannot be
                // accepted either; stop the batch and let the sync below show
                // the node's view of the chain.
                if (*accepted == 0) outbound_blocks_.clear();
                broadcast_next_queued_block();
            }
        });
    }
}

void MainWindow::broadcast_transaction(const revocoin::SignedTransaction& transaction, const QString& peer,
                                       std::function<void(bool accepted, int http_status, const QString& error)> done) {
    if (peer.isEmpty()) {
        if (done) done(false, 0, QStringLiteral("no node selected"));
        return;
    }
    const auto body = QByteArray::fromStdString(revocoin::p2p::encode_transaction(transaction));
    QNetworkRequest request{QUrl(peer + QStringLiteral("/transactions"))};
    request.setTransferTimeout(10'000);
    request.setRawHeader("Accept", "application/json");
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    auto* reply = network_->post(request, body);
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, done = std::move(done)] {
                const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                const auto ok = reply->error() == QNetworkReply::NoError && status >= 200 && status < 300;
                QString error;
                if (!ok) {
                    ++sync_broadcasts_;
                    const auto document = QJsonDocument::fromJson(reply->readAll());
                    if (document.isObject())
                        error = document.object().value(QStringLiteral("error")).toString().trimmed();
                    if (error.isEmpty() && status > 0) error = QStringLiteral("HTTP %1").arg(status);
                    if (error.isEmpty()) error = reply->errorString();
                }
                reply->deleteLater();
                if (done) done(ok, status, error);
            });
}

void MainWindow::refresh_price() {
    if (market_url_.isEmpty()) {
        quote_.reset();
        market_error_.clear();
        price_in_flight_ = false;
        refresh_market_labels();
        return;
    }
    if (price_in_flight_) return;

    QNetworkRequest request{QUrl(market_url_)};
    request.setTransferTimeout(10'000);
    request.setRawHeader("Accept", "application/json");
    price_in_flight_ = true;
    refresh_market_labels();
    auto* reply = network_->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        price_in_flight_ = false;
        if (reply->error() != QNetworkReply::NoError) {
            quote_.reset();
            market_error_ = reply->errorString();
        } else {
            std::string error;
            const auto body = reply->readAll();
            const auto parsed = revocoin::parse_market_quote(
                std::string(body.constData(), static_cast<std::size_t>(body.size())), &error);
            if (parsed.has_value()) {
                quote_ = *parsed;
                market_error_.clear();
            } else {
                quote_.reset();
                market_error_ = QString::fromStdString(error);
            }
        }
        reply->deleteLater();
        refresh_market_labels();
        refresh_settings();
    });
}

void MainWindow::save_market_url() {
    const auto value = feed_input_->text().trimmed();
    if (!value.isEmpty()) {
        QString error;
        if (!safe_feed_url(value, &error)) {
            report_error(QStringLiteral("Invalid price feed"), error);
            return;
        }
    }
    market_url_ = value;
    save_preferences();
    quote_.reset();
    market_error_.clear();
    refresh_market_labels();
    refresh_settings();
    if (market_url_.isEmpty()) {
        statusBar()->showMessage(QStringLiteral("Price feed disabled"), 4000);
    } else {
        statusBar()->showMessage(QStringLiteral("Price feed saved"), 3000);
        refresh_price();
    }
}

void MainWindow::report_error(const QString& title, const QString& message) {
    QMessageBox::critical(this, title, message.isEmpty() ? QStringLiteral("Unknown error") : message);
}

void MainWindow::show_info(const QString& title, const QString& message) {
    QMessageBox::information(this, title, message);
}


