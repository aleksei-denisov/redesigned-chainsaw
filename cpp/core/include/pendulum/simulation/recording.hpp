#pragma once
// Long recording of the live telemetry for the graph explorer: every column, time in double
// and the rest in float, in fixed chunks so it grows without copying. The oldest chunk is
// dropped when the capacity is reached. (New in C++: the live display buffer keeps 30 s.)
#include <array>
#include <cstddef>
#include <deque>
#include <memory>
#include <vector>

#include "pendulum/simulation/telemetry.hpp"

namespace pendulum {

class Recording {
public:
    static constexpr std::size_t kChunkRows = 4096;
    /// `max_rows` is rounded up to whole chunks.
    explicit Recording(std::size_t max_rows);

    void clear();
    void append(const TelemetryRow& row);

    /// Rows are numbered from the last clear(); [first(), end()) are still held.
    std::size_t first() const { return first_; }
    std::size_t end() const { return end_; }
    std::size_t size() const { return end_ - first_; }

    /// Append rows [from, end()) of the given columns to `out` (one vector per column).
    /// `from` is clamped to first(); returns the row number the copy started at.
    std::size_t read(std::size_t from, const std::vector<int>& columns, std::vector<std::vector<double>>& out) const;

private:
    struct Chunk {
        std::array<double, kChunkRows> t;
        std::array<std::array<float, kColumnCount>, kChunkRows> values;
    };
    std::deque<std::unique_ptr<Chunk>> chunks_;
    std::size_t max_chunks_;
    std::size_t first_ = 0, end_ = 0;
};

}  // namespace pendulum
