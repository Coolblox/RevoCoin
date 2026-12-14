#include "revocoin/market.hpp"

#include <nlohmann/json.hpp>

#include <cctype>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace revocoin {
namespace {

using json = nlohmann::json;

std::optional<double> number_field(const json& object, const char* name) {
    const auto iterator = object.find(name);
    if (iterator == object.end()) return std::nullopt;
    if (iterator->is_number()) {
        const double value = iterator->get<double>();
        if (!std::isfinite(value)) return std::nullopt;
        return value;
    }
    if (iterator->is_string()) {
        try {
            const double value = std::stod(iterator->get<std::string>());
            if (!std::isfinite(value)) return std::nullopt;
            return value;
        } catch (const std::exception&) {
            return std::nullopt;
        }
    }
    return std::nullopt;
}

std::string string_field(const json& object, const char* name) {
    const auto iterator = object.find(name);
    if (iterator == object.end() || !iterator->is_string()) return {};
    return iterator->get<std::string>();
}

std::string upper_currency(std::string value) {
    for (char& character : value) character = static_cast<char>(std::toupper(static_cast<unsigned char>(character)));
    return value;
}

} // namespace

std::optional<MarketQuote> parse_market_quote(const std::string& text, std::string* error) {
    const auto fail = [error](const std::string& message) -> std::optional<MarketQuote> {
        if (error != nullptr) *error = message;
        return std::nullopt;
    };

    json value;
    try {
        value = json::parse(text);
    } catch (const json::parse_error&) {
        return fail("price feed did not return valid JSON");
    }
    if (!value.is_object()) return fail("price feed must return a JSON object");

    // Direct quote shape.
    if (value.contains("price")) {
        const auto price = number_field(value, "price");
        if (!price.has_value()) return fail("price feed has no numeric price");
        if (*price < 0.0) return fail("price feed returned a negative price");

        MarketQuote quote;
        quote.price = *price;
        const auto currency = string_field(value, "currency");
        if (!currency.empty()) quote.currency = upper_currency(currency);
        quote.change_24h = number_field(value, "change24h");
        if (!quote.change_24h.has_value()) quote.change_24h = number_field(value, "change_24h");
        quote.volume_24h = number_field(value, "volume24h");
        if (!quote.volume_24h.has_value()) quote.volume_24h = number_field(value, "volume_24h");
        quote.source = string_field(value, "source");
        quote.updated_at = string_field(value, "updatedAt");
        if (quote.updated_at.empty()) quote.updated_at = string_field(value, "updated_at");
        return quote;
    }

    // CoinGecko-style single-coin response.  The first nested quote object is
    // used; `usd` is preferred when present because the wallet has no currency
    // conversion layer.
    for (const auto& [coin, nested] : value.items()) {
        (void)coin;
        if (!nested.is_object()) continue;

        std::optional<double> price;
        std::string currency;
        if (nested.contains("usd")) {
            price = number_field(nested, "usd");
            currency = "USD";
        }
        if (!price.has_value()) {
            for (const auto& [field, candidate] : nested.items()) {
                if (field.ends_with("_24h_change") || field.ends_with("_24h_vol")) continue;
                if (!candidate.is_number()) continue;
                price = number_field(nested, field.c_str());
                if (price.has_value()) {
                    currency = upper_currency(field);
                    break;
                }
            }
        }
        if (!price.has_value()) continue;
        if (*price < 0.0) return fail("price feed returned a negative price");

        MarketQuote quote;
        quote.price = *price;
        if (!currency.empty()) quote.currency = currency;
        const auto lower = [](std::string field) {
            for (char& character : field)
                character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
            return field;
        };
        const auto change_key = lower(quote.currency) + "_24h_change";
        const auto volume_key = lower(quote.currency) + "_24h_vol";
        quote.change_24h = number_field(nested, change_key.c_str());
        quote.volume_24h = number_field(nested, volume_key.c_str());
        return quote;
    }

    return fail("price feed has no recognizable quote");
}

} // namespace revocoin
