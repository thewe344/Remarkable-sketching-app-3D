#pragma once
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include "core/guide.h"
#include "core/shape.h"
#include "core/stroke.h"

// The sketch and its undo history. All changes go through the methods here.
class Document {
public:
    Document() = default;
    Document(std::vector<Stroke> strokes, std::optional<ExtrudedGuide> guide, std::vector<Shape> shapes = {})
        : strokes_(std::move(strokes)), shapes_(std::move(shapes)), guide_(std::move(guide)) {}

    const std::vector<Stroke>& strokes() const { return strokes_; }
    const std::vector<Shape>& shapes() const { return shapes_; }
    const std::optional<ExtrudedGuide>& guide() const { return guide_; }
    bool empty() const { return strokes_.empty() && shapes_.empty() && !guide_; }
    // Counts edits, undo and redo included.
    uint64_t changes() const { return changes_; }

    // Each call is undone as a whole.
    void add(std::vector<Stroke> strokes, std::vector<Shape> shapes);
    void addStrokes(std::vector<Stroke> strokes) { add(std::move(strokes), {}); }
    void setGuide(ExtrudedGuide guide);
    // Puts other strokes, possibly none, in the place of some. In order of index.
    void replaceStrokes(std::vector<std::pair<size_t, std::vector<Stroke>>> changes);
    void removeShape(size_t index) { remove({}, {index}); }
    // Indices in ascending order.
    void remove(const std::vector<size_t>& strokes, const std::vector<size_t>& shapes);
    // New versions of what is at these indices, in ascending order.
    void change(std::vector<std::pair<size_t, Stroke>> strokes, std::vector<std::pair<size_t, Shape>> shapes);
    void setTone(size_t shape, int tone);

    // Return false when there is nothing to do.
    bool undo();
    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }
    bool redo();

private:
    // The difference between the list now and the list on the other side of the edit.
    template <typename T>
    struct Difference {
        std::vector<size_t> present;                // indices now, ascending
        std::vector<std::pair<size_t, T>> absent;   // indices afterwards, ascending
        void toggle(std::vector<T>& list);
    };
    struct Edit {
        Difference<Stroke> strokes;
        Difference<Shape> shapes;
        bool changesGuide = false;
        std::optional<ExtrudedGuide> guide;
    };

    void apply(Edit edit);  // an edit not yet made
    void toggle(Edit& edit);
    bool step(std::vector<Edit>& from, std::vector<Edit>& to);

    std::vector<Stroke> strokes_;
    std::vector<Shape> shapes_;
    std::optional<ExtrudedGuide> guide_;
    std::vector<Edit> undo_, redo_;
    uint64_t changes_ = 0;
};
