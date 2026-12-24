#include "highlight_syntax.h"

// Built-in output syntax definitions ported from the clean-room Elio project.
// Standard keywords (OK / warning / error / information) plus shell, Cisco, Perl and SQL sets.

namespace {
constexpr uint32_t Red = 0xFF6060;
constexpr uint32_t Green = 0x18ED93;
constexpr uint32_t Yellow = 0xDEDC12;
constexpr uint32_t Blue = 0x1BBAE9;
constexpr uint32_t Magenta = 0xFF7DFF;
constexpr uint32_t Cyan = 0x8EDDF4;
constexpr uint32_t Grey = 0x8B949E;
constexpr uint32_t Orange = 0xFFB86C;

HighlightRule Word(uint32_t color, const std::wstring& alternatives, bool underline = false) {
    HighlightRule r;
    r.pattern = L"(?:^|[^A-Za-z_&-])(" + alternatives + L")(?:$|[^A-Za-z_-])";
    r.fg = color;
    r.underline = underline;
    return r;
}
HighlightRule Numbered(uint32_t color, const std::wstring& alternatives) {
    HighlightRule r;
    r.pattern = L"(?:^|[^A-Za-z0-9_&-])(" + alternatives + L")(?:$|[^A-Za-z0-9_-])";
    r.fg = color;
    return r;
}
HighlightRule Comment(uint32_t color, const std::wstring& marker) {
    HighlightRule r;
    r.pattern = L"(^[ \\t]*" + marker + L".*)";
    r.fg = color;
    return r;
}
HighlightRule Raw(uint32_t color, const std::wstring& pattern, bool underline = false) {
    HighlightRule r;
    r.pattern = pattern;
    r.fg = color;
    r.underline = underline;
    return r;
}
HighlightRule UrlRule() {
    return Raw(Blue, L"[^A-Za-z_&-](http(s)?://[A-Za-z0-9_.&?=%~#{}()@+-]+:?[A-Za-z0-9_./&?=%~#{}()@+-]+)", true);
}

std::vector<HighlightRule> Standard() {
    std::vector<HighlightRule> v;
    v.push_back(UrlRule());
    v.push_back(Word(Orange,
        LR"(unknown|disabled|disconnected|deprecated|refused|disconnect(ion)?|exited|no more [A-Za-z] available|unexpected|(command |binary |file )?not found|ooo?o?o?ps|out of (space|memory)|low (memory|disk)|not responding|warnings?|warning|warn|caution|attention|advertencia|avvertimento|achtung|exclamation|alerts?|aviso|varoitus|upozorenje|peringatan|uyari|varning|avertissement|\(ww\)|\(\?\?\)|could not|unable to|closed|terminated|stopped|cannot|caught signal [0-9]+|\[\-w[A-Za-z-]+\])"));
    v.push_back(Word(Red,
        LR"(errors?|errore|erreurs?|fehler|fehlers?|erro|false|no valid signature found|no|ko|down|inactive|administratively down|rejected|session closed|session disconnected|does not match|does not exist|(bad|wrong|incorrect|improper|invalid|unsupported)( file| memory)? (descriptor|alloc(ation)?|addr(ess)?|owner(ship)?|arg(ument)?|param(eter)?|setting|length|filename)|not properly|improperly|(operation |connection |authentication |access |permission )?(denied|disallowed|not allowed|refused|problem|failed|failure|not permitted)|no [A-Za-z]+( [A-Za-z]+)? found|invalid|unsupported|not supported|seg(mentation )?fault|corruption|corrupted|corrupt|overflow|underrun|not ok|unimplemented|unsuccessfull|not implemented|permerrors?|crash|crashed|core dump|fel|\(ee\)|\(ni\))"));
    v.push_back(Word(Cyan,
        LR"(last (failed )?login:|launching|checking|loading|creating|building|booting|starting|notice|informational|informationen|informazioni|informação|oplysninger|informations?|info|información|informasi|note|important|\(ii\)|\(\!\!\))"));
    v.push_back(Word(Green,
        LR"(accepted|allowed|enabled|connected|erfolgreich|exitoso|successo|sucedido|framgångsrik|successfully|successful|succeeded|success|true|yes|ok)"));
    v.push_back(Numbered(Magenta,
        LR"(localhost|([1-9]|[1-9][0-9]|1[0-9][0-9]|2[0-4][0-9]|25[0-4])\.([0-9]+\.){2}[0-9]+|null|none)"));
    return v;
}

std::vector<HighlightRule> Shell() {
    std::vector<HighlightRule> v;
    v.push_back(UrlRule());
    v.push_back(Comment(Grey, L"#"));
    v.push_back(Raw(Yellow, L"[^\\\\](\\$[?@$#*!0-9]|\\$\\(\\([^()]+\\)\\)|\\$[{][^{}]+[}]|\\$[A-Za-z_][A-Za-z_0-9]*)"));
    v.push_back(Raw(Magenta, L"[^\\\\](\\$\\([^()]+\\)|`[^ `][^`]+`)"));
    v.push_back(Raw(Grey, L"[^\\\\]((033|e|E)\\[(1;)?(0|30|31|32|33|34|35|36)m|/dev/null|\\|\\||&&)"));
    v.push_back(Raw(Green, L"(?:^|[ ;(])(for(each)?|while|done|if|then|else|elif|fi|case|esac|endif)(?:[ ;)]|$)"));
    v.push_back(Raw(Cyan, L"(?:^|[ ;])(builtin )?(setenv|export|unset|ulimit|builtin|shopt|unalias|alias|function|echo|printf)(?:[ ;]|$)"));
    return v;
}

std::vector<HighlightRule> Cisco() {
    std::vector<HighlightRule> v;
    v.push_back(UrlRule());
    v.push_back(Comment(Grey, L"\\!"));
    v.push_back(Raw(Grey, L"(^[ \\t]*\\![^$]*)"));
    v.push_back(Word(Red, LR"(disabled|unknown|fault|shutdown|disconnected|error|failed|denied|not permitted|disallowed|not allowed|refused|problem|failure|notconnect|no)"));
    v.push_back(Word(Green, LR"(enabled|connected|up|yes|ok)"));
    v.push_back(Raw(Cyan, L"(^[ \\t]*(description|(host)?name(if)?|version) .*)"));
    v.push_back(Numbered(Magenta, LR"(([0-9a-f]{2}(:|-)){5}[0-9a-f]{2}|localhost|([1-9]|[1-9][0-9]|1[0-9][0-9]|2[0-4][0-9]|25[0-4])\.([0-9]+\.){2}[0-9]+|vlan[0-9]+|([a-z]+thernet|gi)[0-9]+(/[0-9]+)*)"));
    v.push_back(Numbered(Cyan, LR"(policy-map|class|global|logging( event)?|(allocate-)?interface|failover|static|security-level|service(-policy)?|spanning-tree|switchport)"));
    v.push_back(Numbered(Cyan, LR"(\%link-[0-9]+-updown|(allowed )?(private-)?vlan(-range)?|route|access-(list|group)|port-forward|mtu|show|encapsulation|rate-limit|speed|duplex|autoneg|snmp-server|media-type|ip( address)?|monitor( session)?)"));
    return v;
}

std::vector<HighlightRule> Perl() {
    std::vector<HighlightRule> v;
    v.push_back(UrlRule());
    v.push_back(Comment(Grey, L"#"));
    v.push_back(Raw(Yellow, L"[^\\\\](\\$[?@$#*!0-9]|\\$\\(\\([^()]+\\)\\)|\\$[{][^{}]+[}]|\\$[A-Za-z_][A-Za-z_0-9]*)"));
    v.push_back(Word(Magenta, LR"(exit|unlink|die|use [a-z0-9]+(::[^ ;:]+)*|each|exists|keys|values|tie|tied|untie|binmode|close|closedir|eof|fileno|getc|printf|readdir|readline|readpipe|select|stat|tell|telldir|write)"));
    v.push_back(Word(Yellow, LR"(=>|switch|eq|ne|gt|lt|ge|le|cmp|not|and|or|xor|err|defined|undef|bless|ref|chdir|delete|find|rmdir|rename|mkdir|open|print|my|local|our|chomp|chop|chr|crypt|index|lcfirst|lc|length|ord|pack|reverse|rindex|sprintf|substr|ucfirst|uc|split|splice|unshift|shift|push|pop|join|grep|map|sort)"));
    v.push_back(Word(Cyan, LR"(sigtrap|subs|vars|warnings|utf8|byte|base|fields|import|alarm)"));
    v.push_back(Word(Green, LR"(elsif|unless|else|if|while|foreach|for|until|continue|do|begin|end|check|init|goto|return|last|next|redo)"));
    return v;
}

std::vector<HighlightRule> Sql() {
    std::vector<HighlightRule> v;
    v.push_back(Word(Red, LR"(error|warning|cancel|disable|drop|abort|after|asc|attach|before|begin|cascade|cluster|conflict|copy|cross|database|deferred|delimiters|desc|detach|each|end|explain|fail|for|full|ignore|immediate|initially|inner|instead|key|left|match|natural|of|offset|outer|pragma|raise|replace|restrict|right|row|statement|temp|temporary|trigger|vacuum|view|cancelled)"));
    v.push_back(Word(Green, LR"(enable|mysql|postgresql|postgre|oracle|server|database|db|ok|successful|success)"));
    v.push_back(Word(Cyan, LR"(lock|unlock|databases|dump|echo|exit|explain|header|help|indices|mode|mode insert|nullvalue|output|output stdout|prompt|quit|read|separator|show|schema|tables|timeout|width|default|notnull|not null|null|not|auto_increment)"));
    v.push_back(Word(Magenta, LR"(charset|engine|table|dumping|dropping|_rowid_|main|oid|rowid|sqlite_master|sqlite_temp_master)"));
    v.push_back(Word(Green, LR"(if exists|inner join|alter|all|and|as|between|by|case|collate|commit|constraint|create|deferrable|delete|distinct|else|except|foreign|from|glob|group|having|check|in|index|insert|intersect|into|is|isnull|join|like|limit|on|or|order|primary|references|rollback|select|set|then|transaction|union|unique|update|using|values|when|where)"));
    return v;
}
}

const std::vector<HighlightSyntaxChoice>& HighlightSyntaxChoices() {
    static const std::vector<HighlightSyntaxChoice> choices = {
        { L"", L"无（仅自定义规则）", L"None (custom rules only)" },
        { L"standard", L"标准关键字（OK / warn / error / info）+ Shell", L"Standard keywords (OK/warn/error/info) + shell" },
        { L"shell", L"Unix Shell 脚本", L"Unix shell script" },
        { L"cisco", L"Cisco 网络配置", L"Cisco network configuration" },
        { L"perl", L"Perl", L"Perl" },
        { L"sql", L"SQL", L"SQL" },
    };
    return choices;
}

std::vector<HighlightRule> HighlightSyntaxRules(const std::wstring& id) {
    if (id == L"standard") {
        auto rules = Standard();
        auto sh = Shell();
        rules.insert(rules.end(), sh.begin(), sh.end());
        return rules;
    }
    if (id == L"shell") return Shell();
    if (id == L"cisco") return Cisco();
    if (id == L"perl") return Perl();
    if (id == L"sql") return Sql();
    return {};
}
