#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace revocoin {

// A parsed `revocoin:` payment request.  RevoCoin uses the same shape as
// BIP21-style links: revocoin:<address>?amount=<RVC>&label=<text>.
struct PaymentRequest {
    std::string address;
    std::optional<std::int64_t> amount;
    std::string label;
    std::string message;
};

// Accepts a bare RevoCoin address or a revocoin: payment URI.  The amount, when
// present, is parsed with the chain's eight-decimal precision and must be
// positive.  Unknown query parameters are ignored for forward compatibility.
[[nodiscard]] std::optional<PaymentRequest> parse_payment_request(const std::string& text,
                                                                  std::string* error = nullptr);

// Builds a revocoin: URI.  The label is percent-encoded; the amount, when
// supplied, is formatted with the chain's amount rules.
[[nodiscard]] std::string make_payment_request(const std::string& address,
                                               std::optional<std::int64_t> amount = std::nullopt,
                                               const std::string& label = {});

} // namespace revocoin
