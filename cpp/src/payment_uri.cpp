#include "revocoin/payment_uri.hpp"

#include "revocoin/crypto.hpp"
#include "revocoin/wallet.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <stdexcept>
#include <string_view>

namespace revocoin {
namespace {

std::string percent_decode(const std::string& text) {
    std::string result;
    result.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '%') {
            if (i + 2 >= text.size()) throw std::invalid_argument("truncated percent escape");
            const auto hex_value = [](char character) -> int {
                if (character >= '0' && character <= '9') return character - '0';
                if (character >= 'a' && character <= 'f') return character - 'a' + 10;
                if (character >= 'A' && character <= 'F') return character - 'A' + 10;
                return -1;
            };
            const int high = hex_value(text[i + 1]);
            const int low = hex_value(text[i + 2]);
            if (high < 0 || low < 0) throw std::invalid_argument("invalid percent escape");
            result.push_back(static_cast<char>((high << 4) | low));
            i += 2;
        } else if (text[i] == '+') {
            result.push_back(' ');
        } else {
            result.push_back(text[i]);
        }
    }
    return result;
}

std::string percent_encode(const std::string& text) {
    static constexpr char digits[] = "0123456789ABCDEF";
    std::string result;
    for (const unsigned char character : text) {
        const bool unreserved = std::isalnum(character) != 0 || character == '-' || character == '_' ||
                                character == '.' || character == '~';
        if (unreserved) {
            result.push_back(static_cast<char>(character));
        } else {
            result.push_back('%');
            result.push_back(digits[character >> 4]);
            result.push_back(digits[character & 0x0f]);
        }
    }
    return result;
}

std::string trim(const std::string& text) {
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const auto last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

bool starts_with_case_insensitive(std::string_view text, std::string_view prefix) {
    if (text.size() < prefix.size()) return false;
    for (std::size_t i = 0; i < prefix.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(text[i])) !=
            std::tolower(static_cast<unsigned char>(prefix[i])))
            return false;
    }
    return true;
}

} // namespace

std::optional<PaymentRequest> parse_payment_request(const std::string& text, std::string* error) {
    const auto fail = [error](const std::string& message) -> std::optional<PaymentRequest> {
        if (error != nullptr) *error = message;
        return std::nullopt;
    };

    try {
        auto value = trim(text);
        if (value.empty()) return fail("a payment request is empty");

        const auto scheme = value.find(':');
        if (scheme != std::string::npos && starts_with_case_insensitive(value, "revocoin:")) {
            value.erase(0, scheme + 1);
            while (!value.empty() && value.front() == '/') value.erase(value.begin());
        } else if (scheme != std::string::npos && scheme < 16 &&
                   starts_with_case_insensitive(value, "http:")) {
            return fail("a web address is not a RevoCoin payment request");
        } else if (scheme != std::string::npos && scheme < 16 &&
                   starts_with_case_insensitive(value, "https:")) {
            return fail("a web address is not a RevoCoin payment request");
        }

        PaymentRequest request;
        const auto question = value.find('?');
        const auto address = value.substr(0, question);
        if (!is_valid_address(address)) return fail("invalid RevoCoin address");
        request.address = address;
        if (question == std::string::npos) return request;

        std::string query = value.substr(question + 1);
        while (!query.empty()) {
            const auto separator = query.find('&');
            const auto item = query.substr(0, separator);
            const auto equals = item.find('=');
            const auto key = item.substr(0, equals);
            const auto raw = equals == std::string::npos ? std::string{} : item.substr(equals + 1);
            if (key == "amount") {
                const auto decoded = percent_decode(raw);
                if (decoded.empty()) return fail("payment request amount is empty");
                const auto amount = parse_amount(decoded);
                if (amount <= 0) return fail("payment request amount must be positive");
                request.amount = amount;
            } else if (key == "label") {
                request.label = percent_decode(raw);
            } else if (key == "message") {
                request.message = percent_decode(raw);
            }
            if (separator == std::string::npos) break;
            query.erase(0, separator + 1);
        }
        return request;
    } catch (const std::exception& exception) {
        return fail(exception.what());
    }
}

std::string make_payment_request(const std::string& address, std::optional<std::int64_t> amount,
                                 const std::string& label) {
    if (!is_valid_address(address)) throw std::invalid_argument("invalid RevoCoin address");
    std::string result = "revocoin:" + address;
    std::string query;
    if (amount.has_value()) {
        if (*amount <= 0) throw std::invalid_argument("payment request amount must be positive");
        query += "amount=" + format_amount(*amount);
    }
    if (!label.empty()) {
        if (!query.empty()) query.push_back('&');
        query += "label=" + percent_encode(label);
    }
    if (!query.empty()) result += "?" + query;
    return result;
}

} // namespace revocoin
