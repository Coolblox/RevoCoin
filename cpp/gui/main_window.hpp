#pragma once

#include "revocoin/chain.hpp"
#include "revocoin/hd.hpp"
#include "revocoin/market.hpp"
#include "revocoin/wallet.hpp"

#include <QMainWindow>
#include <QHash>
#include <QString>
#include <QStringList>
#include <QVector>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

class QCheckBox;
class QCloseEvent;
class QComboBox;
class QFrame;
class QLabel;
class QLineEdit;
class QNetworkAccessManager;
class QPlainTextEdit;
class QPushButton;
class QStackedWidget;
class QTableWidget;
class QTimer;
class QVBoxLayout;
class QHBoxLayout;

class MainWindow final : public QMainWindow {
public:
    explicit MainWindow(bool demo = false, const QString& data_dir = {});
    ~MainWindow() override;

    void show_page(int index);

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    struct Contact {
        QString label;
        QString address;
    };

    struct ActivityEntry {
        QString kind;
        QString address;
        QString txid;
        QString time;
        std::int64_t amount{};
        std::int64_t fee{};
        std::uint32_t height{};
        std::uint32_t confirmations{};
        std::uint32_t timestamp{};
        bool pending{};
    };

    struct ReceiveRow {
        std::uint32_t index{};
        QString address;
        std::int64_t balance{};
        bool used{};
    };

    // Background workers.  They are declared here and defined in the .cpp so
    // the chain, sync, and mining work never blocks the GUI thread.
    class StartupJob;
    class SyncJob;
    class MineJob;

    // How the wallet's local chain relates to the best chain reported by its
    // configured peers.  The wallet displays the node's chain whenever the
    // local chain is behind it or has diverged onto another branch, so it only
    // ever shows coins that exist on the node.
    enum class NodeRelation { Checking, Same, LocalAhead, LocalBehind, Fork };

    // UI construction
    void build_ui();
    QWidget* build_overview_page();
    QWidget* build_send_page();
    QWidget* build_receive_page();
    QWidget* build_activity_page();
    QWidget* build_address_book_page();
    QWidget* build_network_page();
    QWidget* build_settings_page();
    QHBoxLayout* add_page_header(QVBoxLayout* layout, const QString& title, const QString& subtitle);
    QWidget* make_page(const QString& title, const QString& subtitle, QVBoxLayout** body,
                       QHBoxLayout** header = nullptr, bool scrollable = false);

    // State
    void init_paths();
    void load_wallet();
    void save_state();
    void start_startup_job();
    void apply_startup(StartupJob* job);
    void load_contacts();
    void save_contacts();
    void load_preferences();
    void save_preferences();
    void refresh();
    void refresh_activity();
    void refresh_receive_page();
    void refresh_contacts();
    void refresh_network();
    void refresh_settings();
    void refresh_market_labels();

    // Wallet actions
    void create_wallet();
    void import_wallet();
    void change_passphrase();
    void backup_seed();
    void show_private_key();
    void new_receive_address();
    void mine_blocks(int count);
    void finish_mining(MineJob* job);
    void stop_mining();
    void set_mining_progress(const QString& text);
    void send_payment();
    void copy_payment_request();

    // Networking
    void sync_peers(bool manual);
    void check_peers();
    void add_peer();
    void remove_peer();
    void adopt_node_chain();
    void queue_broadcast_blocks(const std::vector<revocoin::Block>& blocks);
    void broadcast_next_queued_block();
    void broadcast_transaction(const revocoin::SignedTransaction& transaction, const QString& peer,
                               std::function<void(bool accepted, int http_status, const QString& error)> done = {});
    void apply_sync_result(SyncJob* job);
    void finish_sync();
    void set_sync_busy(bool busy);
    void cancel_sync_jobs();
    void stop_jobs();
    [[nodiscard]] NodeRelation node_relation() const;
    [[nodiscard]] bool node_view_active() const;
    [[nodiscard]] const revocoin::Blockchain& view_chain() const;
    [[nodiscard]] bool chain_matches_node() const;

    // Market
    void refresh_price();
    void save_market_url();

    // Helpers
    void report_error(const QString& title, const QString& message);
    void show_info(const QString& title, const QString& message);
    void show_activity_details(int row);
    void export_activity();
    void filter_activity();
    void refresh_send_nodes();
    void update_send_summary();
    void update_receive_uri();
    void apply_balance_and_price();
    [[nodiscard]] std::string receive_address() const;
    [[nodiscard]] std::int64_t balance_on(const revocoin::Blockchain& chain) const;
    [[nodiscard]] std::int64_t spendable_on(const revocoin::Blockchain& chain) const;
    // Largest payment plus fee that fits in one transaction with the wallet's
    // current spendable coins (the 100,000-byte consensus limit caps inputs).
    [[nodiscard]] std::int64_t max_transaction_total_on(const revocoin::Blockchain& chain,
                                                        std::size_t payment_outputs = 1) const;
    [[nodiscard]] QStringList owned_addresses() const;
    [[nodiscard]] QVector<ActivityEntry> collect_activity() const;
    [[nodiscard]] QVector<ReceiveRow> receive_rows() const;
    [[nodiscard]] std::optional<ActivityEntry> activity_at(int row) const;
    [[nodiscard]] bool wallet_ready() const { return wallet_.has_value() || hd_wallet_.has_value(); }

    // Data
    revocoin::Blockchain chain_;
    // Validated snapshot of the best `/chain` returned by a configured peer.
    // It backs the node view when the local chain is behind or forked.
    std::optional<revocoin::Blockchain> node_chain_;
    QString node_source_;
    std::optional<revocoin::Wallet> wallet_;
    std::optional<revocoin::HdWallet> hd_wallet_;
    QString data_dir_;
    QString data_override_;
    QString chain_path_;
    QString wallet_path_;
    QString book_path_;
    QString wallet_passphrase_;
    bool demo_{};
    QVector<Contact> contacts_;
    QVector<ActivityEntry> activity_;

    std::optional<revocoin::MarketQuote> quote_;
    QString market_error_;
    QString market_url_;
    bool price_in_flight_{};
    QHash<QString, QString> peer_states_;
    QHash<QString, QString> peer_modes_;
    QHash<QString, QString> peer_policies_;
    QHash<QString, quint32> peer_heights_;

    QStringList peers_;
    bool auto_sync_{true};
    bool mining_in_flight_{};
    bool sync_in_flight_{};
    bool startup_busy_{};
    bool closing_{};
    // Bumped whenever chain_ is replaced.  Async results computed from an
    // older snapshot are discarded instead of overwriting newer state.
    quint64 chain_epoch_{1};
    StartupJob* startup_job_{};
    QVector<SyncJob*> sync_jobs_;
    MineJob* mine_job_{};
    std::shared_ptr<std::atomic<bool>> mine_cancel_;
    std::shared_ptr<std::atomic<bool>> sync_cancel_;
    bool mining_cancelled_{};
    bool sync_stale_{};
    bool sync_interrupted_{};
    int sync_pending_{};
    bool sync_updated_{};
    int sync_broadcasts_{};
    QStringList sync_notes_;
    QString last_sync_text_{"Never"};
    int status_pending_{};
    std::vector<revocoin::Block> outbound_blocks_;
    bool outbound_in_flight_{};
    int outbound_accepted_{};
    int outbound_sent_{};

    // Shell
    QStackedWidget* pages_{};
    QVector<QPushButton*> nav_;
    QLabel* sidebar_connection_{};
    QLabel* sidebar_detail_{};
    QLabel* demo_badge_{};

    // Overview
    QLabel* balance_{};
    QLabel* balance_source_{};
    QLabel* fork_notice_text_{};
    QFrame* fork_notice_{};
    QPushButton* fork_notice_button_{};
    QLabel* fiat_{};
    QLabel* spendable_{};
    QLabel* pending_{};
    QLabel* height_{};
    QLabel* peers_stat_{};
    QLabel* market_price_{};
    QLabel* market_detail_{};
    QLabel* market_change_{};
    QLabel* sync_label_{};
    QLabel* overview_status_{};
    QFrame* onboarding_{};
    QLineEdit* address_{};
    QPushButton* copy_address_{};
    QTableWidget* recent_table_{};

    // Send
    QLineEdit* send_to_{};
    QLineEdit* send_amount_{};
    QLineEdit* send_fee_{};
    QComboBox* send_book_{};
    QComboBox* send_node_{};
    bool send_node_touched_{};
    QLabel* send_summary_{};
    QLabel* send_status_{};
    QLabel* send_available_{};
    QPushButton* send_button_{};

    // Receive
    QLineEdit* receive_address_{};
    QLineEdit* receive_amount_{};
    QLineEdit* receive_label_{};
    QLineEdit* receive_uri_{};
    QTableWidget* addresses_table_{};
    QPushButton* new_receive_{};
    QPushButton* copy_receive_address_{};
    QPushButton* copy_uri_{};

    // Activity
    QComboBox* activity_filter_{};
    QLineEdit* activity_search_{};
    QTableWidget* activity_table_{};
    QLabel* activity_summary_{};

    // Address book
    QTableWidget* contacts_table_{};
    QLabel* contacts_empty_{};
    QPushButton* edit_contact_{};
    QPushButton* remove_contact_{};
    QPushButton* copy_contact_{};

    // Network
    QLineEdit* peer_input_{};
    QTableWidget* peers_table_{};
    QPushButton* sync_button_{};
    QPushButton* check_button_{};
    QPlainTextEdit* node_info_{};
    QLabel* node_summary_{};
    QLabel* node_relation_label_{};
    QPushButton* follow_node_button_{};
    QPushButton* mine_one_{};
    QPushButton* mine_hundred_{};
    QPushButton* mine_stop_{};
    QLabel* mine_progress_{};

    // Settings
    QLineEdit* feed_input_{};
    QLabel* settings_wallet_{};
    QPushButton* backup_seed_{};
    QPushButton* change_passphrase_{};
    QCheckBox* auto_sync_check_{};

    QNetworkAccessManager* network_{};
    QTimer* sync_timer_{};
    QTimer* market_timer_{};
};
