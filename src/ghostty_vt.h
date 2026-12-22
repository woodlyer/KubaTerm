#pragma once
#include <cstddef>
#include <cstdint>

// Minimal C++ dynamic binding for libghostty-vt (ghostty-vt.dll).
// ABI definitions match ghostty-vt 1.0 (x64 Windows).

namespace gvt {

constexpr int Success = 0;
constexpr int NoValue = -4;

// GhosttyTerminalOption
constexpr int TerminalOptUserdata = 1;
constexpr int TerminalOptWritePty = 2;
constexpr int TerminalOptBell = 3;
constexpr int TerminalOptSize = 7;
constexpr int TerminalOptDeviceAttributes = 9;
constexpr int TerminalOptColorForeground = 12;
constexpr int TerminalOptColorBackground = 13;
constexpr int TerminalOptColorCursor = 14;
constexpr int TerminalOptColorPalette = 15;
constexpr int TerminalOptSelection = 22;
constexpr int TerminalOptScrollbackMaxBytes = 28;
constexpr int TerminalOptScrollbackMaxLines = 29;

// GhosttyTerminalData
constexpr int TerminalDataActiveScreen = 6;
constexpr int TerminalDataKittyKeyboardFlags = 8;
constexpr int TerminalDataScrollbar = 9;
constexpr int TerminalDataMouseTracking = 11;
constexpr int TerminalDataSelection = 31;
constexpr int TerminalDataMode = 37;

constexpr int ScreenAlternate = 1;
constexpr uint16_t ModeBracketedPaste = 2004;
constexpr uint16_t ModeFocusEvent = 1004;

// GhosttyScrollViewportTag
constexpr int ScrollViewportBottom = 1;
constexpr int ScrollViewportDelta = 2;
constexpr int ScrollViewportRow = 3;

// GhosttyRenderStateData
constexpr int RenderDataCols = 1;
constexpr int RenderDataRows = 2;
constexpr int RenderDataDirty = 3;
constexpr int RenderDataRowIterator = 4;
constexpr int RenderDataCursor = 18;
constexpr int RenderDataColors = 19;

constexpr int DirtyFalse = 0;
constexpr int DirtyFull = 2;

// GhosttyRenderStateRowData / RowCellsData
constexpr int RowDataDirty = 1;
constexpr int RowDataCells = 3;
constexpr int CellDataStyle = 2;
constexpr int CellDataGraphemesBuf = 4;
constexpr int CellDataSelected = 7;

constexpr uint8_t StyleColorPalette = 1;
constexpr uint8_t StyleColorRgb = 2;

constexpr uint16_t StyleFlagBold = 1 << 0;
constexpr uint16_t StyleFlagItalic = 1 << 1;
constexpr uint16_t StyleFlagFaint = 1 << 2;
constexpr uint16_t StyleFlagInverse = 1 << 4;
constexpr uint16_t StyleFlagInvisible = 1 << 5;
constexpr uint16_t StyleFlagStrikethrough = 1 << 6;
constexpr uint16_t StyleFlagOverline = 1 << 7;
constexpr int StyleUnderlineShift = 8;
constexpr uint16_t StyleUnderlineMask = 0x7 << StyleUnderlineShift;

// GhosttyKeyAction / Mods / Keys
constexpr int KeyActionRelease = 0;
constexpr int KeyActionPress = 1;
constexpr int KeyActionRepeat = 2;

constexpr uint16_t ModShift = 1 << 0;
constexpr uint16_t ModControl = 1 << 1;
constexpr uint16_t ModAlt = 1 << 2;
constexpr uint16_t ModSuper = 1 << 3;

// GhosttyKey enum values
enum Key : int {
    KeyUnidentified = 0,
    KeyBackquote = 1,
    KeyBackslash = 2,
    KeyBracketLeft = 3,
    KeyBracketRight = 4,
    KeyComma = 5,
    KeyDigit0 = 6, KeyDigit1 = 7, KeyDigit2 = 8, KeyDigit3 = 9, KeyDigit4 = 10,
    KeyDigit5 = 11, KeyDigit6 = 12, KeyDigit7 = 13, KeyDigit8 = 14, KeyDigit9 = 15,
    KeyEqual = 16,
    KeyA = 20, KeyB = 21, KeyC = 22, KeyD = 23, KeyE = 24, KeyF = 25, KeyG = 26, KeyH = 27,
    KeyI = 28, KeyJ = 29, KeyK = 30, KeyL = 31, KeyM = 32, KeyN = 33, KeyO = 34, KeyP = 35,
    KeyQ = 36, KeyR = 37, KeyS = 38, KeyT = 39, KeyU = 40, KeyV = 41, KeyW = 42, KeyX = 43,
    KeyY = 44, KeyZ = 45,
    KeyMinus = 46,
    KeyPeriod = 47,
    KeyQuote = 48,
    KeySemicolon = 49,
    KeySlash = 50,
    KeyBackspace = 53,
    KeyEnter = 58,
    KeySpace = 63,
    KeyTab = 64,
    KeyDelete = 68,
    KeyEnd = 69,
    KeyHome = 71,
    KeyInsert = 72,
    KeyPageDown = 73,
    KeyPageUp = 74,
    KeyArrowDown = 75,
    KeyArrowLeft = 76,
    KeyArrowRight = 77,
    KeyArrowUp = 78,
    KeyEscape = 120,
    KeyF1 = 121, KeyF2 = 122, KeyF3 = 123, KeyF4 = 124, KeyF5 = 125, KeyF6 = 126,
    KeyF7 = 127, KeyF8 = 128, KeyF9 = 129, KeyF10 = 130, KeyF11 = 131, KeyF12 = 132,
};

// Selection / Gesture / Formatter / Search / Mouse
constexpr int PointTagActive = 0;
constexpr int PointTagViewport = 1;
constexpr int PointTagScreen = 2;

constexpr int GestureEventPress = 0;
constexpr int GestureEventRelease = 1;
constexpr int GestureEventDrag = 2;
constexpr int GestureOptRef = 1;
constexpr int GestureOptPosition = 2;
constexpr int GestureOptRepeatDistance = 3;
constexpr int GestureOptTimeNs = 4;
constexpr int GestureOptRepeatIntervalNs = 5;
constexpr int GestureOptGeometry = 9;

constexpr int FormatterOptEmit = 1;
constexpr int FormatterOptUnwrap = 2;
constexpr int FormatterOptTrim = 3;
constexpr int FormatterOptSelection = 4;
constexpr int FormatterFormatPlain = 0;

constexpr int SearchOptNeedle = 1;
constexpr int SearchDataTotalMatches = 3;
constexpr int SearchDataSelectedIndex = 4;
constexpr int SearchDataSelectedMatch = 5;

constexpr int MouseEncoderOptSize = 3;
constexpr int MouseEncoderOptAnyButtonPressed = 4;
constexpr int MouseActionPress = 0;
constexpr int MouseActionRelease = 1;
constexpr int MouseActionMotion = 2;
constexpr int MouseButtonNone = 0;
constexpr int MouseButtonLeft = 1;
constexpr int MouseButtonRight = 2;
constexpr int MouseButtonMiddle = 3;
constexpr int MouseButtonWheelUp = 4;
constexpr int MouseButtonWheelDown = 5;

struct Rgb {
    uint8_t r, g, b;
    uint32_t toU32() const { return ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b; }
    static Rgb fromU32(uint32_t c) { return Rgb{(uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c}; }
};

struct StyleColor {
    uint8_t tag;
    uint8_t v0, v1, v2;
};

struct Style {
    StyleColor fg;
    StyleColor bg;
    StyleColor underline;
    uint16_t flags;
    uint16_t reserved;
};

struct RenderCursor {
    size_t size;
    uint8_t viewport_has_value;
    uint16_t viewport_x;
    uint16_t viewport_y;
    uint8_t wide_tail;
    uint8_t visible;
    uint8_t blinking;
    uint8_t password_input;
    int32_t visual_style;
};

struct RenderColors {
    size_t size;
    Rgb background;
    Rgb foreground;
    Rgb cursor;
    uint8_t cursor_has_value;
    uint8_t palette[256 * 3];

    uint32_t paletteColor(uint8_t idx) const {
        size_t o = (size_t)idx * 3;
        return ((uint32_t)palette[o] << 16) | ((uint32_t)palette[o + 1] << 8) | (uint32_t)palette[o + 2];
    }
};

struct NativeString {
    const uint8_t* ptr;
    size_t len;
};

struct CodepointBuffer {
    uint32_t* ptr;
    size_t capacity;
    size_t len;
};

struct ScrollViewport {
    int32_t tag;
    intptr_t delta;
    uint64_t padding;
};

struct Scrollbar {
    uint64_t total;
    uint64_t offset;
    uint64_t length;
};

struct GridRef {
    intptr_t node;
    uint16_t x;
    uint16_t y;
};

struct Selection {
    GridRef start;
    GridRef end;
    uint8_t rectangle;
};

struct Point {
    int32_t tag;
    int32_t reserved;
    uint16_t x;
    uint32_t y;
    uint64_t padding;
};

struct SurfacePosition {
    double x;
    double y;
};

struct GestureGeometry {
    uint32_t columns;
    uint32_t cell_width;
    uint32_t padding_left;
    uint32_t screen_height;
};

struct ModeConfig {
    uint16_t mode;
    uint8_t value;
};

struct MouseEncoderSize {
    size_t size;
    uint32_t screen_width;
    uint32_t screen_height;
    uint32_t cell_width;
    uint32_t cell_height;
    uint32_t padding_top;
    uint32_t padding_bottom;
    uint32_t padding_right;
    uint32_t padding_left;
};

struct MousePosition {
    float x;
    float y;
};

struct SizeReport {
    uint16_t rows;
    uint16_t columns;
    uint32_t cell_width;
    uint32_t cell_height;
};

struct DeviceAttributes {
    uint16_t conformance_level;
    uint16_t features[64];
    uint64_t feature_count;
    uint16_t device_type;
    uint16_t firmware_version;
    uint16_t rom_cartridge;
    uint32_t unit_id;
};

using WritePtyCallback = void(*)(intptr_t terminal, intptr_t userdata, const uint8_t* data, size_t len);
using BellCallback = void(*)(intptr_t terminal, intptr_t userdata);
using SizeCallback = uint8_t(*)(intptr_t terminal, intptr_t userdata, SizeReport* out);
using DeviceAttributesCallback = uint8_t(*)(intptr_t terminal, intptr_t userdata, DeviceAttributes* out);

struct Api {
    bool loaded = false;

    int (*terminal_new)(intptr_t alloc, intptr_t* term, uint16_t cols, uint16_t rows) = nullptr;
    void (*terminal_free)(intptr_t term) = nullptr;
    int (*terminal_resize)(intptr_t term, uint16_t cols, uint16_t rows, uint32_t cellW, uint32_t cellH) = nullptr;
    int (*terminal_set)(intptr_t term, int opt, const void* val) = nullptr;
    int (*terminal_get)(intptr_t term, int data, void* out) = nullptr;
    void (*terminal_vt_write)(intptr_t term, const uint8_t* data, size_t len) = nullptr;
    int (*terminal_scroll_viewport)(intptr_t term, ScrollViewport behavior) = nullptr;
    int (*terminal_grid_ref)(intptr_t term, Point pt, GridRef* out) = nullptr;

    int (*render_state_new)(intptr_t alloc, intptr_t* state) = nullptr;
    void (*render_state_free)(intptr_t state) = nullptr;
    int (*render_state_update)(intptr_t state, intptr_t term) = nullptr;
    int (*render_state_clean)(intptr_t state) = nullptr;
    int (*render_state_get)(intptr_t state, int data, void* out) = nullptr;

    int (*row_iterator_new)(intptr_t alloc, intptr_t* it) = nullptr;
    void (*row_iterator_free)(intptr_t it) = nullptr;
    uint8_t (*row_iterator_next)(intptr_t it) = nullptr;
    int (*row_get)(intptr_t it, int data, void* out) = nullptr;

    int (*row_cells_new)(intptr_t alloc, intptr_t* cells) = nullptr;
    void (*row_cells_free)(intptr_t cells) = nullptr;
    uint8_t (*row_cells_next)(intptr_t cells) = nullptr;
    int (*row_cells_get_multi)(intptr_t cells, size_t count, const int* keys, void** values, size_t* written) = nullptr;

    int (*key_encoder_new)(intptr_t alloc, intptr_t* enc) = nullptr;
    void (*key_encoder_free)(intptr_t enc) = nullptr;
    int (*key_encoder_set_from_terminal)(intptr_t enc, intptr_t term) = nullptr;
    int (*key_encoder_encode)(intptr_t enc, intptr_t ev, uint8_t* buf, size_t cap, size_t* written) = nullptr;
    int (*key_event_new)(intptr_t alloc, intptr_t* ev) = nullptr;
    void (*key_event_free)(intptr_t ev) = nullptr;
    int (*key_event_set_action)(intptr_t ev, int action) = nullptr;
    int (*key_event_set_key)(intptr_t ev, int key) = nullptr;
    int (*key_event_set_mods)(intptr_t ev, uint16_t mods) = nullptr;
    int (*key_event_set_unshifted_codepoint)(intptr_t ev, uint32_t cp) = nullptr;
    int (*key_event_set_utf8)(intptr_t ev, NativeString text) = nullptr;

    int (*mouse_encoder_new)(intptr_t alloc, intptr_t* enc) = nullptr;
    void (*mouse_encoder_free)(intptr_t enc) = nullptr;
    int (*mouse_encoder_set)(intptr_t enc, int opt, const void* val) = nullptr;
    int (*mouse_encoder_set_from_terminal)(intptr_t enc, intptr_t term) = nullptr;
    int (*mouse_encoder_encode)(intptr_t enc, intptr_t ev, uint8_t* buf, size_t cap, size_t* written) = nullptr;
    int (*mouse_event_new)(intptr_t alloc, intptr_t* ev) = nullptr;
    void (*mouse_event_free)(intptr_t ev) = nullptr;
    int (*mouse_event_set_action)(intptr_t ev, int action) = nullptr;
    int (*mouse_event_set_button)(intptr_t ev, int button) = nullptr;
    int (*mouse_event_clear_button)(intptr_t ev) = nullptr;
    int (*mouse_event_set_mods)(intptr_t ev, uint16_t mods) = nullptr;
    int (*mouse_event_set_position)(intptr_t ev, MousePosition pos) = nullptr;

    int (*selection_gesture_new)(intptr_t alloc, intptr_t* g) = nullptr;
    void (*selection_gesture_free)(intptr_t g, intptr_t term) = nullptr;
    int (*gesture_event_new)(intptr_t alloc, intptr_t* ev, int type) = nullptr;
    void (*gesture_event_free)(intptr_t ev) = nullptr;
    int (*gesture_event_set)(intptr_t ev, int opt, const void* val) = nullptr;
    int (*selection_gesture_event)(intptr_t g, intptr_t term, intptr_t ev, Selection* out) = nullptr;

    int (*formatter_terminal_new)(intptr_t alloc, intptr_t* fmt, intptr_t term) = nullptr;
    int (*formatter_set)(intptr_t fmt, int opt, const void* val) = nullptr;
    int (*formatter_format_alloc)(intptr_t fmt, intptr_t alloc, uint8_t** out, size_t* len) = nullptr;
    void (*formatter_free)(intptr_t fmt) = nullptr;
    void (*free_mem)(intptr_t alloc, uint8_t* ptr, size_t len) = nullptr;

    int (*paste_encode)(const uint8_t* data, size_t len, uint8_t bracketed, uint8_t* buf, size_t cap, size_t* written) = nullptr;

    int (*search_new)(intptr_t alloc, intptr_t* s, intptr_t term) = nullptr;
    void (*search_free)(intptr_t s) = nullptr;
    int (*search_run)(intptr_t s) = nullptr;
    int (*search_select_next)(intptr_t s) = nullptr;
    int (*search_select_prev)(intptr_t s) = nullptr;
    int (*search_set)(intptr_t s, int opt, const void* val) = nullptr;
    int (*search_get)(intptr_t s, int data, void* out) = nullptr;

    void (*color_palette_default)(Rgb* out) = nullptr;
};

const Api& GetApi();

} // namespace gvt
