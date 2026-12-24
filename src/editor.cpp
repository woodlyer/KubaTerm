#include "editor.h"
#include <commctrl.h>
#include <Scintilla.h>
#include "markdown.h"
#include "webview_preview.h"
#include <windowsx.h>
#include <unordered_set>
#include <vector>

static const wchar_t* kEditorClass = L"KubaTermEditorWindow";
static const wchar_t* kGutterClass = L"KubaTermEditorGutter";
static const wchar_t* kViewTabsClass = L"KubaTermEditorViewTabs";
static const int IDC_ED_TEXT = 2301;
static const int IDC_ED_SAVE = 2302;
static const int IDC_ED_CLOSE = 2303;
static const int IDC_ED_STATUS = 2304;
static const int IDC_ED_GUTTER = 2305;
static const int IDC_ED_FIND = 2306;
static const int IDC_ED_SYNTAX = 2307;
static const int IDC_ED_VIEWTABS = 2308;
static const int IDC_ED_PREVIEW = 2309;
static const int IDM_ED_SAVE = 2401;
static const int IDM_ED_CLOSE = 2402;
static const int IDM_ED_UNDO = 2403;
static const int IDM_ED_REDO = 2404;
static const int IDM_ED_CUT = 2405;
static const int IDM_ED_COPY = 2406;
static const int IDM_ED_PASTE = 2407;
static const int IDM_ED_SELECTALL = 2408;
static const int IDM_ED_FIND = 2409;
static const int IDM_ED_READONLY = 2410;
static const int IDM_ED_ZOOMIN = 2411;
static const int IDM_ED_ZOOMOUT = 2412;
static const int IDM_ED_ZOOMRESET = 2413;
static const int IDM_ED_WORDWRAP = 2414;
static const int IDM_ED_EOL = 2415;
static const int IDM_ED_TRIM = 2416;
static const int IDM_ED_TABS = 2417;
static const int IDM_ED_FINDNEXT = 2418;
static const int IDM_ED_FINDPREV = 2419;
static const int IDM_ED_SYNTAX_AUTO = 2420;
static const int IDM_ED_SAVECLOSE = 2421;
static const int IDM_ED_SYNTAX_BASE = 2450;
static const int IDM_ED_VIEW_SOURCE = 2422;
static const int IDM_ED_VIEW_PREVIEW = 2423;
static const int IDM_ED_VIEW_SPLIT = 2424;
static const int kToolbarHeight = 34;
static const int kViewTabHeight = 24;

static const uint32_t C_DEFAULT = 0xD4D4D4;
static const uint32_t C_COMMENT = 0x6A9955;
static const uint32_t C_STRING = 0xCE9178;
static const uint32_t C_NUMBER = 0xB5CEA8;
static const uint32_t C_KEYWORD = 0x569CD6;
static const uint32_t C_CONTROL = 0xC586C0;
static const uint32_t C_TYPE = 0x4EC9B0;
static const uint32_t C_FUNC = 0xDCDCAA;
static const uint32_t C_PREPROC = 0xC586C0;
static const uint32_t C_ATTR = 0x9CDCFE;
static const uint32_t C_TAG = 0x569CD6;
static const uint32_t C_HEADING = 0x569CD6;
static const uint32_t C_LINK = 0x3794FF;
static const uint32_t C_VAR = 0x9CDCFE;

enum class Lang {
    Plain, Cpp, CSharp, Java, Kotlin, Go, Rust, Python, JavaScript, TypeScript,
    Php, Ruby, Perl, Lua, Shell, PowerShell, Batch, Sql, Json, Xml, Css,
    Markdown, Ini, Yaml
};

struct StyleSpan {
    int start = 0;
    int len = 0;
    uint32_t color = C_DEFAULT;
    bool underline = false;
    bool bold = false;
};

struct EditorCtx {
    HWND hwnd = nullptr;
    HWND edit = nullptr;
    HWND gutter = nullptr;
    HWND saveBtn = nullptr;
    HWND closeBtn = nullptr;
    HWND status = nullptr;
    HWND findEdit = nullptr;
    HWND tooltip = nullptr;
    HWND syntaxCombo = nullptr;
    HWND viewTabs_ = nullptr;
    HWND previewHost_ = nullptr;
    HBRUSH previewBg_ = nullptr;
    std::unique_ptr<WebViewPreview> webPreview_;
    int viewMode_ = 0; // 0 = source, 1 = preview, 2 = split
    std::vector<HWND> toolButtons;
    HMENU menu = nullptr;
    HMENU viewMenu = nullptr;
    HMENU formatMenu = nullptr;
    HMENU syntaxMenu = nullptr;
    HFONT font = nullptr;
    HFONT gutterFont = nullptr;
    HFONT uiFont = nullptr;
    std::wstring path;
    std::wstring name;
    std::function<void(const std::wstring&)> onSaved;
    bool modified = false;
    bool loading = false;
    bool coloring = false;
    bool savedOnce = false;
    bool usesCrlf = false;
    bool readOnly = false;
    bool wrap = false;
    Lang lang = Lang::Plain;
    int syntaxOverride = -1;
    int lineHeight = 19;
    int highlightTimer = 0;
};

static const Lang kSyntaxLangs[] = {
    Lang::Plain, Lang::Cpp, Lang::CSharp, Lang::Java, Lang::Kotlin, Lang::Go, Lang::Rust,
    Lang::Python, Lang::JavaScript, Lang::TypeScript, Lang::Php, Lang::Ruby, Lang::Perl,
    Lang::Lua, Lang::Shell, Lang::PowerShell, Lang::Batch, Lang::Sql, Lang::Json,
    Lang::Xml, Lang::Css, Lang::Markdown, Lang::Ini, Lang::Yaml
};

struct LangSpec {
    bool cComments = false;
    bool hashComment = false;
    bool dashComment = false;
    bool semiComment = false;
    bool batchComment = false;
    bool preprocessor = false;
    bool dollarVar = false;
    bool tripleString = false;
    bool caseInsensitive = false;
};

static const wchar_t* LangName(Lang l) {
    switch (l) {
        case Lang::Cpp: return L"C/C++";
        case Lang::CSharp: return L"C#";
        case Lang::Java: return L"Java";
        case Lang::Kotlin: return L"Kotlin";
        case Lang::Go: return L"Go";
        case Lang::Rust: return L"Rust";
        case Lang::Python: return L"Python";
        case Lang::JavaScript: return L"JavaScript";
        case Lang::TypeScript: return L"TypeScript";
        case Lang::Php: return L"PHP";
        case Lang::Ruby: return L"Ruby";
        case Lang::Perl: return L"Perl";
        case Lang::Lua: return L"Lua";
        case Lang::Shell: return L"Shell";
        case Lang::PowerShell: return L"PowerShell";
        case Lang::Batch: return L"Batch";
        case Lang::Sql: return L"SQL";
        case Lang::Json: return L"JSON";
        case Lang::Xml: return L"XML/HTML";
        case Lang::Css: return L"CSS";
        case Lang::Markdown: return L"Markdown";
        case Lang::Ini: return L"INI/Config";
        case Lang::Yaml: return L"YAML";
        default: return L"Plain Text";
    }
}

static Lang DetectLang(const std::wstring& filename) {
    std::wstring lower = ToLowerW(filename);
    std::wstring base = BaseNameW(lower);
    if (base == L"makefile" || base == L"dockerfile" || base == L"cmakelists.txt") return Lang::Shell;
    size_t dot = lower.rfind(L'.');
    if (dot == std::wstring::npos) return Lang::Plain;
    std::wstring ext = lower.substr(dot);
    static const std::map<std::wstring, Lang> kMap = {
        {L".c", Lang::Cpp}, {L".cc", Lang::Cpp}, {L".cpp", Lang::Cpp}, {L".cxx", Lang::Cpp},
        {L".h", Lang::Cpp}, {L".hh", Lang::Cpp}, {L".hpp", Lang::Cpp}, {L".hxx", Lang::Cpp}, {L".inl", Lang::Cpp},
        {L".cs", Lang::CSharp}, {L".java", Lang::Java}, {L".kt", Lang::Kotlin}, {L".kts", Lang::Kotlin},
        {L".go", Lang::Go}, {L".rs", Lang::Rust}, {L".py", Lang::Python}, {L".pyw", Lang::Python},
        {L".js", Lang::JavaScript}, {L".jsx", Lang::JavaScript}, {L".mjs", Lang::JavaScript}, {L".cjs", Lang::JavaScript},
        {L".ts", Lang::TypeScript}, {L".tsx", Lang::TypeScript},
        {L".php", Lang::Php}, {L".rb", Lang::Ruby}, {L".pl", Lang::Perl}, {L".pm", Lang::Perl},
        {L".lua", Lang::Lua}, {L".sh", Lang::Shell}, {L".bash", Lang::Shell}, {L".zsh", Lang::Shell}, {L".ksh", Lang::Shell},
        {L".ps1", Lang::PowerShell}, {L".psm1", Lang::PowerShell}, {L".bat", Lang::Batch}, {L".cmd", Lang::Batch},
        {L".sql", Lang::Sql}, {L".json", Lang::Json}, {L".xml", Lang::Xml}, {L".html", Lang::Xml},
        {L".htm", Lang::Xml}, {L".xhtml", Lang::Xml}, {L".svg", Lang::Xml}, {L".vue", Lang::Xml},
        {L".css", Lang::Css}, {L".scss", Lang::Css}, {L".less", Lang::Css},
        {L".md", Lang::Markdown}, {L".markdown", Lang::Markdown},
        {L".ini", Lang::Ini}, {L".conf", Lang::Ini}, {L".cfg", Lang::Ini}, {L".cnf", Lang::Ini},
        {L".properties", Lang::Ini}, {L".env", Lang::Ini}, {L".toml", Lang::Ini},
        {L".yml", Lang::Yaml}, {L".yaml", Lang::Yaml},
    };
    auto it = kMap.find(ext);
    return it == kMap.end() ? Lang::Plain : it->second;
}

static LangSpec SpecFor(Lang l) {
    LangSpec s;
    if (l == Lang::Cpp || l == Lang::CSharp || l == Lang::Java || l == Lang::Kotlin ||
        l == Lang::Go || l == Lang::Rust || l == Lang::JavaScript || l == Lang::TypeScript ||
        l == Lang::Php) s.cComments = true;
    if (l == Lang::Cpp || l == Lang::CSharp) s.preprocessor = true;
    if (l == Lang::Python || l == Lang::Ruby || l == Lang::Perl || l == Lang::Shell || l == Lang::PowerShell || l == Lang::Yaml || l == Lang::Ini)
        s.hashComment = true;
    if (l == Lang::Sql || l == Lang::Lua) s.dashComment = true;
    if (l == Lang::Ini) s.semiComment = true;
    if (l == Lang::Batch) s.batchComment = true;
    if (l == Lang::Shell || l == Lang::PowerShell) s.dollarVar = true;
    if (l == Lang::Python) s.tripleString = true;
    if (l == Lang::Sql) s.caseInsensitive = true;
    return s;
}

static const std::unordered_set<std::wstring>& KeywordsFor(Lang l) {
    static const std::unordered_set<std::wstring> kEmpty;
    static const std::unordered_set<std::wstring> kCpp = {
        L"auto",L"break",L"case",L"catch",L"class",L"const",L"constexpr",L"continue",L"default",L"delete",
        L"do",L"else",L"enum",L"explicit",L"export",L"extern",L"final",L"for",L"friend",L"goto",L"if",
        L"inline",L"mutable",L"namespace",L"new",L"noexcept",L"nullptr",L"operator",L"override",L"private",
        L"protected",L"public",L"register",L"return",L"sizeof",L"static",L"struct",L"switch",L"template",
        L"this",L"throw",L"try",L"typedef",L"typename",L"union",L"using",L"virtual",L"volatile",L"while",
        L"true",L"false"
    };
    static const std::unordered_set<std::wstring> kCSharp = {
        L"abstract",L"as",L"async",L"await",L"base",L"bool",L"break",L"byte",L"case",L"catch",L"char",
        L"checked",L"class",L"const",L"continue",L"decimal",L"default",L"delegate",L"do",L"double",L"else",
        L"enum",L"event",L"explicit",L"extern",L"false",L"finally",L"fixed",L"float",L"for",L"foreach",
        L"get",L"goto",L"if",L"implicit",L"in",L"int",L"interface",L"internal",L"is",L"lock",L"long",
        L"namespace",L"new",L"null",L"object",L"operator",L"out",L"override",L"params",L"partial",L"private",
        L"protected",L"public",L"readonly",L"ref",L"return",L"sbyte",L"sealed",L"set",L"short",L"sizeof",
        L"stackalloc",L"static",L"string",L"struct",L"switch",L"this",L"throw",L"true",L"try",L"typeof",
        L"uint",L"ulong",L"unchecked",L"unsafe",L"ushort",L"using",L"var",L"virtual",L"void",L"volatile",L"while",
        L"record",L"init",L"with",L"nameof",L"when"
    };
    static const std::unordered_set<std::wstring> kJava = {
        L"abstract",L"assert",L"boolean",L"break",L"byte",L"case",L"catch",L"char",L"class",L"const",
        L"continue",L"default",L"do",L"double",L"else",L"enum",L"extends",L"final",L"finally",L"float",
        L"for",L"goto",L"if",L"implements",L"import",L"instanceof",L"int",L"interface",L"long",L"native",
        L"new",L"package",L"private",L"protected",L"public",L"return",L"short",L"static",L"strictfp",
        L"super",L"switch",L"synchronized",L"this",L"throw",L"throws",L"transient",L"try",L"void",
        L"volatile",L"while",L"true",L"false",L"null",L"var",L"record",L"sealed",L"permits",L"yield"
    };
    static const std::unordered_set<std::wstring> kKotlin = {
        L"as",L"break",L"class",L"continue",L"do",L"else",L"false",L"for",L"fun",L"if",L"in",L"interface",
        L"is",L"null",L"object",L"package",L"return",L"super",L"this",L"throw",L"true",L"try",L"typealias",
        L"typeof",L"val",L"var",L"when",L"while",L"by",L"catch",L"constructor",L"delegate",L"dynamic",
        L"field",L"file",L"finally",L"get",L"import",L"init",L"param",L"property",L"receiver",L"set",
        L"setparam",L"where",L"actual",L"abstract",L"annotation",L"companion",L"const",L"crossinline",
        L"data",L"enum",L"expect",L"external",L"final",L"infix",L"inline",L"inner",L"internal",L"lateinit",
        L"noinline",L"open",L"operator",L"out",L"override",L"private",L"protected",L"public",L"reified",
        L"sealed",L"suspend",L"tailrec",L"vararg",L"it"
    };
    static const std::unordered_set<std::wstring> kGo = {
        L"break",L"default",L"func",L"interface",L"select",L"case",L"defer",L"go",L"map",L"struct",
        L"chan",L"else",L"goto",L"package",L"switch",L"const",L"fallthrough",L"if",L"range",L"type",
        L"continue",L"for",L"import",L"return",L"var",L"true",L"false",L"nil"
    };
    static const std::unordered_set<std::wstring> kRust = {
        L"as",L"async",L"await",L"break",L"const",L"continue",L"crate",L"dyn",L"else",L"enum",L"extern",
        L"false",L"fn",L"for",L"if",L"impl",L"in",L"let",L"loop",L"match",L"mod",L"move",L"mut",L"pub",
        L"ref",L"return",L"self",L"Self",L"static",L"struct",L"super",L"trait",L"true",L"type",L"unsafe",
        L"use",L"where",L"while",L"yield",L"box",L"macro",L"union"
    };
    static const std::unordered_set<std::wstring> kPython = {
        L"and",L"as",L"assert",L"async",L"await",L"break",L"class",L"continue",L"def",L"del",L"elif",
        L"else",L"except",L"finally",L"for",L"from",L"global",L"if",L"import",L"in",L"is",L"lambda",
        L"nonlocal",L"not",L"or",L"pass",L"raise",L"return",L"try",L"while",L"with",L"yield",L"None",
        L"True",L"False",L"match",L"case"
    };
    static const std::unordered_set<std::wstring> kJs = {
        L"async",L"await",L"break",L"case",L"catch",L"class",L"const",L"continue",L"debugger",L"default",
        L"delete",L"do",L"else",L"export",L"extends",L"finally",L"for",L"from",L"function",L"get",L"if",
        L"import",L"in",L"instanceof",L"let",L"new",L"of",L"return",L"set",L"static",L"super",L"switch",
        L"this",L"throw",L"try",L"typeof",L"var",L"void",L"while",L"with",L"yield",L"true",L"false",L"null",
        L"undefined",L"NaN",L"Infinity"
    };
    static const std::unordered_set<std::wstring> kTs = {
        L"abstract",L"as",L"asserts",L"async",L"await",L"break",L"case",L"catch",L"class",L"const",
        L"constructor",L"continue",L"declare",L"default",L"delete",L"do",L"else",L"enum",L"export",
        L"extends",L"false",L"finally",L"for",L"from",L"function",L"get",L"if",L"implements",L"import",
        L"in",L"infer",L"instanceof",L"interface",L"is",L"keyof",L"let",L"module",L"namespace",L"never",
        L"new",L"null",L"number",L"object",L"of",L"override",L"private",L"protected",L"public",L"readonly",
        L"return",L"set",L"static",L"string",L"super",L"switch",L"symbol",L"this",L"throw",L"true",L"try",
        L"type",L"typeof",L"undefined",L"unique",L"unknown",L"var",L"void",L"while",L"with",L"yield"
    };
    static const std::unordered_set<std::wstring> kPhp = {
        L"abstract",L"and",L"array",L"as",L"break",L"callable",L"case",L"catch",L"class",L"clone",L"const",
        L"continue",L"declare",L"default",L"die",L"do",L"echo",L"else",L"elseif",L"empty",L"enddeclare",
        L"endfor",L"endforeach",L"endif",L"endswitch",L"endwhile",L"eval",L"exit",L"extends",L"final",
        L"finally",L"fn",L"for",L"foreach",L"function",L"global",L"goto",L"if",L"implements",L"include",
        L"include_once",L"instanceof",L"insteadof",L"interface",L"isset",L"list",L"match",L"namespace",
        L"new",L"or",L"print",L"private",L"protected",L"public",L"readonly",L"require",L"require_once",
        L"return",L"static",L"switch",L"throw",L"trait",L"try",L"unset",L"use",L"var",L"while",L"xor",
        L"yield",L"true",L"false",L"null"
    };
    static const std::unordered_set<std::wstring> kRuby = {
        L"alias",L"and",L"begin",L"break",L"case",L"class",L"def",L"defined?",L"do",L"else",L"elsif",
        L"end",L"ensure",L"false",L"for",L"if",L"in",L"module",L"next",L"nil",L"not",L"or",L"redo",
        L"rescue",L"retry",L"return",L"self",L"super",L"then",L"true",L"undef",L"unless",L"until",L"when",
        L"while",L"yield",L"attr_accessor",L"attr_reader",L"attr_writer",L"require",L"include",L"extend"
    };
    static const std::unordered_set<std::wstring> kPerl = {
        L"my",L"our",L"local",L"sub",L"if",L"elsif",L"else",L"unless",L"while",L"until",L"for",L"foreach",
        L"do",L"last",L"next",L"redo",L"return",L"use",L"require",L"package",L"BEGIN",L"END",L"and",L"or",
        L"not",L"eq",L"ne",L"lt",L"gt",L"le",L"ge",L"cmp",L"print",L"printf",L"say",L"die",L"warn",
        L"defined",L"undef",L"ref",L"bless",L"open",L"close",L"chomp",L"split",L"join",L"push",L"pop"
    };
    static const std::unordered_set<std::wstring> kLua = {
        L"and",L"break",L"do",L"else",L"elseif",L"end",L"false",L"for",L"function",L"goto",L"if",L"in",
        L"local",L"nil",L"not",L"or",L"repeat",L"return",L"then",L"true",L"until",L"while"
    };
    static const std::unordered_set<std::wstring> kShell = {
        L"if",L"then",L"else",L"elif",L"fi",L"for",L"while",L"until",L"do",L"done",L"case",L"esac",L"in",
        L"function",L"return",L"break",L"continue",L"export",L"local",L"readonly",L"declare",L"unset",
        L"set",L"source",L"alias",L"cd",L"echo",L"printf",L"exit",L"test",L"time",L"select",L"shift"
    };
    static const std::unordered_set<std::wstring> kPs = {
        L"begin",L"break",L"catch",L"class",L"continue",L"data",L"do",L"dynamicparam",L"else",L"elseif",
        L"end",L"enum",L"exit",L"filter",L"finally",L"for",L"foreach",L"from",L"function",L"if",L"in",
        L"param",L"process",L"return",L"switch",L"throw",L"trap",L"try",L"until",L"using",L"while",
        L"true",L"false",L"null",L"workflow",L"parallel",L"sequence",L"inlinescript"
    };
    static const std::unordered_set<std::wstring> kBatch = {
        L"echo",L"set",L"setlocal",L"endlocal",L"if",L"else",L"for",L"in",L"do",L"goto",L"call",L"exit",
        L"rem",L"not",L"exist",L"defined",L"errorlevel",L"shift",L"start",L"dir",L"cd",L"copy",L"move",
        L"del",L"ren",L"md",L"rd",L"type",L"ping",L"cls",L"title",L"pause"
    };
    static const std::unordered_set<std::wstring> kSql = {
        L"select",L"from",L"where",L"insert",L"into",L"values",L"update",L"set",L"delete",L"join",L"left",
        L"right",L"inner",L"outer",L"full",L"cross",L"on",L"group",L"by",L"order",L"having",L"limit",
        L"offset",L"union",L"all",L"create",L"table",L"alter",L"drop",L"index",L"view",L"as",L"and",
        L"or",L"not",L"null",L"is",L"in",L"like",L"between",L"distinct",L"primary",L"key",L"foreign",
        L"references",L"default",L"constraint",L"begin",L"commit",L"rollback",L"case",L"when",L"then",
        L"else",L"end",L"true",L"false",L"count",L"sum",L"avg",L"min",L"max",L"exists",L"top",L"asc",L"desc"
    };
    static const std::unordered_set<std::wstring> kJson = { L"true", L"false", L"null" };
    static const std::unordered_set<std::wstring> kIni = { L"true", L"false", L"yes", L"no", L"on", L"off" };
    switch (l) {
        case Lang::Cpp: return kCpp;
        case Lang::CSharp: return kCSharp;
        case Lang::Java: return kJava;
        case Lang::Kotlin: return kKotlin;
        case Lang::Go: return kGo;
        case Lang::Rust: return kRust;
        case Lang::Python: return kPython;
        case Lang::JavaScript: return kJs;
        case Lang::TypeScript: return kTs;
        case Lang::Php: return kPhp;
        case Lang::Ruby: return kRuby;
        case Lang::Perl: return kPerl;
        case Lang::Lua: return kLua;
        case Lang::Shell: return kShell;
        case Lang::PowerShell: return kPs;
        case Lang::Batch: return kBatch;
        case Lang::Sql: return kSql;
        case Lang::Json: return kJson;
        case Lang::Ini: case Lang::Yaml: return kIni;
        default: return kEmpty;
    }
}

static const std::unordered_set<std::wstring>& TypesFor(Lang l) {
    static const std::unordered_set<std::wstring> kEmpty;
    static const std::unordered_set<std::wstring> kC = {
        L"void",L"bool",L"char",L"short",L"int",L"long",L"float",L"double",L"signed",L"unsigned",
        L"size_t",L"ssize_t",L"int8_t",L"int16_t",L"int32_t",L"int64_t",L"uint8_t",L"uint16_t",L"uint32_t",L"uint64_t",
        L"string",L"wstring",L"vector",L"map",L"set",L"unordered_map",L"unordered_set",L"shared_ptr",L"unique_ptr",
        L"optional",L"variant",L"pair",L"tuple",L"array",L"deque",L"list",L"queue",L"stack",L"string_view",L"FILE",
        L"auto",L"intptr_t",L"uintptr_t",L"wchar_t",L"char16_t",L"char32_t"
    };
    static const std::unordered_set<std::wstring> kJava = {
        L"String",L"Object",L"Integer",L"Long",L"Double",L"Float",L"Boolean",L"Character",L"Byte",L"Short",
        L"List",L"Map",L"Set",L"ArrayList",L"HashMap",L"HashSet",L"Optional",L"Stream",L"Exception",L"RuntimeException"
    };
    static const std::unordered_set<std::wstring> kGo = {
        L"string",L"bool",L"byte",L"rune",L"int",L"int8",L"int16",L"int32",L"int64",L"uint",L"uint8",
        L"uint16",L"uint32",L"uint64",L"uintptr",L"float32",L"float64",L"complex64",L"complex128",L"error",L"any"
    };
    static const std::unordered_set<std::wstring> kRust = {
        L"i8",L"i16",L"i32",L"i64",L"i128",L"isize",L"u8",L"u16",L"u32",L"u64",L"u128",L"usize",
        L"f32",L"f64",L"bool",L"char",L"str",L"String",L"Vec",L"Option",L"Result",L"Box",L"Rc",L"Arc",L"HashMap"
    };
    switch (l) {
        case Lang::Cpp: return kC;
        case Lang::CSharp: return kJava;
        case Lang::Java: case Lang::Kotlin: return kJava;
        case Lang::Go: return kGo;
        case Lang::Rust: return kRust;
        default: return kEmpty;
    }
}

static bool IsIdentStart(wchar_t c) {
    return (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z') || c == L'_' || c == L'$' || c >= 0x80;
}
static bool IsIdentPart(wchar_t c) {
    return IsIdentStart(c) || (c >= L'0' && c <= L'9');
}
static bool IsDigit(wchar_t c) { return c >= L'0' && c <= L'9'; }
static void AddSpan(std::vector<StyleSpan>& out, int start, int len, uint32_t color, bool underline = false, bool bold = false) {
    if (len <= 0) return;
    StyleSpan s; s.start = start; s.len = len; s.color = color; s.underline = underline; s.bold = bold;
    out.push_back(s);
}
static size_t SkipSpaces(const std::wstring& line, size_t i) {
    while (i < line.size() && (line[i] == L' ' || line[i] == L'\t')) ++i;
    return i;
}

static void TokenizeCssLine(const std::wstring& line, std::vector<StyleSpan>& out, int& state) {
    size_t n = line.size(), i = 0;
    while (i < n) {
        if (state == 1) {
            size_t e = line.find(L"*/", i);
            if (e == std::wstring::npos) { AddSpan(out, (int)i, (int)(n - i), C_COMMENT); return; }
            AddSpan(out, (int)i, (int)(e + 2 - i), C_COMMENT); i = e + 2; state = 0; continue;
        }
        if (line[i] == '/' && i + 1 < n && line[i + 1] == '*') { state = 1; continue; }
        if (line[i] == '/' && i + 1 < n && line[i + 1] == '/') { AddSpan(out, (int)i, (int)(n - i), C_COMMENT); return; }
        if (line[i] == '"' || line[i] == '\'') {
            wchar_t q = line[i]; size_t j = i + 1;
            while (j < n && line[j] != q) { if (line[j] == '\\' && j + 1 < n) ++j; ++j; }
            if (j < n) ++j;
            AddSpan(out, (int)i, (int)(j - i), C_STRING); i = j; continue;
        }
        if (line[i] == '#' && i + 1 < n) {
            size_t j = i + 1; while (j < n && IsIdentPart(line[j])) ++j;
            AddSpan(out, (int)i, (int)(j - i), C_NUMBER); i = j; continue;
        }
        if (IsDigit(line[i])) {
            size_t j = i; while (j < n && (IsIdentPart(line[j]) || line[j] == '.' || line[j] == '%')) ++j;
            AddSpan(out, (int)i, (int)(j - i), C_NUMBER); i = j; continue;
        }
        if (IsIdentStart(line[i])) {
            size_t j = i; while (j < n && (IsIdentPart(line[j]) || line[j] == '-')) ++j;
            size_t k = SkipSpaces(line, j);
            if (k < n && (line[k] == ':' || line[k] == '{')) {
                AddSpan(out, (int)i, (int)(j - i), (line[k] == ':') ? C_ATTR : C_TAG);
            } else {
                std::wstring word = line.substr(i, j - i);
                std::wstring lw = ToLowerW(word);
                if (lw == L"important" || lw == L"inherit" || lw == L"initial" || lw == L"none" || lw == L"auto" ||
                    lw == L"block" || lw == L"flex" || lw == L"grid" || lw == L"relative" || lw == L"absolute") {
                    AddSpan(out, (int)i, (int)(j - i), C_KEYWORD);
                }
            }
            i = j; continue;
        }
        ++i;
    }
}

static void TokenizeXmlLine(const std::wstring& line, std::vector<StyleSpan>& out, int& state) {
    size_t n = line.size(), i = 0;
    bool inTag = false;
    while (i < n) {
        if (state == 2) {
            size_t e = line.find(L"-->", i);
            if (e == std::wstring::npos) { AddSpan(out, (int)i, (int)(n - i), C_COMMENT); return; }
            AddSpan(out, (int)i, (int)(e + 3 - i), C_COMMENT); i = e + 3; state = 0; continue;
        }
        if (line.compare(i, 4, L"<!--") == 0) { state = 2; continue; }
        if (!inTag) {
            if (line[i] == '<') {
                inTag = true;
                size_t j = i + 1;
                if (j < n && (line[j] == '/' || line[j] == '!' || line[j] == '?')) ++j;
                AddSpan(out, (int)i, (int)(j - i), C_TAG);
                size_t nameStart = j;
                while (j < n && (IsIdentPart(line[j]) || line[j] == '-' || line[j] == ':')) ++j;
                if (j > nameStart) AddSpan(out, (int)nameStart, (int)(j - nameStart), C_TAG);
                i = j; continue;
            }
            ++i; continue;
        }
        if (line[i] == '>') { AddSpan(out, (int)i, 1, C_TAG); ++i; inTag = false; continue; }
        if (line[i] == '"' || line[i] == '\'') {
            wchar_t q = line[i]; size_t j = i + 1;
            while (j < n && line[j] != q) ++j;
            if (j < n) ++j;
            AddSpan(out, (int)i, (int)(j - i), C_STRING); i = j; continue;
        }
        if (IsIdentStart(line[i])) {
            size_t j = i; while (j < n && (IsIdentPart(line[j]) || line[j] == '-' || line[j] == ':')) ++j;
            size_t k = SkipSpaces(line, j);
            AddSpan(out, (int)i, (int)(j - i), (k < n && line[k] == '=') ? C_ATTR : C_DEFAULT);
            i = j; continue;
        }
        ++i;
    }
}

static void TokenizeMarkdownLine(const std::wstring& line, std::vector<StyleSpan>& out, int& state) {
    size_t n = line.size();
    size_t first = SkipSpaces(line, 0);
    if (line.compare(first, 3, L"```") == 0 || line.compare(first, 3, L"~~~") == 0) {
        state = state ? 0 : 1;
        AddSpan(out, 0, (int)n, C_COMMENT);
        return;
    }
    if (state == 1) { AddSpan(out, 0, (int)n, C_STRING); return; }
    if (first < n && line[first] == L'#') {
        AddSpan(out, 0, (int)n, C_HEADING, false, true);
        return;
    }
    size_t i = 0;
    while (i < n) {
        if (line[i] == L'`') {
            size_t j = line.find(L'`', i + 1);
            if (j == std::wstring::npos) j = n - 1;
            AddSpan(out, (int)i, (int)(j + 1 - i), C_STRING);
            i = j + 1; continue;
        }
        if (line[i] == L'[') {
            size_t rb = line.find(L']', i + 1);
            if (rb != std::wstring::npos) {
                size_t lp = line.find(L'(', rb + 1);
                if (lp != std::wstring::npos) {
                    size_t rp = line.find(L')', lp + 1);
                    if (rp != std::wstring::npos) {
                        AddSpan(out, (int)i, (int)(rb - i + 1), C_ATTR);
                        AddSpan(out, (int)lp, (int)(rp - lp + 1), C_LINK, true);
                        i = rp + 1; continue;
                    }
                }
            }
        }
        if (i + 1 < n && line[i] == L'*' && line[i + 1] == L'*') {
            size_t j = line.find(L"**", i + 2);
            if (j != std::wstring::npos) {
                AddSpan(out, (int)i, (int)(j + 2 - i), C_FUNC, false, true);
                i = j + 2; continue;
            }
        }
        ++i;
    }
}

static void TokenizeJsonLine(const std::wstring& line, std::vector<StyleSpan>& out) {
    size_t n = line.size(), i = 0;
    const auto& kw = KeywordsFor(Lang::Json);
    while (i < n) {
        if (line[i] == '"') {
            size_t j = i + 1;
            while (j < n && line[j] != '"') { if (line[j] == '\\' && j + 1 < n) ++j; ++j; }
            if (j < n) ++j;
            size_t k = SkipSpaces(line, j);
            bool isKey = (k < n && line[k] == ':');
            AddSpan(out, (int)i, (int)(j - i), isKey ? C_ATTR : C_STRING);
            i = j; continue;
        }
        if (IsDigit(line[i]) || (line[i] == '-' && i + 1 < n && IsDigit(line[i + 1]))) {
            size_t j = i + 1;
            while (j < n && (IsDigit(line[j]) || line[j] == '.' || line[j] == 'e' || line[j] == 'E' || line[j] == '+' || line[j] == '-')) ++j;
            AddSpan(out, (int)i, (int)(j - i), C_NUMBER); i = j; continue;
        }
        if (IsIdentStart(line[i])) {
            size_t j = i; while (j < n && IsIdentPart(line[j])) ++j;
            std::wstring w = line.substr(i, j - i);
            if (kw.count(ToLowerW(w))) AddSpan(out, (int)i, (int)(j - i), C_KEYWORD);
            i = j; continue;
        }
        ++i;
    }
}

static void TokenizeConfigLine(const std::wstring& line, Lang lang, std::vector<StyleSpan>& out) {
    size_t n = line.size();
    if (n == 0) return;
    size_t hash = line.find_first_of(lang == Lang::Ini ? L"#;" : L"#");
    std::wstring body = hash == std::wstring::npos ? line : line.substr(0, hash);
    if (hash != std::wstring::npos) AddSpan(out, (int)hash, (int)(n - hash), C_COMMENT);
    size_t bn = body.size();
    size_t first = SkipSpaces(body, 0);
    if (first < bn && body[first] == L'[') {
        size_t rb = body.find(L']', first);
        if (rb != std::wstring::npos) AddSpan(out, (int)first, (int)(rb + 1 - first), C_TAG);
        first = rb == std::wstring::npos ? bn : rb + 1;
    }
    size_t sep = std::wstring::npos;
    for (size_t i = first; i < bn; ++i) {
        if (lang == Lang::Ini ? body[i] == L'=' : body[i] == L':') { sep = i; break; }
        if ((body[i] == L'"' || body[i] == L'\'') && lang != Lang::Ini) break;
    }
    if (sep != std::wstring::npos) {
        if (sep > first) AddSpan(out, (int)first, (int)(sep - first), C_ATTR);
        size_t i = sep + 1;
        const auto& kw = KeywordsFor(lang);
        while (i < bn) {
            if (body[i] == L'"' || body[i] == L'\'') {
                wchar_t q = body[i]; size_t j = i + 1;
                while (j < bn && body[j] != q) { if (body[j] == L'\\' && j + 1 < bn) ++j; ++j; }
                if (j < bn) ++j;
                AddSpan(out, (int)i, (int)(j - i), C_STRING); i = j; continue;
            }
            if (IsDigit(body[i])) {
                size_t j = i; while (j < bn && (IsDigit(body[j]) || body[j] == '.')) ++j;
                AddSpan(out, (int)i, (int)(j - i), C_NUMBER); i = j; continue;
            }
            if (IsIdentStart(body[i])) {
                size_t j = i; while (j < bn && IsIdentPart(body[j])) ++j;
                std::wstring w = ToLowerW(body.substr(i, j - i));
                if (kw.count(w)) AddSpan(out, (int)i, (int)(j - i), C_KEYWORD);
                i = j; continue;
            }
            ++i;
        }
    }
}

static void TokenizeGenericLine(const std::wstring& line, Lang lang, std::vector<StyleSpan>& out, int& state) {
    const LangSpec spec = SpecFor(lang);
    const auto& kw = KeywordsFor(lang);
    const auto& types = TypesFor(lang);
    size_t n = line.size(), i = 0;
    while (i < n) {
        if (state == 1) {
            size_t e = line.find(L"*/", i);
            if (e == std::wstring::npos) { AddSpan(out, (int)i, (int)(n - i), C_COMMENT); return; }
            AddSpan(out, (int)i, (int)(e + 2 - i), C_COMMENT); i = e + 2; state = 0; continue;
        }
        if (state == 3 || state == 4) {
            const wchar_t* close = state == 3 ? L"\"\"\"" : L"'''";
            size_t e = line.find(close, i);
            if (e == std::wstring::npos) { AddSpan(out, (int)i, (int)(n - i), C_STRING); return; }
            AddSpan(out, (int)i, (int)(e + 3 - i), C_STRING); i = e + 3; state = 0; continue;
        }
        if (spec.preprocessor && line[i] == L'#' && SkipSpaces(line, 0) == i) {
            AddSpan(out, (int)i, (int)(n - i), C_PREPROC);
            return;
        }
        if (spec.cComments && line[i] == L'/' && i + 1 < n && line[i + 1] == L'/') {
            AddSpan(out, (int)i, (int)(n - i), C_COMMENT); return;
        }
        if (spec.cComments && line[i] == L'/' && i + 1 < n && line[i + 1] == L'*') {
            state = 1; ++i; continue;
        }
        if (spec.dashComment && line[i] == L'-' && i + 1 < n && line[i + 1] == L'-') {
            AddSpan(out, (int)i, (int)(n - i), C_COMMENT); return;
        }
        if (spec.hashComment && line[i] == L'#' && (i == 0 || line[i-1] == L' ' || line[i-1] == L'\t' || line[i-1] == L';')) {
            AddSpan(out, (int)i, (int)(n - i), C_COMMENT); return;
        }
        if (spec.semiComment && line[i] == L';') {
            AddSpan(out, (int)i, (int)(n - i), C_COMMENT); return;
        }
        if (spec.batchComment && (line.compare(i, 5, L"REM ") == 0 || line.compare(i, 5, L"rem ") == 0) && SkipSpaces(line, 0) == i) {
            AddSpan(out, (int)i, (int)(n - i), C_COMMENT); return;
        }
        if (spec.tripleString && (line.compare(i, 3, L"\"\"\"") == 0 || line.compare(i, 3, L"'''") == 0)) {
            state = line.compare(i, 3, L"\"\"\"") == 0 ? 3 : 4;
            ++i; continue;
        }
        if (line[i] == L'"' || line[i] == L'\'' || line[i] == L'`') {
            wchar_t q = line[i]; size_t j = i + 1;
            while (j < n && line[j] != q) {
                if (line[j] == L'\\' && j + 1 < n) ++j;
                ++j;
            }
            if (j < n) ++j;
            AddSpan(out, (int)i, (int)(j - i), C_STRING);
            i = j; continue;
        }
        if ((lang == Lang::Python || lang == Lang::Java || lang == Lang::CSharp || lang == Lang::TypeScript) && line[i] == L'@') {
            size_t j = i + 1; while (j < n && IsIdentPart(line[j])) ++j;
            if (j > i + 1) AddSpan(out, (int)i, (int)(j - i), C_ATTR);
            i = j; continue;
        }
        if (IsDigit(line[i]) && (i == 0 || !IsIdentPart(line[i - 1]))) {
            size_t j = i + 1;
            while (j < n && (IsIdentPart(line[j]) || line[j] == L'.' || line[j] == L'\'')) ++j;
            AddSpan(out, (int)i, (int)(j - i), C_NUMBER);
            i = j; continue;
        }
        if (spec.dollarVar && line[i] == L'$') {
            size_t j = i + 1;
            if (j < n && line[j] == L'{') {
                size_t e = line.find(L'}', j + 1);
                j = (e == std::wstring::npos) ? n : e + 1;
            } else {
                while (j < n && (IsIdentPart(line[j]) || line[j] == L'?' || line[j] == L'#')) ++j;
            }
            AddSpan(out, (int)i, (int)(j - i), C_VAR);
            i = j; continue;
        }
        if (IsIdentStart(line[i])) {
            size_t j = i; while (j < n && IsIdentPart(line[j])) ++j;
            std::wstring word = line.substr(i, j - i);
            std::wstring lookup = spec.caseInsensitive ? ToLowerW(word) : word;
            size_t k = SkipSpaces(line, j);
            bool call = (k < n && line[k] == L'(');
            if (kw.count(lookup)) AddSpan(out, (int)i, (int)(j - i), C_KEYWORD);
            else if (types.count(lookup)) AddSpan(out, (int)i, (int)(j - i), C_TYPE);
            else if (call) AddSpan(out, (int)i, (int)(j - i), C_FUNC);
            i = j; continue;
        }
        ++i;
    }
}

static void TokenizeLine(const std::wstring& line, EditorCtx* ctx, int& state, std::vector<StyleSpan>& out) {
    if (ctx->lang == Lang::Xml) { TokenizeXmlLine(line, out, state); return; }
    if (ctx->lang == Lang::Markdown) { TokenizeMarkdownLine(line, out, state); return; }
    if (ctx->lang == Lang::Json) { TokenizeJsonLine(line, out); return; }
    if (ctx->lang == Lang::Ini || ctx->lang == Lang::Yaml) { TokenizeConfigLine(line, ctx->lang, out); return; }
    if (ctx->lang == Lang::Css) { TokenizeCssLine(line, out, state); return; }
    TokenizeGenericLine(line, ctx->lang, out, state);
}

static sptr_t Sci(HWND h, unsigned int msg, uptr_t w = 0, sptr_t l = 0) {
    return (sptr_t)SendMessageW(h, msg, (WPARAM)w, (LPARAM)l);
}
static COLORREF SciCol(uint32_t c) {
    return RGB((c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF);
}
static int BaseStyleIndex(uint32_t c) {
    if (c == C_COMMENT) return 1;
    if (c == C_STRING) return 2;
    if (c == C_NUMBER) return 3;
    if (c == C_KEYWORD) return 4;
    if (c == C_CONTROL) return 5;
    if (c == C_TYPE) return 6;
    if (c == C_FUNC) return 7;
    if (c == C_PREPROC) return 8;
    if (c == C_ATTR) return 9;
    if (c == C_TAG) return 10;
    if (c == C_HEADING) return 11;
    if (c == C_LINK) return 12;
    if (c == C_VAR) return 13;
    return 0;
}
static const uint32_t kBaseColors[14] = {
    C_DEFAULT, C_COMMENT, C_STRING, C_NUMBER, C_KEYWORD, C_CONTROL, C_TYPE,
    C_FUNC, C_PREPROC, C_ATTR, C_TAG, C_HEADING, C_LINK, C_VAR
};
static int StyleForSpan(const StyleSpan& sp) {
    int base = BaseStyleIndex(sp.color);
    if (sp.underline || base == 12) return 15; // underlined / link style
    if (sp.bold) return 16;                    // bold heading style
    if (base == 7 && sp.bold) return 17;
    return 1 + base;
}

static bool ReadFileUtf8(const std::wstring& path, std::wstring& out, bool& usesCrlf) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(h, &sz)) { CloseHandle(h); return false; }
    std::string data;
    if (sz.QuadPart > 0) {
        if (sz.QuadPart > 64LL * 1024 * 1024) { CloseHandle(h); return false; }
        data.resize((size_t)sz.QuadPart);
        DWORD rd = 0;
        if (!ReadFile(h, data.data(), (DWORD)data.size(), &rd, nullptr)) { CloseHandle(h); return false; }
        data.resize(rd);
    }
    CloseHandle(h);
    if (data.size() >= 3 && (unsigned char)data[0] == 0xEF &&
        (unsigned char)data[1] == 0xBB && (unsigned char)data[2] == 0xBF) {
        data.erase(0, 3);
    }
    usesCrlf = data.find("\r\n") != std::string::npos;
    out = Utf8ToWide(data);
    return true;
}

static bool WriteFileUtf8Ex(const std::wstring& path, const std::wstring& text, bool usesCrlf) {
    std::wstring outText;
    outText.reserve(text.size() + 64);
    for (size_t i = 0; i < text.size(); ++i) {
        wchar_t c = text[i];
        if (c == L'\r') {
            if (i + 1 < text.size() && text[i + 1] == L'\n') ++i;
            outText += usesCrlf ? L"\r\n" : L"\n";
        } else if (c == L'\n') {
            outText += usesCrlf ? L"\r\n" : L"\n";
        } else {
            outText.push_back(c);
        }
    }
    std::string data = WideToUtf8(outText);
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD wr = 0;
    bool ok = data.empty() || (WriteFile(h, data.data(), (DWORD)data.size(), &wr, nullptr) && wr == data.size());
    CloseHandle(h);
    return ok;
}

static std::wstring GetSciTextWide(HWND sci) {
    LRESULT len = Sci(sci, SCI_GETLENGTH);
    if (len <= 0) return L"";
    std::string bytes((size_t)len + 1, '\0');
    Sci(sci, SCI_GETTEXT, (uptr_t)bytes.size(), (sptr_t)bytes.data());
    bytes.resize((size_t)len);
    return Utf8ToWide(bytes);
}

static std::wstring NormalizeSciLine(const std::wstring& text, std::vector<std::wstring>& lines) {
    lines.clear();
    std::wstring cur;
    for (size_t i = 0; i < text.size(); ++i) {
        wchar_t c = text[i];
        if (c == L'\r') {
            if (i + 1 < text.size() && text[i + 1] == L'\n') ++i;
            lines.push_back(cur);
            cur.clear();
        } else if (c == L'\n') {
            lines.push_back(cur);
            cur.clear();
        } else {
            cur.push_back(c);
        }
    }
    lines.push_back(cur);
    return text;
}

static void SetupScintillaStyles(EditorCtx* ctx) {
    HWND sci = ctx->edit;
    Sci(sci, SCI_SETCODEPAGE, SC_CP_UTF8, 0);
    Sci(sci, SCI_STYLESETFONT, STYLE_DEFAULT, (sptr_t)"Consolas");
    Sci(sci, SCI_STYLESETSIZE, STYLE_DEFAULT, 11);
    Sci(sci, SCI_STYLESETFORE, STYLE_DEFAULT, (sptr_t)SciCol(C_DEFAULT));
    Sci(sci, SCI_STYLESETBACK, STYLE_DEFAULT, (sptr_t)SciCol(0x1E1E1E));
    Sci(sci, SCI_STYLECLEARALL, 0, 0);
    for (int base = 0; base < 14; ++base) {
        int id = 1 + base;
        Sci(sci, SCI_STYLESETFORE, id, (sptr_t)SciCol(kBaseColors[base]));
        Sci(sci, SCI_STYLESETBACK, id, (sptr_t)SciCol(0x1E1E1E));
        Sci(sci, SCI_STYLESETFONT, id, (sptr_t)"Consolas");
        Sci(sci, SCI_STYLESETSIZE, id, 11);
    }
    Sci(sci, SCI_STYLESETFORE, 15, (sptr_t)SciCol(C_LINK));
    Sci(sci, SCI_STYLESETUNDERLINE, 15, 1);
    Sci(sci, SCI_STYLESETBACK, 15, (sptr_t)SciCol(0x1E1E1E));
    Sci(sci, SCI_STYLESETFONT, 15, (sptr_t)"Consolas");
    Sci(sci, SCI_STYLESETSIZE, 15, 11);
    Sci(sci, SCI_STYLESETFORE, 16, (sptr_t)SciCol(C_HEADING));
    Sci(sci, SCI_STYLESETBOLD, 16, 1);
    Sci(sci, SCI_STYLESETBACK, 16, (sptr_t)SciCol(0x1E1E1E));
    Sci(sci, SCI_STYLESETFONT, 16, (sptr_t)"Consolas");
    Sci(sci, SCI_STYLESETSIZE, 16, 11);
    Sci(sci, SCI_STYLESETFORE, 17, (sptr_t)SciCol(C_FUNC));
    Sci(sci, SCI_STYLESETBOLD, 17, 1);
    Sci(sci, SCI_STYLESETBACK, 17, (sptr_t)SciCol(0x1E1E1E));
    Sci(sci, SCI_STYLESETFONT, 17, (sptr_t)"Consolas");
    Sci(sci, SCI_STYLESETSIZE, 17, 11);

    Sci(sci, SCI_STYLESETFORE, STYLE_LINENUMBER, (sptr_t)SciCol(0x858585));
    Sci(sci, SCI_STYLESETBACK, STYLE_LINENUMBER, (sptr_t)SciCol(0x252526));
    Sci(sci, SCI_STYLESETFONT, STYLE_LINENUMBER, (sptr_t)"Consolas");
    Sci(sci, SCI_STYLESETSIZE, STYLE_LINENUMBER, 10);
    Sci(sci, SCI_SETMARGINTYPEN, 0, SC_MARGIN_NUMBER);
    Sci(sci, SCI_SETMARGINWIDTHN, 0, 52);
    Sci(sci, SCI_SETMARGINWIDTHN, 1, 0);
    Sci(sci, SCI_SETMARGINBACKN, 0, (sptr_t)SciCol(0x252526));
    Sci(sci, SCI_SETWRAPMODE, SC_WRAP_NONE, 0);
    Sci(sci, SCI_SETMARGINLEFT, 0, 6);
    Sci(sci, SCI_SETMARGINRIGHT, 0, 6);
    Sci(sci, SCI_SETSELBACK, 1, (sptr_t)SciCol(0x264F78));
    Sci(sci, SCI_SETSELFORE, 1, (sptr_t)SciCol(0xFFFFFF));
    Sci(sci, SCI_SETADDITIONALSELBACK, 1, (sptr_t)SciCol(0x264F78));
    Sci(sci, SCI_SETADDITIONALSELALPHA, 1, 100);
    Sci(sci, SCI_SETCARETFORE, (uptr_t)SciCol(0xE5E5E5));
    Sci(sci, SCI_SETCARETLINEVISIBLE, 1, 0);
    Sci(sci, SCI_SETCARETLINEBACK, (uptr_t)SciCol(0x232326));
    Sci(sci, SCI_SETCARETLINEBACKALPHA, 0, 120);
    Sci(sci, SCI_SETMULTIPLESELECTION, 1, 0);
    Sci(sci, SCI_SETADDITIONALSELECTIONTYPING, 1, 0);
    Sci(sci, SCI_SETSCROLLWIDTHTRACKING, 1, 0);
    Sci(sci, SCI_SETSCROLLWIDTH, 200, 0);
    Sci(sci, SCI_SETVIRTUALSPACEOPTIONS, 0, 0);
    Sci(sci, SCI_SETSAVEPOINT, 0, 0);
    Sci(sci, SCI_SETLEXER, 0, 0);
    Sci(sci, SCI_EMPTYUNDOBUFFER, 0, 0);
}

static std::vector<int> Utf8OffsetsForWideLine(const std::wstring& line) {
    std::vector<int> offs(line.size() + 1, 0);
    int bytes = 0;
    for (size_t i = 0; i < line.size(); ++i) {
        offs[i] = bytes;
        uint32_t cp = (uint32_t)line[i];
        if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < line.size()) {
            uint32_t lo = (uint32_t)line[i + 1];
            if (lo >= 0xDC00 && lo <= 0xDFFF) {
                offs[i + 1] = bytes; // second surrogate maps to same start
                bytes += 4;
                ++i;
                offs[i] = bytes;
                continue;
            }
        }
        if (cp <= 0x7F) bytes += 1;
        else if (cp <= 0x7FF) bytes += 2;
        else bytes += 3;
    }
    offs[line.size()] = bytes;
    return offs;
}

static void HighlightDocument(EditorCtx* ctx) {
    if (!ctx || !ctx->edit || ctx->coloring) return;
    ctx->coloring = true;
    HWND sci = ctx->edit;
    std::wstring text = GetSciTextWide(sci);
    std::vector<std::wstring> lines;
    NormalizeSciLine(text, lines);
    int lineCount = (int)Sci(sci, SCI_GETLINECOUNT);
    int maxLines = std::min((int)lines.size(), lineCount);
    int state = 0;
    for (int ln = 0; ln < maxLines; ++ln) {
        const std::wstring& line = lines[(size_t)ln];
        std::vector<StyleSpan> spans;
        if (!line.empty()) TokenizeLine(line, ctx, state, spans);
        sptr_t lineStart = Sci(sci, SCI_POSITIONFROMLINE, (uptr_t)ln);
        if (lineStart < 0) continue;
        sptr_t lineEnd = Sci(sci, SCI_GETLINEENDPOSITION, (uptr_t)ln);
        int contentBytes = (int)std::max<sptr_t>(0, lineEnd - lineStart);
        sptr_t nextStart = (ln + 1 < lineCount) ? Sci(sci, SCI_POSITIONFROMLINE, (uptr_t)(ln + 1)) : lineEnd;
        int totalBytes = (ln + 1 < lineCount) ? (int)(nextStart - lineStart) : contentBytes;
        if (totalBytes <= 0) continue;
        std::vector<int> u2b = Utf8OffsetsForWideLine(line);
        Sci(sci, SCI_STARTSTYLING, (uptr_t)lineStart, 0xFF);
        int cur = 0;
        for (const auto& sp : spans) {
            int s = std::max(0, sp.start);
            int e = std::min((int)line.size(), sp.start + sp.len);
            if (e <= s) continue;
            int bs = u2b[(size_t)s];
            int be = u2b[(size_t)e];
            bs = std::min(bs, contentBytes);
            be = std::min(be, contentBytes);
            if (be <= cur) continue;
            if (bs < cur) bs = cur;
            if (bs > cur) {
                Sci(sci, SCI_SETSTYLING, (uptr_t)(bs - cur), 0);
                cur = bs;
            }
            if (be > cur) {
                Sci(sci, SCI_SETSTYLING, (uptr_t)(be - cur), StyleForSpan(sp));
                cur = be;
            }
        }
        if (cur < totalBytes) Sci(sci, SCI_SETSTYLING, (uptr_t)(totalBytes - cur), 0);
    }
    ctx->coloring = false;
}

static void UpdateMarginWidth(EditorCtx* ctx) {
    if (!ctx || !ctx->edit) return;
    int lines = (int)Sci(ctx->edit, SCI_GETLINECOUNT);
    int digits = 2;
    for (int n = std::max(1, lines); n >= 100; n /= 10) ++digits;
    int w = digits * 8 + 18;
    Sci(ctx->edit, SCI_SETMARGINWIDTHN, 0, (uptr_t)w);
}


static void UpdateTitle(EditorCtx* ctx);
static void UpdateStatus(EditorCtx* ctx);
static void LayoutEditor(EditorCtx* ctx);
static void UpdateMenuChecks(EditorCtx* ctx);
static void SyncMarkdownUi(EditorCtx* ctx);
static void SetEditorViewMode(EditorCtx* ctx, int mode);
static void UpdateMarkdownPreview(EditorCtx* ctx);

static void DrawToolIcon(HDC dc, int id, int cx, int cy, bool disabled, bool pressed) {
    auto col = [&](int r, int g, int b) -> COLORREF {
        COLORREF c = RGB(r, g, b);
        if (disabled) {
            int l = (r * 299 + g * 587 + b * 114) / 1000;
            int v = 150 + l / 4;
            return RGB(v, v, v);
        }
        return c;
    };
    HPEN darkPen = CreatePen(PS_SOLID, 1, col(75, 85, 100));
    HPEN bluePen = CreatePen(PS_SOLID, 1, col(40, 115, 215));
    HPEN bluePen2 = CreatePen(PS_SOLID, 2, col(35, 105, 210));
    HPEN redPen = CreatePen(PS_SOLID, 1, col(210, 55, 55));
    HPEN redPen2 = CreatePen(PS_SOLID, 2, col(210, 55, 55));
    HPEN greenPen = CreatePen(PS_SOLID, 1, col(35, 145, 80));
    HPEN orangePen = CreatePen(PS_SOLID, 2, col(215, 130, 30));
    HPEN grayPen = CreatePen(PS_SOLID, 1, col(100, 110, 125));
    HPEN whitePen = CreatePen(PS_SOLID, 1, col(250, 250, 250));
    HBRUSH whiteBr = CreateSolidBrush(col(252, 252, 252));
    HBRUSH blueBr = CreateSolidBrush(col(60, 130, 225));
    HBRUSH yellowBr = CreateSolidBrush(col(250, 205, 80));
    HBRUSH redBr = CreateSolidBrush(col(225, 75, 75));
    HBRUSH greenBr = CreateSolidBrush(col(65, 175, 100));
    HBRUSH grayBr = CreateSolidBrush(col(205, 214, 225));
    auto line = [&](HPEN pen, int x1, int y1, int x2, int y2) {
        HGDIOBJ op = SelectObject(dc, pen);
        MoveToEx(dc, x1, y1, nullptr); LineTo(dc, x2, y2);
        SelectObject(dc, op);
    };
    auto box = [&](HPEN pen, HBRUSH br, int l, int t, int r, int b) {
        HGDIOBJ op = SelectObject(dc, pen);
        HGDIOBJ ob = SelectObject(dc, br);
        Rectangle(dc, l, t, r, b);
        SelectObject(dc, ob); SelectObject(dc, op);
    };
    if (id == IDM_ED_SAVE || id == IDM_ED_SAVECLOSE) {
        HGDIOBJ op = SelectObject(dc, darkPen);
        HGDIOBJ ob = SelectObject(dc, blueBr);
        Rectangle(dc, cx - 9, cy - 9, cx + 9, cy + 9);
        SelectObject(dc, ob); SelectObject(dc, op);
        box(whitePen, whiteBr, cx - 5, cy - 8, cx + 5, cy - 1);
        box(whitePen, whiteBr, cx - 6, cy + 1, cx + 6, cy + 8);
        line(bluePen, cx + 1, cy + 2, cx + 1, cy + 6);
        line(bluePen, cx - 1, cy + 4, cx + 3, cy + 4);
    } else if (id == IDM_ED_UNDO || id == IDM_ED_REDO) {
        bool left = (id == IDM_ED_UNDO);
        line(bluePen2, cx + (left ? 4 : -4), cy - 7, cx + (left ? -4 : 4), cy - 2);
        line(bluePen2, cx + (left ? -4 : 4), cy - 2, cx + (left ? 5 : -5), cy + 4);
        line(bluePen2, cx + (left ? -2 : 2), cy + 4, cx + (left ? 4 : -4), cy + 4);
    } else if (id == IDM_ED_CUT) {
        HPEN sc = CreatePen(PS_SOLID, 2, col(200, 60, 60));
        HGDIOBJ op = SelectObject(dc, sc);
        Ellipse(dc, cx - 8, cy - 8, cx - 2, cy - 2);
        Ellipse(dc, cx - 8, cy + 1, cx - 2, cy + 7);
        MoveToEx(dc, cx - 2, cy - 4, nullptr); LineTo(dc, cx + 8, cy + 5);
        MoveToEx(dc, cx - 2, cy + 4, nullptr); LineTo(dc, cx + 8, cy - 5);
        SelectObject(dc, op);
        DeleteObject(sc);
    } else if (id == IDM_ED_COPY) {
        box(darkPen, whiteBr, cx - 8, cy - 8, cx + 3, cy + 4);
        box(bluePen, grayBr, cx - 4, cy - 4, cx + 8, cy + 8);
        box(whitePen, whiteBr, cx - 2, cy - 2, cx + 6, cy + 6);
    } else if (id == IDM_ED_PASTE) {
        box(darkPen, yellowBr, cx - 7, cy - 8, cx + 7, cy + 8);
        box(darkPen, whiteBr, cx - 4, cy - 10, cx + 4, cy - 6);
        line(grayPen, cx - 4, cy - 1, cx + 4, cy - 1);
        line(grayPen, cx - 4, cy + 3, cx + 4, cy + 3);
    } else if (id == IDM_ED_FIND || id == IDM_ED_FINDNEXT || id == IDM_ED_FINDPREV || id == IDM_ED_ZOOMIN || id == IDM_ED_ZOOMOUT || id == IDM_ED_ZOOMRESET) {
        HPEN lens = (id == IDM_ED_ZOOMIN || id == IDM_ED_ZOOMRESET) ? greenPen :
                    (id == IDM_ED_ZOOMOUT ? redPen : bluePen);
        HGDIOBJ op = SelectObject(dc, lens);
        HGDIOBJ ob = SelectObject(dc, whiteBr);
        Ellipse(dc, cx - 8, cy - 9, cx + 3, cy + 2);
        SelectObject(dc, ob);
        MoveToEx(dc, cx + 2, cy + 1, nullptr); LineTo(dc, cx + 9, cy + 8);
        SelectObject(dc, op);
        if (id == IDM_ED_ZOOMIN) {
            line(greenPen, cx - 5, cy - 4, cx + 0, cy - 4);
            line(greenPen, cx - 2, cy - 7, cx - 2, cy - 1);
        } else if (id == IDM_ED_ZOOMOUT) {
            line(redPen, cx - 5, cy - 4, cx + 0, cy - 4);
        } else if (id == IDM_ED_ZOOMRESET) {
            line(greenPen, cx - 5, cy - 5, cx, cy - 5);
            line(greenPen, cx - 2, cy - 8, cx - 2, cy - 2);
        }
        if (id == IDM_ED_FINDNEXT || id == IDM_ED_FINDPREV) {
            bool right = (id == IDM_ED_FINDNEXT);
            HPEN ap = CreatePen(PS_SOLID, 2, col(35, 105, 210));
            line(ap, cx + (right ? 3 : -3), cy + 8, cx + (right ? 9 : -9), cy + 8);
            line(ap, cx + (right ? 7 : -7), cy + 5, cx + (right ? 9 : -9), cy + 8);
            line(ap, cx + (right ? 7 : -7), cy + 11, cx + (right ? 9 : -9), cy + 8);
            DeleteObject(ap);
        }
    } else if (id == IDM_ED_WORDWRAP) {
        line(grayPen, cx - 9, cy - 6, cx + 6, cy - 6);
        line(grayPen, cx - 9, cy - 2, cx + 4, cy - 2);
        line(grayPen, cx - 9, cy + 2, cx + 8, cy + 2);
        line(grayPen, cx - 9, cy + 6, cx + 3, cy + 6);
        line(bluePen, cx + 8, cy + 2, cx + 8, cy + 5);
        line(bluePen, cx + 5, cy + 5, cx + 8, cy + 5);
    } else if (id == IDM_ED_READONLY) {
        HGDIOBJ op = SelectObject(dc, darkPen);
        HGDIOBJ ob = SelectObject(dc, grayBr);
        Rectangle(dc, cx - 7, cy - 8, cx + 7, cy + 8);
        SelectObject(dc, ob); SelectObject(dc, op);
        line(darkPen, cx - 6, cy - 4, cx + 6, cy - 4);
        line(darkPen, cx - 6, cy + 4, cx + 6, cy + 4);
        line(darkPen, cx - 4, cy - 8, cx - 4, cy + 8);
        line(darkPen, cx + 4, cy - 8, cx + 4, cy + 8);
    } else if (id == IDM_ED_TRIM) {
        box(redPen, redBr, cx - 8, cy - 2, cx + 8, cy + 6);
        box(whitePen, whiteBr, cx - 6, cy, cx + 6, cy + 4);
        line(orangePen, cx - 7, cy - 6, cx + 6, cy - 6);
        line(orangePen, cx - 4, cy - 9, cx + 8, cy - 9);
    } else if (id == IDM_ED_TABS) {
        line(grayPen, cx - 9, cy - 6, cx - 2, cy - 6);
        line(grayPen, cx - 9, cy - 2, cx - 2, cy - 2);
        line(grayPen, cx - 9, cy + 2, cx - 2, cy + 2);
        line(grayPen, cx - 9, cy + 6, cx - 2, cy + 6);
        line(bluePen, cx - 2, cy - 6, cx + 9, cy - 6);
        line(bluePen, cx + 6, cy - 9, cx + 9, cy - 6);
        line(bluePen, cx + 6, cy - 3, cx + 9, cy - 6);
    } else if (id == IDM_ED_SELECTALL) {
        HPEN dash = CreatePen(PS_DOT, 1, col(45, 115, 210));
        HGDIOBJ op = SelectObject(dc, dash);
        Rectangle(dc, cx - 9, cy - 8, cx + 9, cy + 8);
        SelectObject(dc, op);
        DeleteObject(dash);
        box(bluePen, blueBr, cx - 6, cy - 5, cx + 6, cy + 5);
    } else if (id == IDM_ED_CLOSE) {
        line(redPen2, cx - 7, cy - 7, cx + 7, cy + 7);
        line(redPen2, cx + 7, cy - 7, cx - 7, cy + 7);
    }
    DeleteObject(darkPen); DeleteObject(bluePen); DeleteObject(bluePen2);
    DeleteObject(redPen); DeleteObject(redPen2); DeleteObject(greenPen);
    DeleteObject(orangePen); DeleteObject(grayPen); DeleteObject(whitePen);
    DeleteObject(whiteBr); DeleteObject(blueBr); DeleteObject(yellowBr);
    DeleteObject(redBr); DeleteObject(greenBr); DeleteObject(grayBr);
}

static HWND MakeEditorButton(HWND parent, int id, const wchar_t* tip, HFONT font) {
    HWND b = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                             0, 0, 26, 26, parent, (HMENU)(INT_PTR)id, g_hInst, nullptr);
    if (b) {
        if (font) SendMessageW(b, WM_SETFONT, (WPARAM)font, TRUE);
        if (tip) SetWindowTextW(b, tip);
    }
    return b;
}

static void AddEditorTooltip(EditorCtx* ctx, HWND ctrl, const wchar_t* text) {
    if (!ctx || !ctx->tooltip || !ctrl) return;
    TOOLINFOW ti{};
    ti.cbSize = sizeof(ti);
    ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
    ti.hwnd = ctx->hwnd;
    ti.uId = (UINT_PTR)ctrl;
    ti.lpszText = (LPWSTR)text;
    SendMessageW(ctx->tooltip, TTM_ADDTOOLW, 0, (LPARAM)&ti);
    SendMessageW(ctx->tooltip, TTM_SETMAXTIPWIDTH, 0, 260);
}

static void UpdateMenuChecks(EditorCtx* ctx) {
    if (!ctx || !ctx->menu) return;
    CheckMenuItem(ctx->menu, IDM_ED_WORDWRAP, MF_BYCOMMAND | (ctx->wrap ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(ctx->menu, IDM_ED_READONLY, MF_BYCOMMAND | (ctx->readOnly ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(ctx->menu, IDM_ED_EOL, MF_BYCOMMAND | (ctx->usesCrlf ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(ctx->menu, IDM_ED_SYNTAX_AUTO, MF_BYCOMMAND | (ctx->syntaxOverride < 0 ? MF_CHECKED : MF_UNCHECKED));
    for (int i = 0; i < (int)(sizeof(kSyntaxLangs) / sizeof(kSyntaxLangs[0])); ++i) {
        CheckMenuItem(ctx->menu, IDM_ED_SYNTAX_BASE + i,
                      MF_BYCOMMAND | (ctx->syntaxOverride == i ? MF_CHECKED : MF_UNCHECKED));
    }
    bool md = (ctx->lang == Lang::Markdown);
    EnableMenuItem(ctx->menu, IDM_ED_VIEW_PREVIEW, MF_BYCOMMAND | (md ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(ctx->menu, IDM_ED_VIEW_SPLIT, MF_BYCOMMAND | (md ? MF_ENABLED : MF_GRAYED));
    CheckMenuItem(ctx->menu, IDM_ED_VIEW_SOURCE, MF_BYCOMMAND | ((md && ctx->viewMode_ == 0) || !md ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(ctx->menu, IDM_ED_VIEW_PREVIEW, MF_BYCOMMAND | ((md && ctx->viewMode_ == 1) ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(ctx->menu, IDM_ED_VIEW_SPLIT, MF_BYCOMMAND | ((md && ctx->viewMode_ == 2) ? MF_CHECKED : MF_UNCHECKED));
}

static void ApplySyntaxChoice(EditorCtx* ctx, int sel) {
    if (!ctx) return;
    if (sel <= 0) {
        ctx->syntaxOverride = -1;
        ctx->lang = DetectLang(ctx->name);
    } else {
        int idx = sel - 1;
        int count = (int)(sizeof(kSyntaxLangs) / sizeof(kSyntaxLangs[0]));
        if (idx >= 0 && idx < count) {
            ctx->syntaxOverride = idx;
            ctx->lang = kSyntaxLangs[idx];
        }
    }
    HighlightDocument(ctx);
    SyncMarkdownUi(ctx);
    UpdateTitle(ctx);
    UpdateStatus(ctx);
}

static void UpdateTitle(EditorCtx* ctx) {
    if (!ctx || !ctx->hwnd) return;
    ctx->modified = Sci(ctx->edit, SCI_GETMODIFY) != 0;
    std::wstring title = (ctx->modified ? L"*" : L"") + ctx->name + L" - KubaTerm Editor [" +
                         LangName(ctx->lang) + (ctx->readOnly ? L" - Preview" : L"") + L"]";
    SetWindowTextW(ctx->hwnd, title.c_str());
}

static void UpdateStatus(EditorCtx* ctx) {
    if (!ctx || !ctx->edit || !ctx->status) return;
    sptr_t pos = Sci(ctx->edit, SCI_GETCURRENTPOS);
    int line = (int)Sci(ctx->edit, SCI_LINEFROMPOSITION, (uptr_t)pos) + 1;
    int col = (int)Sci(ctx->edit, SCI_GETCOLUMN, (uptr_t)pos) + 1;
    std::wstring s = L"Ln " + std::to_wstring(line) + L", Col " + std::to_wstring(col) +
                     L"   |   " + LangName(ctx->lang) + L"   |   UTF-8" +
                     (ctx->readOnly ? L"   |   Preview" : L"");
    SetWindowTextW(ctx->status, s.c_str());
}

static void LayoutEditor(EditorCtx* ctx) {
    if (!ctx || !ctx->hwnd) return;
    RECT rc{};
    GetClientRect(ctx->hwnd, &rc);
    int W = rc.right - rc.left;
    int H = rc.bottom - rc.top;
    const int barH = 24;
    bool md = (ctx->lang == Lang::Markdown);
    int contentTop = kToolbarHeight + (md ? kViewTabHeight : 0);
    int editH = std::max(20, H - contentTop - barH);
    if (ctx->viewTabs_) {
        MoveWindow(ctx->viewTabs_, 0, kToolbarHeight, W, kViewTabHeight, TRUE);
        ShowWindow(ctx->viewTabs_, md ? SW_SHOW : SW_HIDE);
    }
    int splitW = 0;
    if (md && ctx->viewMode_ == 2) {
        splitW = std::max(220, std::min(std::max(220, W - 220), (W * 45) / 100));
        if (splitW > W - 140) splitW = std::max(80, W - 140);
    }
    bool showPrev = md && ctx->viewMode_ != 0;
    if (ctx->previewHost_) {
        if (showPrev) {
            int pw = (ctx->viewMode_ == 1) ? W : splitW;
            int px = (ctx->viewMode_ == 1) ? 0 : (W - splitW);
            MoveWindow(ctx->previewHost_, px, contentTop, std::max(40, pw), editH, TRUE);
            ShowWindow(ctx->previewHost_, SW_SHOW);
            if (ctx->webPreview_) {
                ctx->webPreview_->resize(std::max(40, pw), editH);
                ctx->webPreview_->setVisible(true);
            }
        } else {
            ShowWindow(ctx->previewHost_, SW_HIDE);
            if (ctx->webPreview_) ctx->webPreview_->setVisible(false);
        }
    }
    if (ctx->edit) {
        if (showPrev && ctx->viewMode_ == 1) {
            ShowWindow(ctx->edit, SW_HIDE);
        } else {
            ShowWindow(ctx->edit, SW_SHOW);
            int ew = showPrev ? std::max(120, W - splitW - 4) : W;
            MoveWindow(ctx->edit, 0, contentTop, ew, editH, TRUE);
        }
    }
    UpdateMarginWidth(ctx);
    int bx = 4;
    for (HWND b : ctx->toolButtons) {
        if (!b) continue;
        MoveWindow(b, bx, 4, 26, 26, TRUE);
        bx += 28;
    }
    if (ctx->syntaxCombo) {
        int comboW = 166;
        int comboX = std::max(bx + 4, W - comboW - 10);
        MoveWindow(ctx->syntaxCombo, comboX, 5, comboW, 220, TRUE);
    }
    bool findVis = ctx->findEdit && IsWindowVisible(ctx->findEdit);
    int statusLeft = 8;
    if (findVis) {
        MoveWindow(ctx->findEdit, 8, H - barH + 2, 200, 20, TRUE);
        statusLeft = 216;
    } else if (ctx->findEdit) {
        MoveWindow(ctx->findEdit, 8, H - barH + 2, 200, 20, TRUE);
    }
    if (ctx->status) {
        MoveWindow(ctx->status, statusLeft, H - barH + 1, std::max(50, W - statusLeft - 8), barH - 2, TRUE);
    }
}

static void EnsurePreviewCreated(EditorCtx* ctx) {
    if (!ctx || !ctx->previewHost_ || ctx->webPreview_) return;
    ctx->webPreview_ = std::make_unique<WebViewPreview>();
    std::wstring fallback = Tr(L"无法初始化 WebView2 Markdown 预览。\n请确认已安装 Microsoft Edge WebView2 Runtime。",
                               L"Unable to initialize WebView2 Markdown preview.\nPlease make sure Microsoft Edge WebView2 Runtime is installed.");
    ctx->webPreview_->create(ctx->previewHost_, fallback);
}

static void UpdateMarkdownPreview(EditorCtx* ctx) {
    if (!ctx || !ctx->edit || !ctx->webPreview_ || ctx->lang != Lang::Markdown) return;
    std::wstring md = GetSciTextWide(ctx->edit);
    std::string htmlUtf8 = RenderMarkdownHtmlUtf8(WideToUtf8(md), WideToUtf8(ctx->name));
    ctx->webPreview_->setHtml(Utf8ToWide(htmlUtf8));
}

static void SyncMarkdownUi(EditorCtx* ctx) {
    if (!ctx) return;
    bool md = (ctx->lang == Lang::Markdown);
    if (!md) ctx->viewMode_ = 0;
    if (md && ctx->viewMode_ != 0) EnsurePreviewCreated(ctx);
    LayoutEditor(ctx);
    if (md && ctx->viewMode_ != 0) UpdateMarkdownPreview(ctx);
    UpdateMenuChecks(ctx);
    if (ctx->viewTabs_) InvalidateRect(ctx->viewTabs_, nullptr, TRUE);
}

static void SetEditorViewMode(EditorCtx* ctx, int mode) {
    if (!ctx) return;
    if (ctx->lang != Lang::Markdown) mode = 0;
    ctx->viewMode_ = mode;
    if (mode != 0) EnsurePreviewCreated(ctx);
    LayoutEditor(ctx);
    if (mode != 0) UpdateMarkdownPreview(ctx);
    UpdateMenuChecks(ctx);
    if (ctx->viewTabs_) InvalidateRect(ctx->viewTabs_, nullptr, TRUE);
    if (mode == 1 && ctx->previewHost_) SetFocus(ctx->previewHost_);
    else if (mode != 1 && ctx->edit) SetFocus(ctx->edit);
}

static LRESULT CALLBACK ViewTabsWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = reinterpret_cast<EditorCtx*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_NCCREATE: {
            auto* cs = (CREATESTRUCTW*)lParam;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
            return TRUE;
        }
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd, &ps);
            RECT rc{};
            GetClientRect(hwnd, &rc);
            HBRUSH bg = CreateSolidBrush(RGB(243, 243, 243));
            FillRect(dc, &rc, bg);
            DeleteObject(bg);
            HBRUSH line = CreateSolidBrush(RGB(205, 205, 205));
            RECT bottom{0, rc.bottom - 1, rc.right, rc.bottom};
            FillRect(dc, &bottom, line);
            DeleteObject(line);
            const wchar_t* labels[3] = {
                Tr(L"源码", L"Source"),
                Tr(L"Markdown 预览", L"Preview"),
                Tr(L"分屏对照", L"Split")
            };
            int tabW = 96;
            int active = ctx ? ctx->viewMode_ : 0;
            HGDIOBJ oldFont = SelectObject(dc, ctx && ctx->uiFont ? ctx->uiFont : GetStockObject(DEFAULT_GUI_FONT));
            SetBkMode(dc, TRANSPARENT);
            for (int i = 0; i < 3; ++i) {
                RECT tr{i * tabW, 0, (i + 1) * tabW, rc.bottom};
                if (i == active) {
                    HBRUSH wb = CreateSolidBrush(RGB(255, 255, 255));
                    FillRect(dc, &tr, wb);
                    DeleteObject(wb);
                    HBRUSH ab = CreateSolidBrush(RGB(45, 135, 235));
                    RECT al{tr.left, rc.bottom - 2, tr.right, rc.bottom};
                    FillRect(dc, &al, ab);
                    DeleteObject(ab);
                }
                SetTextColor(dc, i == active ? RGB(25, 30, 36) : RGB(90, 96, 105));
                DrawTextW(dc, labels[i], -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                if (i > 0) {
                    HPEN sp = CreatePen(PS_SOLID, 1, RGB(220, 220, 220));
                    HGDIOBJ op = SelectObject(dc, sp);
                    MoveToEx(dc, tr.left, 4, nullptr);
                    LineTo(dc, tr.left, rc.bottom - 4);
                    SelectObject(dc, op);
                    DeleteObject(sp);
                }
            }
            SelectObject(dc, oldFont);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_LBUTTONDOWN: {
            if (ctx) {
                int x = GET_X_LPARAM(lParam);
                int idx = x / 96;
                if (idx >= 0 && idx < 3) SetEditorViewMode(ctx, idx);
            }
            return 0;
        }
        default: break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static bool SaveEditor(EditorCtx* ctx, bool closeAfter) {
    if (!ctx || !ctx->edit) return false;
    std::wstring text = GetSciTextWide(ctx->edit);
    if (!WriteFileUtf8Ex(ctx->path, text, ctx->usesCrlf)) {
        MessageBoxW(ctx->hwnd, Tr(L"保存本地文件失败。", L"Failed to save the local file."),
                    L"KubaTerm", MB_OK | MB_ICONERROR);
        return false;
    }
    Sci(ctx->edit, SCI_SETSAVEPOINT, 0, 0);
    ctx->modified = false;
    ctx->savedOnce = true;
    if (ctx->onSaved) ctx->onSaved(ctx->path);
    if (ctx->status) SetWindowTextW(ctx->status, Tr(L"已保存并上传。", L"Saved and uploaded."));
    UpdateTitle(ctx);
    if (closeAfter) DestroyWindow(ctx->hwnd);
    return true;
}

static void CloseEditor(EditorCtx* ctx) {
    if (!ctx) return;
    bool modified = ctx->edit && Sci(ctx->edit, SCI_GETMODIFY) != 0;
    if (modified) {
        int r = MessageBoxW(ctx->hwnd, Tr(L"文件已修改，是否保存？", L"The file has been modified. Save changes?"),
                            L"KubaTerm", MB_YESNOCANCEL | MB_ICONQUESTION);
        if (r == IDCANCEL) return;
        if (r == IDYES) {
            if (!SaveEditor(ctx, true)) return;
            return;
        }
    }
    DestroyWindow(ctx->hwnd);
}

static bool FindTextDirection(EditorCtx* ctx, bool backward) {
    if (!ctx || !ctx->edit || !ctx->findEdit) return false;
    wchar_t buf[512] = {0};
    GetWindowTextW(ctx->findEdit, buf, 511);
    std::wstring needleW = buf;
    if (needleW.empty()) return false;
    std::string needle = WideToUtf8(needleW);
    sptr_t total = Sci(ctx->edit, SCI_GETLENGTH);
    Sci(ctx->edit, SCI_SETSEARCHFLAGS, SCFIND_NONE, 0);
    auto tryFromSelection = [&]() -> sptr_t {
        Sci(ctx->edit, SCI_SEARCHANCHOR, 0, 0);
        if (backward) return Sci(ctx->edit, SCI_SEARCHPREV, 0, (sptr_t)needle.c_str());
        return Sci(ctx->edit, SCI_SEARCHNEXT, 0, (sptr_t)needle.c_str());
    };
    sptr_t found = tryFromSelection();
    if (found == -1) {
        if (backward) Sci(ctx->edit, SCI_SETSEL, (uptr_t)total, (sptr_t)total);
        else Sci(ctx->edit, SCI_SETSEL, 0, 0);
        found = tryFromSelection();
    }
    if (found != -1) {
        Sci(ctx->edit, SCI_SETSEL, (uptr_t)found, (sptr_t)(found + (sptr_t)needle.size()));
        Sci(ctx->edit, SCI_SCROLLCARET, 0, 0);
        SetFocus(ctx->edit);
        return true;
    }
    MessageBeep(MB_OK);
    return false;
}

static bool FindNext(EditorCtx* ctx) { return FindTextDirection(ctx, false); }

static void ShowFindBar(EditorCtx* ctx) {
    if (!ctx || !ctx->findEdit) return;
    ShowWindow(ctx->findEdit, SW_SHOW);
    SetFocus(ctx->findEdit);
    SendMessageW(ctx->findEdit, EM_SETSEL, 0, -1);
    LayoutEditor(ctx);
}

static void UpdateFindTextStyle(EditorCtx* ctx) {
    // Search highlight indicator
    Sci(ctx->edit, SCI_INDICSETSTYLE, 0, INDIC_ROUNDBOX);
    Sci(ctx->edit, SCI_INDICSETFORE, 0, (sptr_t)SciCol(0x515151));
    Sci(ctx->edit, SCI_INDICSETALPHA, 0, 100);
}

static LRESULT CALLBACK EditorSciSubclass(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam,
                                          UINT_PTR, DWORD_PTR ref) {
    auto* ctx = reinterpret_cast<EditorCtx*>(ref);
    if (ctx && msg == WM_KEYDOWN) {
        bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        if (ctrl && wParam == 'S') { SaveEditor(ctx, false); return 0; }
        if (ctrl && wParam == 'F') { ShowFindBar(ctx); return 0; }
        if (ctrl && shift && (wParam == 'P' || wParam == 'p')) {
            SetEditorViewMode(ctx, ctx->viewMode_ == 0 ? 1 : 0);
            return 0;
        }
        if (!ctrl && wParam == VK_F3) { FindTextDirection(ctx, shift); return 0; }
        if (ctrl && (wParam == VK_ADD || wParam == VK_OEM_PLUS)) { Sci(ctx->edit, SCI_ZOOMIN, 0, 0); UpdateMarginWidth(ctx); return 0; }
        if (ctrl && (wParam == VK_SUBTRACT || wParam == VK_OEM_MINUS)) { Sci(ctx->edit, SCI_ZOOMOUT, 0, 0); UpdateMarginWidth(ctx); return 0; }
        if (ctrl && wParam == '0') { Sci(ctx->edit, SCI_SETZOOM, 0, 0); UpdateMarginWidth(ctx); return 0; }
    }
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(hwnd, EditorSciSubclass, 1);
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

static LRESULT CALLBACK EditorFindSubclass(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam,
                                           UINT_PTR, DWORD_PTR ref) {
    auto* ctx = reinterpret_cast<EditorCtx*>(ref);
    if (ctx && msg == WM_KEYDOWN) {
        if (wParam == VK_RETURN) { FindNext(ctx); return 0; }
        if (wParam == VK_ESCAPE) {
            ShowWindow(hwnd, SW_HIDE);
            if (ctx->edit) SetFocus(ctx->edit);
            return 0;
        }
    }
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(hwnd, EditorFindSubclass, 2);
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

static void SetSciTextKeepState(EditorCtx* ctx, const std::wstring& text) {
    if (!ctx || !ctx->edit) return;
    std::string utf8 = WideToUtf8(text);
    ctx->coloring = true;
    Sci(ctx->edit, SCI_SETTEXT, 0, (sptr_t)utf8.c_str());
    ctx->coloring = false;
    HighlightDocument(ctx);
    UpdateMarginWidth(ctx);
    UpdateStatus(ctx);
    UpdateTitle(ctx);
}

static void TrimTrailingWhitespace(EditorCtx* ctx) {
    if (!ctx || !ctx->edit) return;
    std::wstring text = GetSciTextWide(ctx->edit);
    std::wstring out;
    out.reserve(text.size());
    size_t i = 0;
    while (i <= text.size()) {
        size_t e = text.find(L'\n', i);
        if (e == std::wstring::npos) e = text.size();
        std::wstring line = text.substr(i, e - i);
        while (!line.empty() && (line.back() == L' ' || line.back() == L'\t' || line.back() == L'\r')) line.pop_back();
        out += line;
        if (e < text.size()) out += L'\n';
        if (e == text.size()) break;
        i = e + 1;
    }
    SetSciTextKeepState(ctx, out);
}

static void TabsToSpaces(EditorCtx* ctx) {
    if (!ctx || !ctx->edit) return;
    std::wstring text = GetSciTextWide(ctx->edit);
    std::wstring out;
    out.reserve(text.size() + 64);
    for (wchar_t c : text) {
        if (c == L'\t') out += L"    ";
        else out.push_back(c);
    }
    SetSciTextKeepState(ctx, out);
}

static void SaveEditorPlacement(HWND hwnd);

static LRESULT CALLBACK EditorWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = reinterpret_cast<EditorCtx*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_NCCREATE: {
            auto* cs = (CREATESTRUCTW*)lParam;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
            return TRUE;
        }
        case WM_CREATE: {
            ctx = reinterpret_cast<EditorCtx*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
            if (!ctx) return -1;
            ctx->hwnd = hwnd;
            ctx->lang = DetectLang(ctx->name);
            ctx->uiFont = (HFONT)GetStockObject(DEFAULT_GUI_FONT);

            HMENU bar = CreateMenu();
            HMENU fm = CreatePopupMenu();
            AppendMenuW(fm, MF_STRING, IDM_ED_SAVE, Tr(L"保存\tCtrl+S", L"&Save\tCtrl+S"));
            AppendMenuW(fm, MF_STRING, IDM_ED_SAVECLOSE, Tr(L"保存并关闭", L"Save && Close"));
            AppendMenuW(fm, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(fm, MF_STRING, IDM_ED_CLOSE, Tr(L"关闭", L"&Close"));
            AppendMenuW(bar, MF_POPUP, (UINT_PTR)fm, Tr(L"文件(&F)", L"&File"));

            HMENU em = CreatePopupMenu();
            AppendMenuW(em, MF_STRING, IDM_ED_UNDO, Tr(L"撤销\tCtrl+Z", L"&Undo\tCtrl+Z"));
            AppendMenuW(em, MF_STRING, IDM_ED_REDO, Tr(L"重做\tCtrl+Y", L"&Redo\tCtrl+Y"));
            AppendMenuW(em, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(em, MF_STRING, IDM_ED_CUT, Tr(L"剪切\tCtrl+X", L"Cu&t\tCtrl+X"));
            AppendMenuW(em, MF_STRING, IDM_ED_COPY, Tr(L"复制\tCtrl+C", L"&Copy\tCtrl+C"));
            AppendMenuW(em, MF_STRING, IDM_ED_PASTE, Tr(L"粘贴\tCtrl+V", L"&Paste\tCtrl+V"));
            AppendMenuW(em, MF_STRING, IDM_ED_SELECTALL, Tr(L"全选\tCtrl+A", L"Select &All\tCtrl+A"));
            AppendMenuW(bar, MF_POPUP, (UINT_PTR)em, Tr(L"编辑(&E)", L"&Edit"));

            HMENU sm = CreatePopupMenu();
            AppendMenuW(sm, MF_STRING, IDM_ED_FIND, Tr(L"查找\tCtrl+F", L"&Find\tCtrl+F"));
            AppendMenuW(sm, MF_STRING, IDM_ED_FINDNEXT, Tr(L"查找下一个\tF3", L"Find &Next\tF3"));
            AppendMenuW(sm, MF_STRING, IDM_ED_FINDPREV, Tr(L"查找上一个\tShift+F3", L"Find &Previous\tShift+F3"));
            AppendMenuW(bar, MF_POPUP, (UINT_PTR)sm, Tr(L"搜索(&S)", L"&Search"));

            HMENU vm = CreatePopupMenu();
            AppendMenuW(vm, MF_STRING, IDM_ED_VIEW_SOURCE, Tr(L"源码", L"&Source"));
            AppendMenuW(vm, MF_STRING, IDM_ED_VIEW_PREVIEW, Tr(L"Markdown 预览\tCtrl+Shift+P", L"&Markdown Preview\tCtrl+Shift+P"));
            AppendMenuW(vm, MF_STRING, IDM_ED_VIEW_SPLIT, Tr(L"分屏对照", L"&Split View"));
            AppendMenuW(vm, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(vm, MF_STRING, IDM_ED_WORDWRAP, Tr(L"自动折行", L"Word &Wrap"));
            AppendMenuW(vm, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(vm, MF_STRING, IDM_ED_ZOOMIN, Tr(L"放大\tCtrl+Plus", L"Zoom &In\tCtrl+Plus"));
            AppendMenuW(vm, MF_STRING, IDM_ED_ZOOMOUT, Tr(L"缩小\tCtrl+Minus", L"Zoom &Out\tCtrl+Minus"));
            AppendMenuW(vm, MF_STRING, IDM_ED_ZOOMRESET, Tr(L"重置缩放\tCtrl+0", L"&Reset Zoom\tCtrl+0"));
            AppendMenuW(vm, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(vm, MF_STRING, IDM_ED_READONLY, Tr(L"只读预览", L"Read-only &Preview"));
            ctx->viewMenu = vm;
            AppendMenuW(bar, MF_POPUP, (UINT_PTR)vm, Tr(L"视图(&V)", L"&View"));

            HMENU fm2 = CreatePopupMenu();
            AppendMenuW(fm2, MF_STRING, IDM_ED_EOL, Tr(L"使用 CRLF 换行（关闭则 LF）", L"Use CRLF line endings (off = LF)"));
            AppendMenuW(fm2, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(fm2, MF_STRING, IDM_ED_TRIM, Tr(L"删除行尾空白", L"Trim Trailing Whitespace"));
            AppendMenuW(fm2, MF_STRING, IDM_ED_TABS, Tr(L"制表符转空格（4 空格）", L"Tabs to Spaces (4)"));
            ctx->formatMenu = fm2;
            AppendMenuW(bar, MF_POPUP, (UINT_PTR)fm2, Tr(L"格式(&O)", L"F&ormat"));

            HMENU enc = CreatePopupMenu();
            AppendMenuW(enc, MF_STRING | MF_CHECKED, 0, L"UTF-8");
            AppendMenuW(bar, MF_POPUP, (UINT_PTR)enc, Tr(L"编码(&N)", L"E&ncoding"));

            HMENU syn = CreatePopupMenu();
            AppendMenuW(syn, MF_STRING, IDM_ED_SYNTAX_AUTO, Tr(L"自动检测", L"&Auto Detect"));
            AppendMenuW(syn, MF_SEPARATOR, 0, nullptr);
            for (int i = 0; i < (int)(sizeof(kSyntaxLangs) / sizeof(kSyntaxLangs[0])); ++i) {
                AppendMenuW(syn, MF_STRING, IDM_ED_SYNTAX_BASE + i, LangName(kSyntaxLangs[i]));
            }
            ctx->syntaxMenu = syn;
            AppendMenuW(bar, MF_POPUP, (UINT_PTR)syn, Tr(L"语法(&L)", L"Syntax"));

            ctx->menu = bar;
            SetMenu(hwnd, bar);
            UpdateMenuChecks(ctx);

            Scintilla_RegisterClasses(g_hInst);
            ctx->edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"Scintilla", L"",
                                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPCHILDREN,
                                        0, kToolbarHeight, 100, 100, hwnd, (HMENU)(INT_PTR)IDC_ED_TEXT, g_hInst, nullptr);
            if (!ctx->edit) return -1;
            ctx->previewBg_ = CreateSolidBrush(RGB(30, 30, 30));
            ctx->viewTabs_ = CreateWindowExW(0, kViewTabsClass, L"", WS_CHILD | WS_CLIPSIBLINGS,
                                             0, kToolbarHeight, 100, kViewTabHeight, hwnd, (HMENU)(INT_PTR)IDC_ED_VIEWTABS, g_hInst, ctx);
            ctx->previewHost_ = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | SS_CENTER | SS_CENTERIMAGE | SS_NOPREFIX | WS_CLIPSIBLINGS,
                                                0, kToolbarHeight, 100, 100, hwnd, (HMENU)(INT_PTR)IDC_ED_PREVIEW, g_hInst, nullptr);
            if (ctx->previewHost_) {
                if (ctx->uiFont) SendMessageW(ctx->previewHost_, WM_SETFONT, (WPARAM)ctx->uiFont, TRUE);
                ShowWindow(ctx->previewHost_, SW_HIDE);
            }
            SetWindowSubclass(ctx->edit, EditorSciSubclass, 1, (DWORD_PTR)ctx);
            SetupScintillaStyles(ctx);
            UpdateFindTextStyle(ctx);

            struct ToolDef { int id; const wchar_t* zh; const wchar_t* en; };
            static const ToolDef kTools[] = {
                { IDM_ED_SAVE, L"保存 (Ctrl+S)", L"Save (Ctrl+S)" },
                { IDM_ED_UNDO, L"撤销 (Ctrl+Z)", L"Undo (Ctrl+Z)" },
                { IDM_ED_REDO, L"重做 (Ctrl+Y)", L"Redo (Ctrl+Y)" },
                { IDM_ED_CUT, L"剪切 (Ctrl+X)", L"Cut (Ctrl+X)" },
                { IDM_ED_COPY, L"复制 (Ctrl+C)", L"Copy (Ctrl+C)" },
                { IDM_ED_PASTE, L"粘贴 (Ctrl+V)", L"Paste (Ctrl+V)" },
                { IDM_ED_FIND, L"查找 (Ctrl+F)", L"Find (Ctrl+F)" },
                { IDM_ED_ZOOMIN, L"放大", L"Zoom In" },
                { IDM_ED_ZOOMOUT, L"缩小", L"Zoom Out" },
                { IDM_ED_ZOOMRESET, L"重置缩放", L"Reset Zoom" },
                { IDM_ED_WORDWRAP, L"切换自动折行", L"Toggle Word Wrap" },
                { IDM_ED_READONLY, L"切换只读预览", L"Toggle Read-only Preview" },
                { IDM_ED_TRIM, L"删除行尾空白", L"Trim Trailing Whitespace" },
                { IDM_ED_TABS, L"制表符转空格", L"Tabs to Spaces" },
                { IDM_ED_SELECTALL, L"全选 (Ctrl+A)", L"Select All (Ctrl+A)" },
                { IDM_ED_CLOSE, L"关闭", L"Close" },
            };
            ctx->tooltip = CreateWindowExW(0, TOOLTIPS_CLASSW, nullptr,
                                           WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP,
                                           CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
                                           hwnd, nullptr, g_hInst, nullptr);
            for (const auto& t : kTools) {
                HWND b = MakeEditorButton(hwnd, t.id, nullptr, ctx->uiFont);
                if (b) {
                    ctx->toolButtons.push_back(b);
                    AddEditorTooltip(ctx, b, Tr(t.zh, t.en));
                }
            }
            ctx->syntaxCombo = CreateWindowExW(0, L"COMBOBOX", L"",
                                               WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
                                               0, 0, 160, 300, hwnd, (HMENU)(INT_PTR)IDC_ED_SYNTAX, g_hInst, nullptr);
            if (ctx->syntaxCombo) {
                SendMessageW(ctx->syntaxCombo, WM_SETFONT, (WPARAM)ctx->uiFont, TRUE);
                SendMessageW(ctx->syntaxCombo, CB_ADDSTRING, 0, (LPARAM)Tr(L"语法：自动检测", L"Syntax: Auto Detect"));
                for (const Lang& l : kSyntaxLangs) {
                    SendMessageW(ctx->syntaxCombo, CB_ADDSTRING, 0, (LPARAM)LangName(l));
                }
                SendMessageW(ctx->syntaxCombo, CB_SETCURSEL, 0, 0);
                AddEditorTooltip(ctx, ctx->syntaxCombo, Tr(L"选择语法高亮", L"Choose syntax highlighting"));
            }

            ctx->findEdit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                            WS_CHILD | ES_AUTOHSCROLL,
                                            0, 0, 10, 10, hwnd, (HMENU)(INT_PTR)IDC_ED_FIND, g_hInst, nullptr);
            if (ctx->findEdit) {
                SendMessageW(ctx->findEdit, WM_SETFONT, (WPARAM)ctx->uiFont, TRUE);
                SendMessageW(ctx->findEdit, EM_SETCUEBANNER, TRUE, (LPARAM)Tr(L"查找内容...", L"Find..."));
                SetWindowSubclass(ctx->findEdit, EditorFindSubclass, 2, (DWORD_PTR)ctx);
            }
            ctx->status = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_RIGHT | SS_CENTERIMAGE | SS_ENDELLIPSIS,
                                          0, 0, 10, 10, hwnd, (HMENU)(INT_PTR)IDC_ED_STATUS, g_hInst, nullptr);
            if (ctx->status && ctx->uiFont) SendMessageW(ctx->status, WM_SETFONT, (WPARAM)ctx->uiFont, TRUE);
            LayoutEditor(ctx);

            std::wstring text;
            bool ok = ReadFileUtf8(ctx->path, text, ctx->usesCrlf);
            std::wstring display;
            display.reserve(text.size() + 16);
            for (wchar_t c : text) {
                if (c == L'\r') continue;
                display.push_back(c);
            }
            std::string utf8 = WideToUtf8(display);
            ctx->loading = true;
            ctx->coloring = true;
            Sci(ctx->edit, SCI_SETTEXT, 0, (sptr_t)utf8.c_str());
            ctx->coloring = false;
            ctx->loading = false;
            ctx->modified = false;
            if (!ok && ctx->status)
                SetWindowTextW(ctx->status, Tr(L"无法读取文件内容。", L"Cannot read file contents."));
            HighlightDocument(ctx);
            Sci(ctx->edit, SCI_SETSAVEPOINT, 0, 0);
            Sci(ctx->edit, SCI_EMPTYUNDOBUFFER, 0, 0);
            Sci(ctx->edit, SCI_SETSEL, 0, 0);
            UpdateMarginWidth(ctx);
            LayoutEditor(ctx);
            SyncMarkdownUi(ctx);
            UpdateStatus(ctx);
            UpdateTitle(ctx);
            SetFocus(ctx->edit);
            return 0;
        }
        case WM_SIZE:
            LayoutEditor(ctx);
            return 0;
        case WM_SETFOCUS:
            if (ctx && ctx->edit) SetFocus(ctx->edit);
            return 0;
        case WM_TIMER:
            if (ctx && wParam == 1) {
                KillTimer(hwnd, 1);
                ctx->highlightTimer = 0;
                HighlightDocument(ctx);
                UpdateMarginWidth(ctx);
                UpdateStatus(ctx);
                UpdateTitle(ctx);
                if (ctx->lang == Lang::Markdown && ctx->viewMode_ != 0) UpdateMarkdownPreview(ctx);
                return 0;
            }
            break;
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            int code = HIWORD(wParam);
            if (!ctx) break;
            if (id == IDC_ED_SAVE && code == BN_CLICKED) { SaveEditor(ctx, false); return 0; }
            if (id == IDC_ED_CLOSE && code == BN_CLICKED) { CloseEditor(ctx); return 0; }
            if (id == IDM_ED_SAVE) { SaveEditor(ctx, false); return 0; }
            if (id == IDM_ED_CLOSE) { CloseEditor(ctx); return 0; }
            if (id == IDM_ED_UNDO) { Sci(ctx->edit, SCI_UNDO); return 0; }
            if (id == IDM_ED_REDO) { Sci(ctx->edit, SCI_REDO); return 0; }
            if (id == IDM_ED_CUT) { Sci(ctx->edit, SCI_CUT); return 0; }
            if (id == IDM_ED_COPY) { Sci(ctx->edit, SCI_COPY); return 0; }
            if (id == IDM_ED_PASTE) { Sci(ctx->edit, SCI_PASTE); return 0; }
            if (id == IDM_ED_SELECTALL) { Sci(ctx->edit, SCI_SELECTALL); return 0; }
            if (id == IDC_ED_SYNTAX && code == CBN_SELCHANGE) {
                int sel = (int)SendDlgItemMessageW(hwnd, IDC_ED_SYNTAX, CB_GETCURSEL, 0, 0);
                ApplySyntaxChoice(ctx, sel);
                UpdateMenuChecks(ctx);
                return 0;
            }
            if (id == IDM_ED_FIND) { ShowFindBar(ctx); return 0; }
            if (id == IDM_ED_VIEW_SOURCE) { SetEditorViewMode(ctx, 0); return 0; }
            if (id == IDM_ED_VIEW_PREVIEW) { SetEditorViewMode(ctx, 1); return 0; }
            if (id == IDM_ED_VIEW_SPLIT) { SetEditorViewMode(ctx, 2); return 0; }
            if (id == IDM_ED_FINDNEXT) { FindTextDirection(ctx, false); return 0; }
            if (id == IDM_ED_FINDPREV) { FindTextDirection(ctx, true); return 0; }
            if (id == IDM_ED_ZOOMIN) { Sci(ctx->edit, SCI_ZOOMIN, 0, 0); UpdateMarginWidth(ctx); return 0; }
            if (id == IDM_ED_ZOOMOUT) { Sci(ctx->edit, SCI_ZOOMOUT, 0, 0); UpdateMarginWidth(ctx); return 0; }
            if (id == IDM_ED_ZOOMRESET) { Sci(ctx->edit, SCI_SETZOOM, 0, 0); UpdateMarginWidth(ctx); return 0; }
            if (id == IDM_ED_WORDWRAP) {
                ctx->wrap = !ctx->wrap;
                Sci(ctx->edit, SCI_SETWRAPMODE, ctx->wrap ? SC_WRAP_WORD : SC_WRAP_NONE, 0);
                UpdateMarginWidth(ctx);
                UpdateMenuChecks(ctx);
                return 0;
            }
            if (id == IDM_ED_EOL) {
                ctx->usesCrlf = !ctx->usesCrlf;
                UpdateMenuChecks(ctx);
                if (ctx->status) SetWindowTextW(ctx->status, ctx->usesCrlf ? L"Line endings: CRLF" : L"Line endings: LF");
                return 0;
            }
            if (id == IDM_ED_TRIM) { TrimTrailingWhitespace(ctx); return 0; }
            if (id == IDM_ED_TABS) { TabsToSpaces(ctx); return 0; }
            if (id == IDM_ED_SAVECLOSE) { SaveEditor(ctx, true); return 0; }
            if (id == IDM_ED_SYNTAX_AUTO) {
                ApplySyntaxChoice(ctx, 0);
                if (ctx->syntaxCombo) SendMessageW(ctx->syntaxCombo, CB_SETCURSEL, 0, 0);
                UpdateMenuChecks(ctx);
                return 0;
            }
            if (id >= IDM_ED_SYNTAX_BASE && id < IDM_ED_SYNTAX_BASE + 64) {
                int idx = id - IDM_ED_SYNTAX_BASE;
                ApplySyntaxChoice(ctx, idx + 1);
                if (ctx->syntaxCombo) SendMessageW(ctx->syntaxCombo, CB_SETCURSEL, idx + 1, 0);
                UpdateMenuChecks(ctx);
                return 0;
            }
            if (id == IDM_ED_READONLY) {
                ctx->readOnly = !ctx->readOnly;
                Sci(ctx->edit, SCI_SETREADONLY, ctx->readOnly ? 1 : 0, 0);
                UpdateTitle(ctx);
                UpdateStatus(ctx);
                UpdateMenuChecks(ctx);
                return 0;
            }
            break;
        }
        case WM_NOTIFY: {
            auto* nm = (NMHDR*)lParam;
            if (!ctx || !nm || nm->hwndFrom != ctx->edit) break;
            if (nm->code == SCN_STYLENEEDED) {
                if (!ctx->coloring) HighlightDocument(ctx);
                return 0;
            }
            if (nm->code == SCN_MODIFIED || nm->code == SCN_UPDATEUI) {
                if (nm->code == SCN_MODIFIED) {
                    auto* scn = (SCNotification*)lParam;
                    if (scn->modificationType & (SC_MOD_INSERTTEXT | SC_MOD_DELETETEXT)) {
                        if (!ctx->coloring && !ctx->loading) {
                            if (ctx->highlightTimer) KillTimer(hwnd, 1);
                            ctx->highlightTimer = 1;
                            SetTimer(hwnd, 1, 120, nullptr);
                        }
                    }
                }
                UpdateMarginWidth(ctx);
                UpdateStatus(ctx);
                UpdateTitle(ctx);
                return 0;
            }
            if (nm->code == SCN_SAVEPOINTREACHED || nm->code == SCN_SAVEPOINTLEFT) {
                UpdateTitle(ctx);
                return 0;
            }
            break;
        }
        case WM_DRAWITEM: {
            auto* di = (DRAWITEMSTRUCT*)lParam;
            if (!di) break;
            HDC dc = di->hDC;
            RECT r = di->rcItem;
            bool pressed = (di->itemState & ODS_SELECTED) != 0;
            bool disabled = (di->itemState & ODS_DISABLED) != 0;
            bool focused = (di->itemState & ODS_FOCUS) != 0;
            HBRUSH bg = CreateSolidBrush(pressed ? RGB(214, 224, 238) : RGB(243, 243, 243));
            FillRect(dc, &r, bg);
            DeleteObject(bg);
            HPEN bp = CreatePen(PS_SOLID, 1, focused ? RGB(70, 130, 200) : RGB(216, 220, 228));
            HGDIOBJ op = SelectObject(dc, bp);
            HGDIOBJ ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
            RoundRect(dc, r.left, r.top, r.right, r.bottom, 5, 5);
            SelectObject(dc, ob); SelectObject(dc, op);
            DeleteObject(bp);
            DrawToolIcon(dc, (int)di->CtlID, (r.left + r.right) / 2, (r.top + r.bottom) / 2, disabled, pressed);
            return TRUE;
        }
        case WM_INITMENUPOPUP:
            if (ctx) UpdateMenuChecks(ctx);
            return 0;
        case WM_CTLCOLORSTATIC: {
            if (ctx && (HWND)lParam == ctx->previewHost_ && ctx->previewBg_) {
                HDC dc = (HDC)wParam;
                SetTextColor(dc, RGB(210, 212, 216));
                SetBkColor(dc, RGB(30, 30, 30));
                return (LRESULT)ctx->previewBg_;
            }
            break;
        }
        case WM_CLOSE:
            CloseEditor(ctx);
            return 0;
        case WM_DESTROY:
            SaveEditorPlacement(hwnd);
            if (ctx) {
                if (ctx->highlightTimer) KillTimer(hwnd, 1);
                ctx->webPreview_.reset();
                if (ctx->previewBg_) { DeleteObject(ctx->previewBg_); ctx->previewBg_ = nullptr; }
                if (ctx->menu) DestroyMenu(ctx->menu);
                delete ctx;
                SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            }
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static std::wstring EditorLayoutIniPath() {
    return JoinPathW(GetAppDataDir(), L"editor_window.ini");
}

static int IniGetInt(const std::wstring& path, const wchar_t* key, int defVal) {
    wchar_t buf[64] = {0};
    if (GetPrivateProfileStringW(L"Editor", key, L"", buf, 63, path.c_str()) <= 0) return defVal;
    return _wtoi(buf);
}

static void SaveEditorPlacement(HWND hwnd) {
    if (!hwnd || !IsWindow(hwnd)) return;
    WINDOWPLACEMENT wp{};
    wp.length = sizeof(wp);
    if (!GetWindowPlacement(hwnd, &wp)) return;
    bool maximized = (wp.showCmd == SW_SHOWMAXIMIZED);
    RECT r = wp.rcNormalPosition;
    int w = r.right - r.left, h = r.bottom - r.top;
    if (w < 200 || h < 150) return;
    std::wstring ini = EditorLayoutIniPath();
    wchar_t num[32];
    swprintf(num, 32, L"%d", (int)r.left);
    WritePrivateProfileStringW(L"Editor", L"Left", num, ini.c_str());
    swprintf(num, 32, L"%d", (int)r.top);
    WritePrivateProfileStringW(L"Editor", L"Top", num, ini.c_str());
    swprintf(num, 32, L"%d", w);
    WritePrivateProfileStringW(L"Editor", L"Width", num, ini.c_str());
    swprintf(num, 32, L"%d", h);
    WritePrivateProfileStringW(L"Editor", L"Height", num, ini.c_str());
    WritePrivateProfileStringW(L"Editor", L"Maximized", maximized ? L"1" : L"0", ini.c_str());
}

static bool RectUsableOnDesktop(const RECT& r) {
    HMONITOR mon = MonitorFromRect(&r, MONITOR_DEFAULTTONULL);
    if (!mon) return false;
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(mon, &mi)) return false;
    RECT inter{};
    if (!IntersectRect(&inter, &r, &mi.rcWork)) return false;
    int iw = inter.right - inter.left;
    int ih = inter.bottom - inter.top;
    return iw >= 120 && ih >= 80;
}

static void ComputeEditorPlacement(HWND owner, int& x, int& y, int& w, int& h, bool& maximized) {
    std::wstring ini = EditorLayoutIniPath();
    w = IniGetInt(ini, L"Width", 980);
    h = IniGetInt(ini, L"Height", 700);
    x = IniGetInt(ini, L"Left", INT_MIN);
    y = IniGetInt(ini, L"Top", INT_MIN);
    maximized = IniGetInt(ini, L"Maximized", 0) != 0;
    if (w < 480) w = 480;
    if (h < 320) h = 320;
    if (w > 4000) w = 4000;
    if (h > 3000) h = 3000;
    if (x != INT_MIN && y != INT_MIN) {
        RECT r{x, y, x + w, y + h};
        if (RectUsableOnDesktop(r)) return;
    }
    // First launch or saved position is off-screen: put the editor just left of KubaTerm.
    HMONITOR mon = owner && IsWindow(owner) ? MonitorFromWindow(owner, MONITOR_DEFAULTTOPRIMARY)
                                            : MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(mon, &mi)) {
        mi.rcWork = RECT{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    }
    RECT ow{};
    if (owner && IsWindow(owner)) GetWindowRect(owner, &ow);
    else ow = RECT{mi.rcWork.left, mi.rcWork.top, mi.rcWork.left + 800, mi.rcWork.bottom};
    x = ow.left - w - 12;
    y = ow.top + ((ow.bottom - ow.top) - h) / 2;
    const RECT& work = mi.rcWork;
    if (x < work.left) {
        // No room to the left: fall back to the right side, then clamp inside the work area.
        x = ow.right + 12;
        if (x + w > work.right) x = work.left + std::max(0, (((int)work.right - (int)work.left) - w) / 2);
    }
    if (y + h > work.bottom) y = work.bottom - h;
    if (y < work.top) y = work.top;
    if (x + w > work.right) x = work.right - w;
    if (x < work.left) x = work.left;
}

void ShowInternalEditor(HWND owner, const std::wstring& localPath, const std::wstring& displayName,
                        std::function<void(const std::wstring&)> onSaved) {
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = EditorWndProc;
        wc.hInstance = g_hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = kEditorClass;
        wc.hIcon = LoadIconW(g_hInst, MAKEINTRESOURCEW(101));
        RegisterClassExW(&wc);
        WNDCLASSEXW wc2{};
        wc2.cbSize = sizeof(wc2);
        wc2.style = CS_HREDRAW | CS_VREDRAW;
        wc2.lpfnWndProc = ViewTabsWndProc;
        wc2.hInstance = g_hInst;
        wc2.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc2.hbrBackground = nullptr;
        wc2.lpszClassName = kViewTabsClass;
        RegisterClassExW(&wc2);
        registered = true;
    }
    auto* ctx = new EditorCtx();
    ctx->path = localPath;
    ctx->name = displayName;
    ctx->onSaved = std::move(onSaved);
    int x = 0, y = 0, w = 980, h = 700;
    bool maximized = false;
    ComputeEditorPlacement(owner, x, y, w, h, maximized);
    // Independent top-level window (no owner) so clicking KubaTerm brings it above the editor.
    HWND hwnd = CreateWindowExW(0, kEditorClass, displayName.c_str(),
                                WS_OVERLAPPEDWINDOW | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
                                x, y, w, h,
                                nullptr, nullptr, g_hInst, ctx);
    if (!hwnd) {
        delete ctx;
        return;
    }
    ShowWindow(hwnd, maximized ? SW_SHOWMAXIMIZED : SW_SHOW);
    UpdateWindow(hwnd);
    SetForegroundWindow(hwnd);
    if (ctx->edit) SetFocus(ctx->edit);
}
