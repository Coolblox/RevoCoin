#pragma once

#include <optional>
#include <string>

namespace revocoin {

// A quote from a real, externally hosted price feed.  The wallet never invents
// a price and never displays one unless a feed is configured.  Supported JSON
// shapes are documented in docs/MARKET.md.
struct MarketQuote {
    double price{};
    std::string currency{"USD"};
    std::optional<double> change_24h;
    std::optional<double> volume_24h;
    std::string source;
    std::string updated_at;
};

// Parses either a direct quote object:
//   {"price":0.0123,"currency":"USD","change24h":1.5,"volume24h":1000,
//    "source":"Example","updatedAt":"2026-12-14T12:00:00Z"}
// or a CoinGecko-style single-coin response:
//   {"revocoin":{"usd":0.0123,"usd_24h_change":1.5,"usd_24h_vol":1000}}
// Returns nullopt on malformed data or a negative price.
[[nodiscard]] std::optional<MarketQuote> parse_market_quote(const std::string& json,
                                                           std::string* error = nullptr);

} // namespace revocoin
