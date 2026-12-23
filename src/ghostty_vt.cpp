#include "ghostty_vt.h"
#include "common.h"
#include <windows.h>

namespace gvt {

template <typename T>
static bool LoadSym(HMODULE mod, const char* name, T& fn) {
    fn = reinterpret_cast<T>(GetProcAddress(mod, name));
    return fn != nullptr;
}

const Api& GetApi() {
    static Api api;
    static bool tried = false;
    if (tried) return api;
    tried = true;
    EnsureEmbeddedRuntime();

    HMODULE mod = LoadLibraryW(L"ghostty-vt.dll");
    if (!mod) {
        wchar_t exePath[MAX_PATH] = {0};
        if (GetModuleFileNameW(nullptr, exePath, MAX_PATH) > 0) {
            wchar_t* slash = wcsrchr(exePath, L'\\');
            if (slash) {
                wcscpy(slash + 1, L"ghostty-vt.dll");
                mod = LoadLibraryW(exePath);
            }
        }
    }
    if (!mod) return api;

    bool ok = true;
    ok &= LoadSym(mod, "ghostty_terminal_new", api.terminal_new);
    ok &= LoadSym(mod, "ghostty_terminal_free", api.terminal_free);
    ok &= LoadSym(mod, "ghostty_terminal_resize", api.terminal_resize);
    ok &= LoadSym(mod, "ghostty_terminal_set", api.terminal_set);
    ok &= LoadSym(mod, "ghostty_terminal_get", api.terminal_get);
    ok &= LoadSym(mod, "ghostty_terminal_vt_write", api.terminal_vt_write);
    ok &= LoadSym(mod, "ghostty_terminal_scroll_viewport", api.terminal_scroll_viewport);
    ok &= LoadSym(mod, "ghostty_terminal_grid_ref", api.terminal_grid_ref);

    ok &= LoadSym(mod, "ghostty_render_state_new", api.render_state_new);
    ok &= LoadSym(mod, "ghostty_render_state_free", api.render_state_free);
    ok &= LoadSym(mod, "ghostty_render_state_update", api.render_state_update);
    ok &= LoadSym(mod, "ghostty_render_state_clean", api.render_state_clean);
    ok &= LoadSym(mod, "ghostty_render_state_get", api.render_state_get);

    ok &= LoadSym(mod, "ghostty_render_state_row_iterator_new", api.row_iterator_new);
    ok &= LoadSym(mod, "ghostty_render_state_row_iterator_free", api.row_iterator_free);
    ok &= LoadSym(mod, "ghostty_render_state_row_iterator_next", api.row_iterator_next);
    ok &= LoadSym(mod, "ghostty_render_state_row_get", api.row_get);

    ok &= LoadSym(mod, "ghostty_render_state_row_cells_new", api.row_cells_new);
    ok &= LoadSym(mod, "ghostty_render_state_row_cells_free", api.row_cells_free);
    ok &= LoadSym(mod, "ghostty_render_state_row_cells_next", api.row_cells_next);
    ok &= LoadSym(mod, "ghostty_render_state_row_cells_get_multi", api.row_cells_get_multi);

    ok &= LoadSym(mod, "ghostty_key_encoder_new", api.key_encoder_new);
    ok &= LoadSym(mod, "ghostty_key_encoder_free", api.key_encoder_free);
    ok &= LoadSym(mod, "ghostty_key_encoder_set_from_terminal", api.key_encoder_set_from_terminal);
    ok &= LoadSym(mod, "ghostty_key_encoder_encode", api.key_encoder_encode);
    ok &= LoadSym(mod, "ghostty_key_event_new", api.key_event_new);
    ok &= LoadSym(mod, "ghostty_key_event_free", api.key_event_free);
    ok &= LoadSym(mod, "ghostty_key_event_set_action", api.key_event_set_action);
    ok &= LoadSym(mod, "ghostty_key_event_set_key", api.key_event_set_key);
    ok &= LoadSym(mod, "ghostty_key_event_set_mods", api.key_event_set_mods);
    ok &= LoadSym(mod, "ghostty_key_event_set_unshifted_codepoint", api.key_event_set_unshifted_codepoint);
    ok &= LoadSym(mod, "ghostty_key_event_set_utf8", api.key_event_set_utf8);

    ok &= LoadSym(mod, "ghostty_mouse_encoder_new", api.mouse_encoder_new);
    ok &= LoadSym(mod, "ghostty_mouse_encoder_free", api.mouse_encoder_free);
    ok &= LoadSym(mod, "ghostty_mouse_encoder_set", api.mouse_encoder_set);
    ok &= LoadSym(mod, "ghostty_mouse_encoder_set_from_terminal", api.mouse_encoder_set_from_terminal);
    ok &= LoadSym(mod, "ghostty_mouse_encoder_encode", api.mouse_encoder_encode);
    ok &= LoadSym(mod, "ghostty_mouse_event_new", api.mouse_event_new);
    ok &= LoadSym(mod, "ghostty_mouse_event_free", api.mouse_event_free);
    ok &= LoadSym(mod, "ghostty_mouse_event_set_action", api.mouse_event_set_action);
    ok &= LoadSym(mod, "ghostty_mouse_event_set_button", api.mouse_event_set_button);
    ok &= LoadSym(mod, "ghostty_mouse_event_clear_button", api.mouse_event_clear_button);
    ok &= LoadSym(mod, "ghostty_mouse_event_set_mods", api.mouse_event_set_mods);
    ok &= LoadSym(mod, "ghostty_mouse_event_set_position", api.mouse_event_set_position);

    ok &= LoadSym(mod, "ghostty_selection_gesture_new", api.selection_gesture_new);
    ok &= LoadSym(mod, "ghostty_selection_gesture_free", api.selection_gesture_free);
    ok &= LoadSym(mod, "ghostty_selection_gesture_event_new", api.gesture_event_new);
    ok &= LoadSym(mod, "ghostty_selection_gesture_event_free", api.gesture_event_free);
    ok &= LoadSym(mod, "ghostty_selection_gesture_event_set", api.gesture_event_set);
    ok &= LoadSym(mod, "ghostty_selection_gesture_event", api.selection_gesture_event);

    ok &= LoadSym(mod, "ghostty_formatter_terminal_new", api.formatter_terminal_new);
    ok &= LoadSym(mod, "ghostty_formatter_set", api.formatter_set);
    ok &= LoadSym(mod, "ghostty_formatter_format_alloc", api.formatter_format_alloc);
    ok &= LoadSym(mod, "ghostty_formatter_free", api.formatter_free);
    ok &= LoadSym(mod, "ghostty_free", api.free_mem);

    ok &= LoadSym(mod, "ghostty_paste_encode", api.paste_encode);

    ok &= LoadSym(mod, "ghostty_search_new", api.search_new);
    ok &= LoadSym(mod, "ghostty_search_free", api.search_free);
    ok &= LoadSym(mod, "ghostty_search_run", api.search_run);
    ok &= LoadSym(mod, "ghostty_search_select_next", api.search_select_next);
    ok &= LoadSym(mod, "ghostty_search_select_prev", api.search_select_prev);
    ok &= LoadSym(mod, "ghostty_search_set", api.search_set);
    ok &= LoadSym(mod, "ghostty_search_get", api.search_get);

    ok &= LoadSym(mod, "ghostty_color_palette_default", api.color_palette_default);

    api.loaded = ok;
    return api;
}

} // namespace gvt
