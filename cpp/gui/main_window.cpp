#include "main_window.hpp"

#include <QApplication>
#include <QClipboard>
#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFont>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStatusBar>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <stdexcept>

namespace {
QLabel* heading(const QString& text) {
    auto* label = new QLabel(text);
    QFont font = label->font();
    font.setPointSize(18);
    font.setBold(true);
    label->setFont(font);
    return label;
}
QLabel* card_title(const QString& text) {
    auto* label = new QLabel(text);
    label->setStyleSheet("color: #8d99ae; font-weight: 600;");
    return label;
}
QLabel* amount_label() {
    auto* label = new QLabel("0.00000000 RVC");
    QFont font = label->font();
    font.setPointSize(21);
    font.setBold(true);
    label->setFont(font);
    return label;
}
QFont mono_font() {
    QFont font("Consolas");
    font.setStyleHint(QFont::Monospace);
    return font;
}
QString rvc(std::int64_t amount) {
    return QString::fromStdString(revocoin::format_amount(amount)) + " RVC";
}
} // namespace

MainWindow::MainWindow() {
    setWindowTitle("RevoCoin Wallet");
    setMinimumSize(900, 620);
    load_state();

    auto* root = new QWidget;
    auto* layout = new QHBoxLayout(root);
    layout->setContentsMargins(0, 0, 0, 0);

    auto* sidebar = new QFrame;
    sidebar->setFixedWidth(190);
    sidebar->setStyleSheet("background: #102a43; color: white;");
    auto* side = new QVBoxLayout(sidebar);
    side->setContentsMargins(22, 28, 22, 28);
    auto* logo = new QLabel("REVOCOIN\nWALLET");
    QFont logo_font = logo->font();
    logo_font.setBold(true);
    logo_font.setPointSize(15);
    logo->setFont(logo_font);
    side->addWidget(logo);
    side->addSpacing(34);
    std::vector<QPushButton*> navigation;
    for (const auto& text : {"Dashboard", "Receive", "Send", "Transactions", "Node"}) {
        auto* item = new QPushButton(text);
        item->setFlat(true);
        item->setStyleSheet("QPushButton { padding: 10px 0; color: #d9e2ec; text-align: left; border: 0; } "
                            "QPushButton:hover { color: white; font-weight: bold; }");
        side->addWidget(item);
        navigation.push_back(item);
    }
    side->addStretch();
    auto* network = new QLabel("● Local chain\nNo peers connected");
    network->setStyleSheet("color: #9fb3c8;");
    side->addWidget(network);
    layout->addWidget(sidebar);

    auto* content = new QWidget;
    auto* main = new QVBoxLayout(content);
    main->setContentsMargins(38, 30, 38, 30);
    main->setSpacing(0);
    auto* pages = new QStackedWidget;
    main->addWidget(pages);

    // Dashboard
    auto* dashboard = new QWidget;
    auto* dashboard_main = new QVBoxLayout(dashboard);
    dashboard_main->setContentsMargins(0, 0, 0, 0);
    dashboard_main->setSpacing(16);
    auto* top = new QHBoxLayout;
    top->addWidget(heading("Wallet dashboard"));
    top->addStretch();
    auto* new_wallet = new QPushButton("Create wallet");
    top->addWidget(new_wallet);
    mine_ = new QPushButton("Mine block");
    mine_->setEnabled(false);
    top->addWidget(mine_);
    mine_mature_ = new QPushButton("Mine 100");
    mine_mature_->setEnabled(false);
    mine_mature_->setToolTip("Mine 100 blocks so the first coinbase rewards mature");
    top->addWidget(mine_mature_);
    dashboard_main->addLayout(top);

    auto* cards = new QHBoxLayout;
    auto* balance_card = new QFrame;
    balance_card->setFrameShape(QFrame::StyledPanel);
    auto* balance_layout = new QVBoxLayout(balance_card);
    balance_layout->addWidget(card_title("TOTAL BALANCE"));
    balance_ = amount_label();
    balance_layout->addWidget(balance_);
    cards->addWidget(balance_card);
    auto* spendable_card = new QFrame;
    spendable_card->setFrameShape(QFrame::StyledPanel);
    auto* spendable_layout = new QVBoxLayout(spendable_card);
    spendable_layout->addWidget(card_title("SPENDABLE (MATURE)"));
    spendable_ = amount_label();
    spendable_layout->addWidget(spendable_);
    cards->addWidget(spendable_card);
    auto* chain_card = new QFrame;
    chain_card->setFrameShape(QFrame::StyledPanel);
    auto* chain_layout = new QVBoxLayout(chain_card);
    chain_layout->addWidget(card_title("CHAIN HEIGHT"));
    height_ = amount_label();
    chain_layout->addWidget(height_);
    cards->addWidget(chain_card);
    dashboard_main->addLayout(cards);

    dashboard_main->addWidget(card_title("RECEIVING ADDRESS"));
    address_ = new QPlainTextEdit;
    address_->setReadOnly(true);
    address_->setPlaceholderText("Create a wallet to generate a RevoCoin address.");
    address_->setFixedHeight(66);
    address_->setFont(mono_font());
    dashboard_main->addWidget(address_);
    copy_ = new QPushButton("Copy address");
    copy_->setEnabled(false);
    dashboard_main->addWidget(copy_, 0, Qt::AlignLeft);
    dashboard_main->addWidget(card_title("BEST BLOCK"));
    tip_ = new QLabel("Genesis block");
    tip_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    tip_->setStyleSheet("font-family: Consolas, monospace; color: #486581;");
    dashboard_main->addWidget(tip_);
    auto* maturity_note = new QLabel(
        "Coinbase rewards mature after 100 confirmations, just like Bitcoin. "
        "Use \"Mine 100\" to mature the first rewards, then Mine block to confirm a payment.");
    maturity_note->setWordWrap(true);
    maturity_note->setStyleSheet("color: #627d98;");
    dashboard_main->addWidget(maturity_note);
    dashboard_main->addStretch();
    pages->addWidget(dashboard);

    // Receive
    auto* receive = new QWidget;
    auto* receive_layout = new QVBoxLayout(receive);
    receive_layout->addWidget(heading("Receive RVC"));
    auto* receive_text = new QLabel(
        "Give this address to another wallet. It is a Base58Check encoding of the HASH160 of your "
        "compressed secp256k1 public key, the same ownership model the Bitcoin whitepaper describes.");
    receive_text->setWordWrap(true);
    receive_text->setStyleSheet("color: #486581;");
    receive_layout->addWidget(receive_text);
    auto* receive_address = new QPlainTextEdit;
    receive_address->setReadOnly(true);
    receive_address->setFixedHeight(80);
    receive_address->setFont(mono_font());
    receive_layout->addWidget(receive_address);
    receive_address_ = receive_address;
    auto* receive_copy = new QPushButton("Copy address");
    receive_layout->addWidget(receive_copy, 0, Qt::AlignLeft);
    receive_layout->addStretch();
    pages->addWidget(receive);

    // Send
    auto* send = new QWidget;
    auto* send_layout = new QVBoxLayout(send);
    send_layout->addWidget(heading("Send RVC"));
    auto* send_note = new QLabel(
        "Transactions spend previous outputs with a signature over the whole transaction. "
        "The payment enters the mempool and is confirmed when the next block is mined.");
    send_note->setWordWrap(true);
    send_note->setStyleSheet("color: #486581;");
    send_layout->addWidget(send_note);
    auto* form = new QFormLayout;
    send_to_ = new QLineEdit;
    send_to_->setPlaceholderText("RevoCoin address");
    form->addRow("Destination", send_to_);
    send_amount_ = new QLineEdit;
    send_amount_->setPlaceholderText("0.00000000");
    form->addRow("Amount (RVC)", send_amount_);
    send_fee_ = new QLineEdit("0.00001000");
    form->addRow("Fee (RVC)", send_fee_);
    send_layout->addLayout(form);
    send_ = new QPushButton("Sign and broadcast");
    send_->setEnabled(false);
    send_layout->addWidget(send_, 0, Qt::AlignLeft);
    send_status_ = new QLabel;
    send_status_->setWordWrap(true);
    send_status_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    send_status_->setStyleSheet("color: #486581;");
    send_layout->addWidget(send_status_);
    send_layout->addStretch();
    pages->addWidget(send);

    // Transactions
    auto* transactions = new QWidget;
    auto* transactions_layout = new QVBoxLayout(transactions);
    transactions_layout->addWidget(heading("Transactions"));
    history_ = new QPlainTextEdit;
    history_->setReadOnly(true);
    history_->setFont(mono_font());
    history_->setPlaceholderText("No blocks have been mined yet.");
    transactions_layout->addWidget(history_);
    pages->addWidget(transactions);

    // Node
    auto* node = new QWidget;
    auto* node_layout = new QVBoxLayout(node);
    node_layout->addWidget(heading("Node"));
    node_info_ = new QPlainTextEdit;
    node_info_->setReadOnly(true);
    node_info_->setFont(mono_font());
    node_layout->addWidget(node_info_);
    pages->addWidget(node);

    layout->addWidget(content, 1);
    setCentralWidget(root);
    statusBar()->showMessage("Local chain loaded");

    connect(new_wallet, &QPushButton::clicked, this, [this] { create_wallet(); });
    connect(mine_, &QPushButton::clicked, this, [this] { mine_blocks(1); });
    connect(mine_mature_, &QPushButton::clicked, this, [this] { mine_blocks(100); });
    connect(send_, &QPushButton::clicked, this, [this] { send_payment(); });
    connect(copy_, &QPushButton::clicked, this, [this] {
        QApplication::clipboard()->setText(address_->toPlainText());
        copy_->setText("Copied");
    });
    connect(receive_copy, &QPushButton::clicked, this, [this, receive_address] {
        QApplication::clipboard()->setText(receive_address->toPlainText());
    });
    for (int index = 0; index < static_cast<int>(navigation.size()); ++index)
        connect(navigation[index], &QPushButton::clicked, this, [pages, index] { pages->setCurrentIndex(index); });

    refresh();
    // Refresh the second copy of the address widget as well.
    if (wallet_) {
        receive_address->setPlainText(QString::fromStdString(wallet_->address()));
    }
}

void MainWindow::load_state() {
    const QString directory = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(directory);
    chain_path_ = directory + "/revocoin-chain.dat";
    wallet_path_ = directory + "/wallet.dat";
    try {
        if (QFile::exists(chain_path_)) chain_ = revocoin::Blockchain::load(chain_path_.toStdString());
    } catch (const std::exception& error) {
        report_error("Could not load the chain", QString::fromUtf8(error.what()));
    }
    if (!QFile::exists(wallet_path_)) return;
    try {
        if (!revocoin::Wallet::is_encrypted(wallet_path_.toStdString())) {
            wallet_ = revocoin::Wallet::load(wallet_path_.toStdString());
            return;
        }
        while (!wallet_) {
            bool accepted = false;
            const auto passphrase = QInputDialog::getText(
                this, "Unlock wallet", "Wallet passphrase:", QLineEdit::Password, QString(), &accepted);
            if (!accepted) break;
            try {
                wallet_ = revocoin::Wallet::load(wallet_path_.toStdString(), passphrase.toStdString());
                wallet_passphrase_ = passphrase;
            } catch (const std::exception& error) {
                report_error("Could not open wallet", QString::fromUtf8(error.what()));
            }
        }
    } catch (const std::exception& error) {
        report_error("Could not load the wallet", QString::fromUtf8(error.what()));
    }
}

void MainWindow::save_state() {
    chain_.save(chain_path_.toStdString());
    if (wallet_) wallet_->save(wallet_path_.toStdString(), wallet_passphrase_.toStdString());
}

void MainWindow::report_error(const QString& title, const QString& message) {
    QMessageBox::critical(this, title, message);
}

void MainWindow::create_wallet() {
    if (wallet_) {
        const auto answer = QMessageBox::question(this, "Create a new wallet?",
                                                  "The existing wallet file will be replaced. Its private key cannot be recovered. Continue?");
        if (answer != QMessageBox::Yes) return;
    }

    bool accepted = false;
    const auto passphrase = QInputDialog::getText(
        this, "Wallet passphrase",
        "Optional passphrase (leave blank for an unencrypted wallet):",
        QLineEdit::Password, QString(), &accepted);
    if (!accepted) return;
    if (!passphrase.isEmpty()) {
        bool confirmed = false;
        const auto again = QInputDialog::getText(
            this, "Confirm passphrase", "Repeat the passphrase:", QLineEdit::Password, QString(), &confirmed);
        if (!confirmed) return;
        if (again != passphrase) {
            report_error("Passphrase mismatch", "The passphrases do not match.");
            return;
        }
    }

    try {
        wallet_ = revocoin::Wallet::create();
        wallet_->save(wallet_path_.toStdString(), passphrase.toStdString());
        wallet_passphrase_ = passphrase;
        send_status_->clear();
        refresh();
        statusBar()->showMessage(passphrase.isEmpty() ? "Wallet created" : "Encrypted wallet created");
    } catch (const std::exception& error) {
        report_error("Could not create the wallet", QString::fromUtf8(error.what()));
    }
}

void MainWindow::mine_blocks(int count) {
    if (!wallet_) {
        report_error("No wallet", "Create a wallet before mining.");
        return;
    }
    QApplication::setOverrideCursor(Qt::WaitCursor);
    try {
        for (int i = 0; i < count; ++i) {
            chain_.mine(wallet_->address());
            if (count > 20 && i % 10 == 0) QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
        }
        save_state();
        refresh();
        statusBar()->showMessage(QString("Mined %1 block(s)").arg(count));
    } catch (const std::exception& error) {
        report_error("Mining failed", QString::fromUtf8(error.what()));
    }
    QApplication::restoreOverrideCursor();
}

void MainWindow::send_payment() {
    if (!wallet_) {
        report_error("No wallet", "Create a wallet before sending.");
        return;
    }
    try {
        const auto amount = revocoin::parse_amount(send_amount_->text().toStdString());
        std::int64_t fee = 0;
        const auto fee_text = send_fee_->text().trimmed();
        if (!fee_text.isEmpty() && fee_text != "0" && fee_text != "0.0" && fee_text != "0.00000000")
            fee = revocoin::parse_amount(fee_text.toStdString());
        auto transaction = revocoin::create_transaction(
            chain_, wallet_->key(), {{send_to_->text().toStdString(), amount}}, fee);
        const auto txid = revocoin::hash_to_string(transaction.id());
        std::string error;
        if (!chain_.submit_transaction(transaction, &error))
            throw std::runtime_error(error);
        save_state();
        refresh();
        send_status_->setText(QString("Accepted into the mempool.\n%1\nMine a block to confirm it.")
                                  .arg(QString::fromStdString(txid)));
        statusBar()->showMessage("Transaction accepted");
    } catch (const std::exception& error) {
        report_error("Payment failed", QString::fromUtf8(error.what()));
    }
}

void MainWindow::refresh() {
    height_->setText(QString::number(chain_.height()));
    tip_->setText(QString::fromStdString(revocoin::hash_to_string(chain_.tip().hash())));
    if (wallet_) {
        const auto address = QString::fromStdString(wallet_->address());
        address_->setPlainText(address);
        receive_address_->setPlainText(address);
        balance_->setText(rvc(chain_.balance(wallet_->address())));
        spendable_->setText(rvc(chain_.spendable_balance(wallet_->address())));
        copy_->setEnabled(true);
        mine_->setEnabled(true);
        mine_mature_->setEnabled(true);
        send_->setEnabled(true);
    } else {
        address_->clear();
        receive_address_->clear();
        balance_->setText("0.00000000 RVC");
        spendable_->setText("0.00000000 RVC");
        copy_->setEnabled(false);
        mine_->setEnabled(false);
        mine_mature_->setEnabled(false);
        send_->setEnabled(false);
    }

    QString log;
    const auto& blocks = chain_.chain();
    const auto start = blocks.size() > 12 ? blocks.size() - 12 : 0;
    for (std::size_t i = start; i < blocks.size(); ++i) {
        const auto& block = blocks[i];
        log += QString("Block %1  %2  (%3 tx)\n")
                   .arg(block.height)
                   .arg(QString::fromStdString(revocoin::hash_to_string(block.hash())))
                   .arg(block.transactions.size());
        for (const auto& transaction : block.transactions)
            log += QString("   %1  inputs %2  outputs %3\n")
                       .arg(QString::fromStdString(revocoin::hash_to_string(transaction.id())))
                       .arg(static_cast<qulonglong>(transaction.inputs.size()))
                       .arg(static_cast<qulonglong>(transaction.outputs.size()));
    }
    if (!chain_.mempool().empty()) {
        log += "\nMempool:\n";
        for (const auto& [txid, transaction] : chain_.mempool())
            log += QString("   %1  inputs %2  outputs %3\n")
                       .arg(QString::fromStdString(revocoin::hash_to_string(txid)))
                       .arg(static_cast<qulonglong>(transaction.inputs.size()))
                       .arg(static_cast<qulonglong>(transaction.outputs.size()));
    }
    history_->setPlainText(log);

    QString info;
    info += "Chain file:    " + chain_path_ + "\n";
    info += "Wallet file:   " + wallet_path_ + "\n\n";
    info += QString("Height:        %1\n").arg(chain_.height());
    info += "Best block:    " + QString::fromStdString(revocoin::hash_to_string(chain_.tip().hash())) + "\n";
    info += "Genesis:       " + QString::fromStdString(revocoin::hash_to_string(revocoin::Blockchain::genesis_hash())) + "\n";
    info += QString("Next bits:     0x%1\n").arg(chain_.next_bits(), 8, 16, QChar('0'));
    info += QString("Mempool:       %1 transaction(s)\n").arg(static_cast<qulonglong>(chain_.mempool().size()));
    info += QString("UTXOs:         %1\n").arg(static_cast<qulonglong>(chain_.utxos().size()));
    info += "Unspent total: " + rvc(chain_.total_unspent()) + "\n";
    info += "Peers:         0 (offline local chain)\n";
    node_info_->setPlainText(info);
}
