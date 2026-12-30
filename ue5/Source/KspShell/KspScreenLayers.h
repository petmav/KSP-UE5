#pragma once

#include "CoreMinimal.h"

/**
 * What of the flight screen lies over what (the ZOrder of AddViewportWidgetContent). The game's order is Main, Apps, Actions (part windows),
 * ScreenMessages, Dialogs, DragDrop, Tweening, Tooltips: the sorting layers of UIMasterController's canvases, printed by
 * Tools/print_canvas_order.py. The game's debug window is of the Dialogs layer, one step up.
 */
namespace KspScreenLayer
{
	constexpr int32 Map = 5;
	/** The cockpit's picture over the flight's (WP-UE-66). */
	constexpr int32 Interior = 6;
	constexpr int32 Hud = 10;
	constexpr int32 PartWindows = 11;
	constexpr int32 Messages = 12;
	/** The hatch window, the crew list, the question before boarding. */
	constexpr int32 Dialogs = 13;
	/** A lesson's window over the screens of the space center and the editor, whose panels lie at 10 and 15; under the menus (20). */
	constexpr int32 SceneLesson = 16;
}
