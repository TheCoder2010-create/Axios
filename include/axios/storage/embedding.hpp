#pragma once

#include "axios/core/error.hpp"

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace axios::storage {

class IEmbeddingProvider {
public:
    virtual ~IEmbeddingProvider() = default;
    [[nodiscard]] virtual std::string name() const = 0;
    [[nodiscard]] virtual std::size_t dimension() const = 0;
    [[nodiscard]] virtual core::Result<std::vector<float>> embed(const std::string& text) const = 0;
};

// Model-independent deterministic local embedding (L2-normalized character/word n-gram hashing).
// Allows semantic vector retrieval across different LLM sessions without coupling to one model's tokenizer.
class HashEmbeddingProvider final : public IEmbeddingProvider {
public:
    explicit HashEmbeddingProvider(std::size_t dim = 128);

    [[nodiscard]] std::string name() const override { return "local-hash-128"; }
    [[nodiscard]] std::size_t dimension() const override { return dim_; }
    [[nodiscard]] core::Result<std::vector<float>> embed(const std::string& text) const override;

private:
    std::size_t dim_;
};

[[nodiscard]] double cosine_similarity(const std::vector<float>& a, const std::vector<float>& b);

}  // namespace axios::storage
