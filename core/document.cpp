#include "core/document.h"

#include <iterator>
#include <utility>

void Document::push(Edit edit) {
    ++changes_;
    undo_.push_back(std::move(edit));
    redo_.clear();
}

void Document::addStrokes(std::vector<Stroke> strokes) {
    if (strokes.empty()) return;
    push(StrokesEdit{strokes.size(), {}});
    std::move(strokes.begin(), strokes.end(), std::back_inserter(strokes_));
}

void Document::setGuide(ExtrudedGuide guide) {
    push(GuideEdit{std::exchange(guide_, std::move(guide))});
}

bool Document::toggle(Document& doc, std::vector<Edit>& from, std::vector<Edit>& to) {
    if (from.empty()) return false;
    ++doc.changes_;
    Edit edit = std::move(from.back());
    from.pop_back();
    if (auto* g = std::get_if<GuideEdit>(&edit)) {
        std::swap(g->other, doc.guide_);
    } else {
        auto& s = std::get<StrokesEdit>(edit);
        if (s.removed.empty()) {
            auto first = doc.strokes_.end() - static_cast<std::ptrdiff_t>(s.count);
            std::move(first, doc.strokes_.end(), std::back_inserter(s.removed));
            doc.strokes_.erase(first, doc.strokes_.end());
        } else {
            std::move(s.removed.begin(), s.removed.end(), std::back_inserter(doc.strokes_));
            s.removed.clear();
        }
    }
    to.push_back(std::move(edit));
    return true;
}

bool Document::undo() { return toggle(*this, undo_, redo_); }
bool Document::redo() { return toggle(*this, redo_, undo_); }
