#include "fission/core/Timeline.h"

#include "fission/core/Parameters.h"

#include <algorithm>
#include <map>
#include <stdexcept>

namespace fission::core {

namespace {
std::ptrdiff_t offset(std::size_t index) { return static_cast<std::ptrdiff_t>(index); }
} // namespace

Feature& Timeline::insert(std::unique_ptr<Feature> feature) {
    if (!feature) {
        throw std::invalid_argument("Timeline::insert: null feature");
    }
    auto it = m_features.insert(m_features.begin() + offset(m_marker), std::move(feature));
    ++m_marker;
    return **it;
}

void Timeline::remove(std::size_t index) {
    if (index >= m_features.size()) {
        throw std::out_of_range("Timeline::remove");
    }
    m_features.erase(m_features.begin() + offset(index));
    if (m_marker > index) {
        --m_marker;
    }
}

void Timeline::move(std::size_t from, std::size_t to) {
    if (from >= m_features.size() || to >= m_features.size()) {
        throw std::out_of_range("Timeline::move");
    }
    auto feature = std::move(m_features[from]);
    m_features.erase(m_features.begin() + offset(from));
    m_features.insert(m_features.begin() + offset(to), std::move(feature));
}

void Timeline::setMarker(std::size_t marker) { m_marker = std::min(marker, m_features.size()); }

namespace {

class Computed : public ComputeContext {
public:
    explicit Computed(const Parameters* parameters) : m_parameters(parameters) {}
    [[nodiscard]] const Feature* earlier(const std::string& id) const override {
        const auto it = m_done.find(id);
        return it == m_done.end() ? nullptr : it->second;
    }
    [[nodiscard]] std::optional<double> parameter(const std::string& name) const override {
        return m_parameters == nullptr ? std::nullopt : m_parameters->value(name);
    }
    void add(const Feature& f) { m_done[f.id()] = &f; }

private:
    const Parameters* m_parameters;
    std::map<std::string, const Feature*> m_done;
};

} // namespace

const Feature* Timeline::find(const std::string& id) const {
    for (const auto& f : m_features) {
        if (f->id() == id) {
            return f.get();
        }
    }
    return nullptr;
}

Feature* Timeline::find(const std::string& id) {
    return const_cast<Feature*>(static_cast<const Timeline*>(this)->find(id));
}

int Timeline::indexOf(const Feature& feature) const {
    for (std::size_t i = 0; i < m_features.size(); ++i) {
        if (m_features[i].get() == &feature) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

kernel::Shape Timeline::recompute(const Parameters* parameters) {
    kernel::Shape body;
    Computed context(parameters);
    for (std::size_t i = 0; i < m_marker; ++i) {
        Feature& feature = *m_features[i];
        if (!feature.isSuppressed()) {
            body = feature.compute(body, context);
            context.add(feature);
        }
    }
    return body;
}

} // namespace fission::core
