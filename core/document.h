#pragma once
#include <cstdint>
#include <optional>
#include <utility>
#include <variant>
#include <vector>

#include "core/guide.h"
#include "core/stroke.h"

// The sketch and its undo history. All changes go through the methods here.
class Document {
public:
    Document() = default;
    Document(std::vector<Stroke> strokes, std::optional<ExtrudedGuide> guide)
        : strokes_(std::move(strokes)), guide_(std::move(guide)) {}

    const std::vector<Stroke>& strokes() const { return strokes_; }
    const std::optional<ExtrudedGuide>& guide() const { return guide_; }
    bool empty() const { return strokes_.empty() && !guide_; }
    // Counts edits, undo and redo included.
    uint64_t changes() const { return changes_; }

    // The strokes from one pen-down; undone together.
    void addStrokes(std::vector<Stroke> strokes);
    void setGuide(ExtrudedGuide guide);

    // Return false when there is nothing to do.
    bool undo();
    bool redo();

private:
    // Undoing or redoing swaps the edit's contents with the document's, so each
    // edit holds only what the document currently lacks.
    struct StrokesEdit {
        size_t count;
        std::vector<Stroke> removed;
    };
    struct GuideEdit {
        std::optional<ExtrudedGuide> other;
    };
    using Edit = std::variant<StrokesEdit, GuideEdit>;

    void push(Edit edit);
    static bool toggle(Document& doc, std::vector<Edit>& from, std::vector<Edit>& to);

    std::vector<Stroke> strokes_;
    std::optional<ExtrudedGuide> guide_;
    std::vector<Edit> undo_, redo_;
    uint64_t changes_ = 0;
};
