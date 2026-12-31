#include "axios/storage/embedding.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>

namespace axios::storage {

namespace {

std::uint64_t fnv1a_64(const char* data, std::size_t len) {
    std::uint64_t h = 14695981039346656037ULL;
    for (std::size_t i = 0; i < len; ++i) {
        h ^= static_cast<unsigned char>(data[i]);
        h *= 1099511628211ULL;
    }
    return h;
}

}  // namespace

HashEmbeddingProvider::HashEmbeddingProvider(std::size_t dim)
    : dim_(dim > 0 ? dim : 128) {}

core::Result<std::vector<float>> HashEmbeddingProvider::embed(const std::string& text) const {
    if (text.empty()) {
        return core::Error::make(core::ErrorCode::InvalidArgument,
                                 "Cannot embed empty text");
    }

    std::vector<float> vec(dim_, 0.0f);

    std::string lower;
    lower.reserve(text.size());
    for (unsigned char c : text) {
        lower.push_back(std::isalnum(c) ? static_cast<char>(std::tolower(c)) : ' ');
    }

    // Word unigrams + character 3-grams for robust lexical + fuzzy matching
    std::size_t i = 0;
    while (i < lower.size()) {
        while (i < lower.size() && lower[i] == ' ') ++i;
        if (i >= lower.size()) break;
        std::size_t j = i;
        while (j < lower.size() && lower[j] != ' ') ++j;

        const std::string word = lower.substr(i, j - i);
        const auto hw = fnv1a_64(word.data(), word.size());
        vec[hw % dim_] += 2.0f;

        if (word.size() >= 3) {
            for (std::size_t k = 0; k + 3 <= word.size(); ++k) {
                const auto hg = fnv1a_64(word.data() + k, 3);
                vec[hg % dim_] += 1.0f;
            }
        }
        i = j;
    }

    double norm_sq = 0.0;
    for (float v : vec) {
        norm_sq += static_cast<double>(v) * static_cast<double>(v);
    }
    if (norm_sq > 0.0) {
        const float inv_norm = static_cast<float>(1.0 / std::sqrt(norm_sq));
        for (float& v : vec) {
            v *= inv_norm;
        }
    }
    return vec;
}

double cosine_similarity(const std::vector<float>& a, const std::vector<float>& b) {
    const std::size_t n = std::min(a.size(), b.size());
    if (n == 0) return 0.0;
    double dot = 0.0;
    double na = 0.0;
    double nb = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        dot += static_cast<double>(a[i]) * static_cast<double>(b[i]);
        na += static_cast<double>(a[i]) * static_cast<double>(a[i]);
        nb += static_cast<double>(b[i]) * static_cast<double>(b[i]);
    }
    if (na <= 0.0 || nb <= 0.0) return 0.0;
    return dot / (std::sqrt(na) * std::sqrt(nb));
}

}  // namespace axios::storage
