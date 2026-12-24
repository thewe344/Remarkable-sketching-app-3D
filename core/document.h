#pragma once
#include <optional>
#include <variant>
#include <vector>

#include "core/guide.h"
#include "core/stroke.h"

// The sketch and its undo history. All changes go through the methods here.
class Document {
public:
    const std::vector<Stroke>& strokes() const { return strokes_; }
    const std::optional<ExtrudedGuide>& guide() const { return guide_; }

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
};
