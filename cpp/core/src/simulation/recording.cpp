#include "pendulum/simulation/recording.hpp"

#include <algorithm>

namespace pendulum {

Recording::Recording(std::size_t max_rows)
    : max_chunks_(std::max<std::size_t>((max_rows + kChunkRows - 1) / kChunkRows, 1)) {}

void Recording::clear() {
    chunks_.clear();
    first_ = end_ = 0;
}

void Recording::append(const TelemetryRow& row) {
    const std::size_t i = (end_ - first_) % kChunkRows;  // first_ is always a chunk boundary
    if (i == 0) {
        if (chunks_.size() == max_chunks_) {
            auto reused = std::move(chunks_.front());
            chunks_.pop_front();
            first_ += kChunkRows;
            chunks_.push_back(std::move(reused));
        } else {
            chunks_.push_back(std::make_unique<Chunk>());
        }
    }
    Chunk& c = *chunks_.back();
    c.t[i] = row[kT];
    for (int k = 0; k < kColumnCount; ++k) c.values[i][k] = static_cast<float>(row[k]);
    ++end_;
}

std::size_t Recording::read(std::size_t from, const std::vector<int>& columns,
                            std::vector<std::vector<double>>& out) const {
    from = std::clamp(from, first_, end_);
    out.resize(columns.size());
    for (std::size_t k = 0; k < columns.size(); ++k) {
        const int col = columns[k];
        out[k].reserve(out[k].size() + (end_ - from));
        for (std::size_t row = from; row < end_; ++row) {
            const std::size_t at = row - first_;
            const Chunk& c = *chunks_[at / kChunkRows];
            out[k].push_back(col == kT ? c.t[at % kChunkRows] : static_cast<double>(c.values[at % kChunkRows][col]));
        }
    }
    return from;
}

}  // namespace pendulum
