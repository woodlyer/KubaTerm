#include "editor.h"
#include <commctrl.h>
#include <richedit.h>
#include <windowsx.h>
#include <unordered_set>
#include <vector>

static const wchar_t* kEditorClass = L"KubaTermEditorWindow";
static const wchar_t* kGutterClass = L"KubaTermEditorGutter";
static const int IDC_ED_TEXT = 2301;
static const int IDC_ED_SAVE = 2302;
static const int IDC_ED_CLOSE = 2303;
static const int IDC_ED_STATUS = 2304;
static const int IDC_ED_GUTTER = 2305;
static const int IDC_ED_FIND = 2306;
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
    HMENU menu = nullptr;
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
    Lang lang = Lang::Plain;
    int lineHeight = 19;
    int highlightTimer = 0;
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

static std::wstring GetEditText(HWND edit) {
    GETTEXTLENGTHEX gtl{};
    gtl.flags = GTL_DEFAULT;
    gtl.codepage = 1200;
    LRESULT len = SendMessageW(edit, EM_GETTEXTLENGTHEX, (WPARAM)&gtl, 0);
    if (len <= 0) return L"";
    std::wstring s((size_t)len + 4, L'\0');
    GETTEXTEX gte{};
    gte.cb = (DWORD)((len + 2) * sizeof(wchar_t));
    gte.flags = GT_DEFAULT;
    gte.codepage = 1200;
    LRESULT got = SendMessageW(edit, EM_GETTEXTEX, (WPARAM)&gte, (LPARAM)s.data());
    if (got < 0) got = 0;
    if (got >= 0) s.resize((size_t)std::min<LRESULT>(got, len + 1));
    s.resize(wcslen(s.c_str()));
    return s;
}

static void ApplyCharFormat(HWND edit, uint32_t color, bool underline, bool bold) {
    CHARFORMAT2W cf{};
    cf.cbSize = sizeof(cf);
    cf.dwMask = CFM_COLOR | CFM_UNDERLINE | CFM_BOLD;
    cf.crTextColor = RGB((color >> 16) & 0xFF, (color >> 8) & 0xFF, color & 0xFF);
    cf.dwEffects = (underline ? CFE_UNDERLINE : 0) | (bold ? CFE_BOLD : 0);
    SendMessageW(edit, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
}

static void ApplyDefaultCharFormat(EditorCtx* ctx) {
    CHARFORMAT2W cf{};
    cf.cbSize = sizeof(cf);
    cf.dwMask = CFM_COLOR | CFM_FACE | CFM_SIZE | CFM_BOLD | CFM_UNDERLINE;
    cf.crTextColor = RGB(0xD4, 0xD4, 0xD4);
    cf.yHeight = 210;
    cf.dwEffects = 0;
    wcscpy_s(cf.szFaceName, L"Consolas");
    SendMessageW(ctx->edit, EM_SETCHARFORMAT, SCF_DEFAULT | SCF_ALL, (LPARAM)&cf);
}

static void UpdateLineHeight(EditorCtx* ctx) {
    if (!ctx || !ctx->edit) return;
    int count = (int)SendMessageW(ctx->edit, EM_GETLINECOUNT, 0, 0);
    int fallback = 19;
    if (ctx->font) {
        HDC dc = GetDC(ctx->edit);
        if (dc) {
            HGDIOBJ of = SelectObject(dc, ctx->font);
            TEXTMETRICW tm{};
            if (GetTextMetricsW(dc, &tm)) fallback = std::max(12, (int)tm.tmHeight + (int)tm.tmExternalLeading + 3);
            SelectObject(dc, of);
            ReleaseDC(ctx->edit, dc);
        }
    }
    ctx->lineHeight = fallback;
    if (count >= 2) {
        int i0 = (int)SendMessageW(ctx->edit, EM_LINEINDEX, 0, 0);
        int i1 = (int)SendMessageW(ctx->edit, EM_LINEINDEX, 1, 0);
        if (i0 >= 0 && i1 >= 0) {
            POINTL p0{}, p1{};
            LRESULT r0 = SendMessageW(ctx->edit, EM_POSFROMCHAR, (WPARAM)&p0, (LPARAM)i0);
            LRESULT r1 = SendMessageW(ctx->edit, EM_POSFROMCHAR, (WPARAM)&p1, (LPARAM)i1);
            if (r0 != -1 && r1 != -1) {
                int d = p1.y - p0.y;
                if (d >= 8 && d <= 120) ctx->lineHeight = d;
            }
        }
    }
}

static void HighlightDocument(EditorCtx* ctx) {
    if (!ctx || !ctx->edit || ctx->coloring) return;
    ctx->coloring = true;
    HWND edit = ctx->edit;
    int totalChars = (int)SendMessageW(edit, WM_GETTEXTLENGTH, 0, 0);
    if (totalChars <= 0) {
        ctx->coloring = false;
        return;
    }
    std::wstring text = GetEditText(edit);
    std::vector<std::wstring> lines;
    {
        std::wstring cur;
        for (size_t i = 0; i < text.size(); ++i) {
            wchar_t c = text[i];
            if (c == L'\r') {
                if (i + 1 < text.size() && text[i + 1] == L'\n') ++i;
                lines.push_back(cur); cur.clear();
            } else if (c == L'\n') {
                lines.push_back(cur); cur.clear();
            } else {
                cur.push_back(c);
            }
        }
        lines.push_back(cur);
    }
    int lineCount = (int)SendMessageW(edit, EM_GETLINECOUNT, 0, 0);
    CHARRANGE oldSel{};
    SendMessageW(edit, EM_EXGETSEL, 0, (LPARAM)&oldSel);
    SendMessageW(edit, EM_HIDESELECTION, TRUE, 0);
    SendMessageW(edit, WM_SETREDRAW, FALSE, 0);

    CHARRANGE all{0, totalChars};
    SendMessageW(edit, EM_EXSETSEL, 0, (LPARAM)&all);
    ApplyCharFormat(edit, C_DEFAULT, false, false);

    int state = 0;
    int maxLines = std::min((int)lines.size(), lineCount);
    if (maxLines > 30000) maxLines = 30000;
    for (int ln = 0; ln < maxLines; ++ln) {
        const std::wstring& line = lines[(size_t)ln];
        if (line.empty()) continue;
        std::vector<StyleSpan> spans;
        TokenizeLine(line, ctx, state, spans);
        if (spans.empty()) continue;
        int lineStart = (int)SendMessageW(edit, EM_LINEINDEX, (WPARAM)ln, 0);
        if (lineStart < 0) continue;
        int lineLen = (int)SendMessageW(edit, EM_LINELENGTH, (WPARAM)lineStart, 0);
        int maxCol = std::min((int)line.size(), lineLen > 0 ? lineLen : (int)line.size());
        for (const auto& sp : spans) {
            int s = std::max(0, sp.start);
            int e = std::min(maxCol, sp.start + sp.len);
            if (e <= s) continue;
            CHARRANGE r{lineStart + s, lineStart + e};
            SendMessageW(edit, EM_EXSETSEL, 0, (LPARAM)&r);
            ApplyCharFormat(edit, sp.color, sp.underline, sp.bold);
        }
    }
    SendMessageW(edit, EM_EXSETSEL, 0, (LPARAM)&oldSel);
    SendMessageW(edit, EM_HIDESELECTION, FALSE, 0);
    SendMessageW(edit, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(edit, nullptr, TRUE);
    ctx->coloring = false;
}

static void UpdateTitle(EditorCtx* ctx) {
    if (!ctx || !ctx->hwnd) return;
    std::wstring title = (ctx->modified ? L"*" : L"") + ctx->name + L" - KubaTerm Editor [" +
                         LangName(ctx->lang) + (ctx->readOnly ? L" - Preview" : L"") + L"]";
    SetWindowTextW(ctx->hwnd, title.c_str());
}

static void UpdateStatus(EditorCtx* ctx) {
    if (!ctx || !ctx->edit || !ctx->status) return;
    CHARRANGE sel{};
    SendMessageW(ctx->edit, EM_EXGETSEL, 0, (LPARAM)&sel);
    int pos = (int)sel.cpMin;
    int line = (int)SendMessageW(ctx->edit, EM_LINEFROMCHAR, (WPARAM)pos, 0);
    int lineStart = (int)SendMessageW(ctx->edit, EM_LINEINDEX, (WPARAM)line, 0);
    int col = pos - lineStart;
    if (line < 0) line = 0;
    if (col < 0) col = 0;
    std::wstring s = L"Ln " + std::to_wstring(line + 1) + L", Col " + std::to_wstring(col + 1) +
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
    const int barH = 38;
    int lineCount = ctx->edit ? (int)SendMessageW(ctx->edit, EM_GETLINECOUNT, 0, 0) : 1;
    int digits = 2;
    for (int n = std::max(1, lineCount); n >= 100; n /= 10) ++digits;
    int gutterW = digits * 8 + 20;
    int editH = std::max(20, H - barH);
    if (ctx->gutter) MoveWindow(ctx->gutter, 0, 0, gutterW, editH, TRUE);
    if (ctx->edit) MoveWindow(ctx->edit, gutterW, 0, std::max(50, W - gutterW), editH, TRUE);
    if (ctx->status) MoveWindow(ctx->status, 10, H - barH, std::max(80, W - 420), barH, TRUE);
    int findW = 180;
    int findX = std::max(10, W - 160 - findW - 10);
    if (ctx->findEdit) MoveWindow(ctx->findEdit, findX, H - barH + 7, findW, 24, TRUE);
    if (ctx->saveBtn) MoveWindow(ctx->saveBtn, W - 168, H - barH + 6, 76, 26, TRUE);
    if (ctx->closeBtn) MoveWindow(ctx->closeBtn, W - 86, H - barH + 6, 76, 26, TRUE);
}

static bool SaveEditor(EditorCtx* ctx, bool closeAfter) {
    if (!ctx || !ctx->edit) return false;
    std::wstring text = GetEditText(ctx->edit);
    if (!WriteFileUtf8Ex(ctx->path, text, ctx->usesCrlf)) {
        MessageBoxW(ctx->hwnd, Tr(L"保存本地文件失败。", L"Failed to save the local file."),
                    L"KubaTerm", MB_OK | MB_ICONERROR);
        return false;
    }
    ctx->modified = false;
    ctx->savedOnce = true;
    if (ctx->onSaved) ctx->onSaved(ctx->path);
    if (ctx->status) {
        CHARRANGE oldSel{};
        SendMessageW(ctx->edit, EM_EXGETSEL, 0, (LPARAM)&oldSel);
        UpdateStatus(ctx);
        std::wstring msg = L"Saved & uploaded";
        SetWindowTextW(ctx->status, msg.c_str());
        // status returns to Ln/Col on next edit/selection
    }
    UpdateTitle(ctx);
    if (closeAfter) DestroyWindow(ctx->hwnd);
    return true;
}

static void CloseEditor(EditorCtx* ctx) {
    if (!ctx) return;
    if (ctx->modified) {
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

static bool FindNext(EditorCtx* ctx) {
    if (!ctx || !ctx->edit || !ctx->findEdit) return false;
    wchar_t buf[512] = {0};
    GetWindowTextW(ctx->findEdit, buf, 511);
    std::wstring needle = buf;
    if (needle.empty()) return false;
    CHARRANGE sel{};
    SendMessageW(ctx->edit, EM_EXGETSEL, 0, (LPARAM)&sel);
    LONG start = sel.cpMax;
    int total = (int)SendMessageW(ctx->edit, WM_GETTEXTLENGTH, 0, 0);
    for (int pass = 0; pass < 2; ++pass) {
        FINDTEXTEXW ft{};
        ft.chrg.cpMin = pass == 0 ? start : 0;
        ft.chrg.cpMax = total;
        ft.lpstrText = needle.c_str();
        LRESULT found = SendMessageW(ctx->edit, EM_FINDTEXTEXW, FR_DOWN, (LPARAM)&ft);
        if (found != -1) {
            CHARRANGE r{ft.chrgText.cpMin, ft.chrgText.cpMax};
            SendMessageW(ctx->edit, EM_EXSETSEL, 0, (LPARAM)&r);
            SendMessageW(ctx->edit, EM_SCROLLCARET, 0, 0);
            SetFocus(ctx->edit);
            return true;
        }
    }
    MessageBeep(MB_OK);
    return false;
}

static void ShowFindBar(EditorCtx* ctx) {
    if (!ctx || !ctx->findEdit) return;
    ShowWindow(ctx->findEdit, SW_SHOW);
    SetFocus(ctx->findEdit);
    SendMessageW(ctx->findEdit, EM_SETSEL, 0, -1);
    LayoutEditor(ctx);
}

static LRESULT CALLBACK EditorEditSubclass(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam,
                                           UINT_PTR, DWORD_PTR ref) {
    auto* ctx = reinterpret_cast<EditorCtx*>(ref);
    if (ctx && msg == WM_KEYDOWN) {
        bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        if (ctrl && wParam == 'S') { SaveEditor(ctx, false); return 0; }
        if (ctrl && wParam == 'F') { ShowFindBar(ctx); return 0; }
    }
    LRESULT r = DefSubclassProc(hwnd, msg, wParam, lParam);
    if (ctx) {
        switch (msg) {
            case WM_VSCROLL:
            case WM_HSCROLL:
            case WM_MOUSEWHEEL:
            case WM_KEYDOWN:
            case WM_KEYUP:
            case WM_LBUTTONUP:
            case WM_SIZE:
                if (ctx->gutter) InvalidateRect(ctx->gutter, nullptr, FALSE);
                UpdateStatus(ctx);
                break;
            case WM_NCDESTROY:
                RemoveWindowSubclass(hwnd, EditorEditSubclass, 1);
                break;
            default: break;
        }
    }
    return r;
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

static LRESULT CALLBACK GutterWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = reinterpret_cast<EditorCtx*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_NCCREATE: {
            auto* cs = (CREATESTRUCTW*)lParam;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
            return TRUE;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd, &ps);
            RECT rc{};
            GetClientRect(hwnd, &rc);
            HBRUSH bg = CreateSolidBrush(RGB(37, 37, 38));
            FillRect(dc, &rc, bg);
            DeleteObject(bg);
            HPEN sep = CreatePen(PS_SOLID, 1, RGB(62, 62, 66));
            HGDIOBJ op = SelectObject(dc, sep);
            MoveToEx(dc, rc.right - 1, 0, nullptr);
            LineTo(dc, rc.right - 1, rc.bottom);
            SelectObject(dc, op);
            DeleteObject(sep);
            if (ctx && ctx->edit) {
                SetBkMode(dc, TRANSPARENT);
                SetTextColor(dc, RGB(133, 133, 133));
                HGDIOBJ of = SelectObject(dc, ctx->gutterFont ? ctx->gutterFont : ctx->uiFont);
                int first = (int)SendMessageW(ctx->edit, EM_GETFIRSTVISIBLELINE, 0, 0);
                int total = (int)SendMessageW(ctx->edit, EM_GETLINECOUNT, 0, 0);
                int lh = ctx->lineHeight > 4 ? ctx->lineHeight : 19;
                int topY = 0;
                if (first < total) {
                    int idx = (int)SendMessageW(ctx->edit, EM_LINEINDEX, (WPARAM)first, 0);
                    POINTL pt{};
                    if (idx >= 0 && SendMessageW(ctx->edit, EM_POSFROMCHAR, (WPARAM)&pt, (LPARAM)idx) != -1) {
                        topY = pt.y;
                        if (first + 1 < total) {
                            int idx2 = (int)SendMessageW(ctx->edit, EM_LINEINDEX, (WPARAM)(first + 1), 0);
                            POINTL pt2{};
                            if (idx2 >= 0 && SendMessageW(ctx->edit, EM_POSFROMCHAR, (WPARAM)&pt2, (LPARAM)idx2) != -1) {
                                int d = pt2.y - pt.y;
                                if (d >= 8 && d <= 120) lh = d;
                            }
                        }
                    }
                }
                int maxLines = std::min(total, first + ((int)rc.bottom / std::max(8, lh)) + 3);
                for (int ln = first; ln < maxLines; ++ln) {
                    int y = topY + (ln - first) * lh;
                    if (y > rc.bottom) break;
                    if (y + lh < 0) continue;
                    std::wstring num = std::to_wstring(ln + 1);
                    RECT nr{0, y, rc.right - 8, y + lh};
                    DrawTextW(dc, num.c_str(), (int)num.size(), &nr,
                              DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                }
                SelectObject(dc, of);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        default: break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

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
            ctx->font = CreateFontW(-15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                    OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                    FIXED_PITCH | FF_MODERN, L"Consolas");
            ctx->gutterFont = CreateFontW(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                          OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                          FIXED_PITCH | FF_MODERN, L"Consolas");

            HMENU bar = CreateMenu();
            HMENU fm = CreatePopupMenu();
            AppendMenuW(fm, MF_STRING, IDM_ED_SAVE, Tr(L"保存\tCtrl+S", L"&Save\tCtrl+S"));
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
            AppendMenuW(em, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(em, MF_STRING, IDM_ED_FIND, Tr(L"查找\tCtrl+F", L"&Find\tCtrl+F"));
            AppendMenuW(bar, MF_POPUP, (UINT_PTR)em, Tr(L"编辑(&E)", L"&Edit"));
            HMENU vm = CreatePopupMenu();
            AppendMenuW(vm, MF_STRING, IDM_ED_READONLY, Tr(L"只读预览", L"Read-only &Preview"));
            AppendMenuW(bar, MF_POPUP, (UINT_PTR)vm, Tr(L"视图(&V)", L"&View"));
            ctx->menu = bar;
            SetMenu(hwnd, bar);

            if (!LoadLibraryW(L"Msftedit.dll")) {
                MessageBoxW(hwnd, L"Msftedit.dll is not available.", L"KubaTerm", MB_OK | MB_ICONERROR);
                return -1;
            }
            ctx->gutter = CreateWindowExW(0, kGutterClass, L"",
                                          WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
                                          0, 0, 48, 100, hwnd, (HMENU)(INT_PTR)IDC_ED_GUTTER, g_hInst, ctx);
            ctx->edit = CreateWindowExW(WS_EX_CLIENTEDGE, MSFTEDIT_CLASS, L"",
                                        WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL | WS_CLIPSIBLINGS |
                                        WS_TABSTOP | ES_MULTILINE | ES_AUTOVSCROLL | ES_AUTOHSCROLL | ES_NOHIDESEL,
                                        0, 0, 100, 100, hwnd, (HMENU)(INT_PTR)IDC_ED_TEXT, g_hInst, nullptr);
            if (!ctx->edit) return -1;
            SendMessageW(ctx->edit, EM_SETBKGNDCOLOR, 0, (LPARAM)RGB(30, 30, 30));
            SendMessageW(ctx->edit, EM_EXLIMITTEXT, 0, 64 * 1024 * 1024);
            SendMessageW(ctx->edit, EM_SETUNDOLIMIT, 200, 0);
            SendMessageW(ctx->edit, EM_AUTOURLDETECT, FALSE, 0);
            SendMessageW(ctx->edit, EM_SETTARGETDEVICE, 0, 1);
            SendMessageW(ctx->edit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(6, 6));
            ApplyDefaultCharFormat(ctx);
            SetWindowSubclass(ctx->edit, EditorEditSubclass, 1, (DWORD_PTR)ctx);

            ctx->findEdit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                            WS_CHILD | ES_AUTOHSCROLL,
                                            0, 0, 10, 10, hwnd, (HMENU)(INT_PTR)IDC_ED_FIND, g_hInst, nullptr);
            if (ctx->findEdit) {
                SendMessageW(ctx->findEdit, WM_SETFONT, (WPARAM)ctx->uiFont, TRUE);
                SetWindowSubclass(ctx->findEdit, EditorFindSubclass, 2, (DWORD_PTR)ctx);
            }
            ctx->status = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE,
                                          0, 0, 10, 10, hwnd, (HMENU)(INT_PTR)IDC_ED_STATUS, g_hInst, nullptr);
            ctx->saveBtn = CreateWindowExW(0, L"BUTTON", Tr(L"保存", L"Save"),
                                           WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                           0, 0, 10, 10, hwnd, (HMENU)(INT_PTR)IDC_ED_SAVE, g_hInst, nullptr);
            ctx->closeBtn = CreateWindowExW(0, L"BUTTON", Tr(L"关闭", L"Close"),
                                            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                            0, 0, 10, 10, hwnd, (HMENU)(INT_PTR)IDC_ED_CLOSE, g_hInst, nullptr);
            for (HWND c : {ctx->status, ctx->saveBtn, ctx->closeBtn}) {
                if (c && ctx->uiFont) SendMessageW(c, WM_SETFONT, (WPARAM)ctx->uiFont, TRUE);
            }
            SendMessageW(ctx->edit, WM_SETFONT, (WPARAM)ctx->font, TRUE);
            LayoutEditor(ctx);
            SendMessageW(ctx->edit, EM_SETTARGETDEVICE, 0, 1);
            UpdateLineHeight(ctx);

            std::wstring text;
            bool ok = ReadFileUtf8(ctx->path, text, ctx->usesCrlf);
            std::wstring display;
            display.reserve(text.size() + 32);
            for (wchar_t c : text) {
                if (c == L'\r') continue;
                if (c == L'\n') display += L"\r\n";
                else display.push_back(c);
            }
            ctx->loading = true;
            SetWindowTextW(ctx->edit, display.c_str());
            ctx->loading = false;
            ctx->modified = false;
            if (!ok && ctx->status)
                SetWindowTextW(ctx->status, Tr(L"无法读取文件内容。", L"Cannot read file contents."));
            ApplyDefaultCharFormat(ctx);
            HighlightDocument(ctx);
            SendMessageW(ctx->edit, EM_SETMODIFY, FALSE, 0);
            SendMessageW(ctx->edit, EM_SETSEL, 0, 0);
            UpdateLineHeight(ctx);
            LayoutEditor(ctx);
            UpdateStatus(ctx);
            UpdateTitle(ctx);
            if (ctx->edit) SetFocus(ctx->edit);
            return 0;
        }
        case WM_SIZE:
            LayoutEditor(ctx);
            if (ctx && ctx->gutter) InvalidateRect(ctx->gutter, nullptr, FALSE);
            return 0;
        case WM_SETFOCUS:
            if (ctx && ctx->edit) SetFocus(ctx->edit);
            return 0;
        case WM_TIMER:
            if (ctx && wParam == 1) {
                KillTimer(hwnd, 1);
                ctx->highlightTimer = 0;
                HighlightDocument(ctx);
                UpdateLineHeight(ctx);
                UpdateStatus(ctx);
                if (ctx->gutter) InvalidateRect(ctx->gutter, nullptr, FALSE);
                return 0;
            }
            break;
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            int code = HIWORD(wParam);
            if (!ctx) break;
            if (id == IDC_ED_TEXT && code == EN_CHANGE && !ctx->loading && !ctx->coloring) {
                ctx->modified = true;
                UpdateTitle(ctx);
                UpdateStatus(ctx);
                if (ctx->highlightTimer) KillTimer(hwnd, 1);
                ctx->highlightTimer = 1;
                SetTimer(hwnd, 1, 260, nullptr);
                if (ctx->gutter) InvalidateRect(ctx->gutter, nullptr, FALSE);
                return 0;
            }
            if (id == IDC_ED_SAVE && code == BN_CLICKED) { SaveEditor(ctx, false); return 0; }
            if (id == IDC_ED_CLOSE && code == BN_CLICKED) { CloseEditor(ctx); return 0; }
            if (id == IDM_ED_SAVE) { SaveEditor(ctx, false); return 0; }
            if (id == IDM_ED_CLOSE) { CloseEditor(ctx); return 0; }
            if (id == IDM_ED_UNDO) { SendMessageW(ctx->edit, EM_UNDO, 0, 0); return 0; }
            if (id == IDM_ED_REDO) { SendMessageW(ctx->edit, 0x0454, 0, 0); return 0; }
            if (id == IDM_ED_CUT) { SendMessageW(ctx->edit, WM_CUT, 0, 0); return 0; }
            if (id == IDM_ED_COPY) { SendMessageW(ctx->edit, WM_COPY, 0, 0); return 0; }
            if (id == IDM_ED_PASTE) { SendMessageW(ctx->edit, WM_PASTE, 0, 0); return 0; }
            if (id == IDM_ED_SELECTALL) { SendMessageW(ctx->edit, EM_SETSEL, 0, -1); return 0; }
            if (id == IDM_ED_FIND) { ShowFindBar(ctx); return 0; }
            if (id == IDM_ED_READONLY) {
                ctx->readOnly = !ctx->readOnly;
                SendMessageW(ctx->edit, EM_SETREADONLY, ctx->readOnly ? TRUE : FALSE, 0);
                UpdateTitle(ctx);
                UpdateStatus(ctx);
                return 0;
            }
            break;
        }
        case WM_NOTIFY: {
            auto* nm = (NMHDR*)lParam;
            if (ctx && nm && nm->hwndFrom == ctx->edit) {
                if (nm->code == EN_SELCHANGE) UpdateStatus(ctx);
                if (nm->code == EN_VSCROLL && ctx->gutter) InvalidateRect(ctx->gutter, nullptr, FALSE);
            }
            break;
        }
        case WM_KEYDOWN:
            if (ctx && wParam == 'S' && (GetKeyState(VK_CONTROL) & 0x8000)) {
                SaveEditor(ctx, false);
                return 0;
            }
            break;
        case WM_CLOSE:
            CloseEditor(ctx);
            return 0;
        case WM_DESTROY:
            if (ctx) {
                if (ctx->highlightTimer) KillTimer(hwnd, 1);
                if (ctx->font) DeleteObject(ctx->font);
                if (ctx->gutterFont) DeleteObject(ctx->gutterFont);
                if (ctx->menu) DestroyMenu(ctx->menu);
                delete ctx;
                SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            }
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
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
        wc.lpfnWndProc = GutterWndProc;
        wc.hbrBackground = nullptr;
        wc.lpszClassName = kGutterClass;
        RegisterClassExW(&wc);
        registered = true;
    }
    auto* ctx = new EditorCtx();
    ctx->path = localPath;
    ctx->name = displayName;
    ctx->onSaved = std::move(onSaved);
    HWND h = CreateWindowExW(0, kEditorClass, displayName.c_str(),
                             WS_OVERLAPPEDWINDOW | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
                             CW_USEDEFAULT, CW_USEDEFAULT, 980, 700,
                             owner, nullptr, g_hInst, ctx);
    if (!h) {
        delete ctx;
        return;
    }
    ShowWindow(h, SW_SHOW);
    UpdateWindow(h);
    if (ctx->edit) SetFocus(ctx->edit);
}
