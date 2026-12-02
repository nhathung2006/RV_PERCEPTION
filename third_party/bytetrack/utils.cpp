#include "BYTETracker.h"
#include "lapjv.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace rvp::bytetrack {
float iou(const Box& a, const Box& b) {
    // Preserve ByteTrack's upstream inclusive IoU convention in original coordinates.
    const double width = double(std::min(a.x2, b.x2)) - std::max(a.x1, b.x1) + 1;
    const double height = double(std::min(a.y2, b.y2)) - std::max(a.y1, b.y1) + 1;
    if (width <= 0 || height <= 0) return 0;
    const double intersection = width * height;
    const double area_a = (double(a.x2) - a.x1 + 1) * (double(a.y2) - a.y1 + 1);
    const double area_b = (double(b.x2) - b.x1 + 1) * (double(b.y2) - b.y1 + 1);
    return static_cast<float>(intersection / (area_a + area_b - intersection));
}

Costs iou_distance(const std::vector<STrack*>& tracks, const std::vector<Detection>& detections) {
    Costs costs(tracks.size(), std::vector<float>(detections.size()));
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        for (std::size_t j = 0; j < detections.size(); ++j) {
            costs[i][j] = 1 - iou(tracks[i]->box, detections[j].box);
        }
    }
    return costs;
}

Assignment linear_assignment(const Costs& costs, std::size_t columns, float cost_limit) {
    Assignment result;
    const std::size_t rows = costs.size();
    std::vector<bool> column_matched(columns, false);
    if (rows != 0 && columns != 0) {
        const auto max_index = static_cast<std::size_t>(std::numeric_limits<int>::max());
        if (rows > max_index || columns > max_index - rows) {
            throw std::length_error("ByteTrack assignment matrix exceeds LAPJV index range");
        }
        const std::size_t n = rows + columns;
        std::vector<double> values;
        if (n > values.max_size() / n) throw std::length_error("ByteTrack assignment matrix is too large");

        // As upstream, dummy rows and columns let LAPJV leave either side unmatched.
        // The small epsilon makes pairs exactly at the threshold eligible.
        values.resize(n * n, (double(cost_limit) + 1e-9) / 2);
        std::vector<double*> row_pointers(n);
        for (std::size_t i = 0; i < n; ++i) {
            row_pointers[i] = values.data() + i * n;
            if (i >= rows) std::fill(row_pointers[i] + columns, row_pointers[i] + n, 0);
        }
        for (std::size_t i = 0; i < rows; ++i) {
            for (std::size_t j = 0; j < columns; ++j) {
                const float cost = costs[i][j];
                row_pointers[i][j] = std::isfinite(cost) && cost <= cost_limit ? cost : forbidden_cost;
            }
        }
        std::vector<int> row_solution(n), column_solution(n);
        if (lapjv_internal(static_cast<unsigned int>(n), row_pointers.data(),
                           row_solution.data(), column_solution.data()) != 0) {
            throw std::runtime_error("ByteTrack LAPJV assignment failed");
        }
        for (std::size_t i = 0; i < rows; ++i) {
            const int assigned = row_solution[i];
            if (assigned >= 0 && static_cast<std::size_t>(assigned) < columns) {
                const auto j = static_cast<std::size_t>(assigned);
                if (!column_matched[j] && column_solution[j] == static_cast<int>(i) &&
                    std::isfinite(costs[i][j]) && costs[i][j] <= cost_limit) {
                    result.matches.emplace_back(i, j);
                    column_matched[j] = true;
                    continue;
                }
            }
            result.unmatched_tracks.push_back(i);
        }
    } else {
        for (std::size_t i = 0; i < rows; ++i) result.unmatched_tracks.push_back(i);
    }
    for (std::size_t j = 0; j < columns; ++j) {
        if (!column_matched[j]) result.unmatched_detections.push_back(j);
    }
    return result;
}
}
