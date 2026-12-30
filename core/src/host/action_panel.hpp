// The action group editor's view model behind kspcore_editor.h: the group list, the two columns and the commands 170..180, over
// EditorActionGroups. Shared by the vehicle editor (WP-40d) and the flight's panel (WP-43d).
#pragma once

#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <vector>

#include "ksp/editor/editor_action_groups.hpp"
#include "kspcore/kspcore_editor.h"

struct kspcore_command;

namespace ksp {
class Part;
}

namespace ksp::host {

class ActionPanelView {
public:
    EditorActionGroups& groups;
    std::function<Part*(uint32_t)> partById;       // the ids the commands and rows carry; null: no such part
    std::function<uint32_t(const Part&)> partId;
    std::function<bool()> unlocked;                // the building's level allows action groups
    std::function<bool()> present;                 // there is a ship to show

    explicit ActionPanelView(EditorActionGroups& g) : groups(g) {}

    static bool IsCommand(int kind) { return kind >= KSPCORE_CMD_EDITOR_ACTION_PART && kind <= KSPCORE_CMD_EDITOR_AXIS_OPTION; }
    void Command(const kspcore_command& c);  // throws on a refused one

    size_t Groups(const kspcore_editor_action_group** out);
    bool Panel(kspcore_editor_action_panel& out);
    size_t GroupActions(int set, const kspcore_editor_action_item** out);
    size_t SelectedActions(const kspcore_editor_action_item** out);
    size_t ActionsOfPart(uint32_t id, const kspcore_editor_action_item** out);

private:
    kspcore_editor_action_item Item(std::deque<std::string>& pool, const EditorActionGroups::Item& in);
    size_t Hand(std::vector<kspcore_editor_action_item>& view, std::deque<std::string>& pool,
                const std::vector<EditorActionGroups::Item>& items, const kspcore_editor_action_item** out);
    Part& Require(int id);

    std::deque<std::string> groupText_, itemText_, selectedText_, partText_, panelText_;
    std::vector<kspcore_editor_action_group> groupView_;
    std::vector<kspcore_editor_action_item> columnView_, selectedView_, partView_;
    std::vector<uint32_t> selectedIds_;
};

}  // namespace ksp::host
