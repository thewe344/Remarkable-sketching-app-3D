#include "core/document.h"

template <typename T>
void Document::Difference<T>::toggle(std::vector<T>& list) {
    if (present.empty() && absent.empty()) return;
    std::vector<std::pair<size_t, T>> taken;
    std::vector<size_t> put;
    std::vector<T> kept;
    kept.reserve(list.size() + absent.size());
    size_t at = 0, take = 0, add = 0;
    while (at < list.size() || add < absent.size()) {
        if (add < absent.size() && (absent[add].first == kept.size())) {
            put.push_back(kept.size());
            kept.push_back(std::move(absent[add++].second));
        } else if (take < present.size() && present[take] == at) {
            taken.push_back({at, std::move(list[at])});
            ++at, ++take;
        } else {
            kept.push_back(std::move(list[at++]));
        }
    }
    list = std::move(kept);
    present = std::move(put);
    absent = std::move(taken);
}

void Document::toggle(Edit& edit) {
    ++changes_;
    edit.strokes.toggle(strokes_);
    edit.shapes.toggle(shapes_);
    if (edit.changesGuide) std::swap(edit.guide, guide_);
}

void Document::apply(Edit edit) {
    toggle(edit);
    undo_.push_back(std::move(edit));
    redo_.clear();
}

void Document::add(std::vector<Stroke> strokes, std::vector<Shape> shapes) {
    if (strokes.empty() && shapes.empty()) return;
    Edit edit;
    for (size_t i = 0; i < strokes.size(); ++i)
        edit.strokes.absent.push_back({strokes_.size() + i, std::move(strokes[i])});
    for (size_t i = 0; i < shapes.size(); ++i)
        edit.shapes.absent.push_back({shapes_.size() + i, std::move(shapes[i])});
    apply(std::move(edit));
}

void Document::setGuide(ExtrudedGuide guide) {
    Edit edit;
    edit.changesGuide = true;
    edit.guide = std::move(guide);
    apply(std::move(edit));
}

void Document::replaceStrokes(std::vector<std::pair<size_t, std::vector<Stroke>>> changes) {
    if (changes.empty()) return;
    Edit edit;
    size_t added = 0;
    for (size_t i = 0; i < changes.size(); ++i) {
        size_t place = changes[i].first - i + added;
        edit.strokes.present.push_back(changes[i].first);
        for (Stroke& s : changes[i].second) edit.strokes.absent.push_back({place++, std::move(s)});
        added += changes[i].second.size();
    }
    apply(std::move(edit));
}

void Document::remove(const std::vector<size_t>& strokes, const std::vector<size_t>& shapes) {
    if (strokes.empty() && shapes.empty()) return;
    Edit edit;
    edit.strokes.present = strokes;
    edit.shapes.present = shapes;
    apply(std::move(edit));
}

void Document::change(std::vector<std::pair<size_t, Stroke>> strokes,
                      std::vector<std::pair<size_t, Shape>> shapes) {
    if (strokes.empty() && shapes.empty()) return;
    Edit edit;
    for (const auto& s : strokes) edit.strokes.present.push_back(s.first);
    for (const auto& s : shapes) edit.shapes.present.push_back(s.first);
    edit.strokes.absent = std::move(strokes);
    edit.shapes.absent = std::move(shapes);
    apply(std::move(edit));
}

void Document::setTone(size_t index, int tone) {
    Shape changed = shapes_[index];
    changed.tone = tone;
    change({}, {{index, std::move(changed)}});
}

bool Document::step(std::vector<Edit>& from, std::vector<Edit>& to) {
    if (from.empty()) return false;
    Edit edit = std::move(from.back());
    from.pop_back();
    toggle(edit);
    to.push_back(std::move(edit));
    return true;
}

bool Document::undo() { return step(undo_, redo_); }
bool Document::redo() { return step(redo_, undo_); }
