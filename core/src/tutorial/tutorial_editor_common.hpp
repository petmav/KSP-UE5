// WP-57b / WP-57c, private to src/tutorial: what the three construction lessons read of the editor and do to it
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "ksp/editor/editor_logic.hpp"
#include "ksp/editor/part_catalog.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/parts/part_loader.hpp"
#include "tutorial_lessons.hpp"

namespace ksp::tutorial::editorlesson {

using Filter = std::function<bool(const std::string&)>;

inline bool Pod(const std::string& n) { return n == "mk1pod" || n == "mk1pod.v2"; }
inline const std::string& NameOf(const Part* p) { return p->partInfo->name; }
inline EditorLogic* Logic() { return EditorLogic::fetch; }
inline std::vector<Part*> Sorted() {
    return Logic() != nullptr && Logic()->ship != nullptr ? Logic()->getSortedShipList() : std::vector<Part*>();
}
// Part.FindAttachNode(id).attachedPart
inline Part* At(Part* p, const char* node) {
    AttachNode* n = p->FindAttachNode(node);
    return n != nullptr ? n->attachedPart : nullptr;
}
// EditorLogic.CountAllSceneParts(includeSelected: false) (EditorLogic.cs:5421)
int SceneParts();
// ExcludeFilters of a page: the parts the list shows ({}: every part)
inline void Show(const Filter& keep) {
    if (!keep) {
        EditorPartCatalog::lessonFilter = nullptr;
        return;
    }
    EditorPartCatalog::lessonFilter = [keep](const AvailablePart& a) { return keep(a.name); };
}
inline void ShowNone() { Show([](const std::string&) { return false; }); }

}  // namespace ksp::tutorial::editorlesson
