#pragma once

#include "revocoin/chain.hpp"
#include "revocoin/hd.hpp"
#include "revocoin/wallet.hpp"

#include <QMainWindow>
#include <QString>
#include <optional>
#include <string>

class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;

class MainWindow final : public QMainWindow {
public:
    MainWindow();

private:
    void load_state();
    void save_state();
    void create_wallet();
    void mine_blocks(int count);
    void send_payment();
    void new_receive_address();
    void refresh();
    void report_error(const QString& title, const QString& message);
    [[nodiscard]] std::string receive_address() const;

    revocoin::Blockchain chain_;
    std::optional<revocoin::Wallet> wallet_;
    std::optional<revocoin::HdWallet> hd_wallet_;
    QString chain_path_;
    QString wallet_path_;
    QString wallet_passphrase_;

    QLabel* balance_{};
    QLabel* spendable_{};
    QLabel* height_{};
    QLabel* tip_{};
    QLabel* send_status_{};
    QPlainTextEdit* address_{};
    QPlainTextEdit* receive_address_{};
    QPlainTextEdit* history_{};
    QPlainTextEdit* node_info_{};
    QLineEdit* send_to_{};
    QLineEdit* send_amount_{};
    QLineEdit* send_fee_{};
    QPushButton* copy_{};
    QPushButton* new_receive_{};
    QPushButton* mine_{};
    QPushButton* mine_mature_{};
    QPushButton* send_{};
};
