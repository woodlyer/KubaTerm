#include "markdown.h"
#include "md4c-html.h"

static std::string HtmlEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 16);
    for (char c : s) {
        switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            default: out.push_back(c); break;
        }
    }
    return out;
}

static void AppendHtmlChunk(const MD_CHAR* text, MD_SIZE size, void* userdata) {
    auto* out = reinterpret_cast<std::string*>(userdata);
    out->append(text, size);
}

static std::string SanitizeHtml(const std::string& html) {
    std::string out;
    out.reserve(html.size());
    bool insideDangerous = false;
    std::string dangerousName;
    size_t i = 0;
    while (i < html.size()) {
        if (!insideDangerous && html[i] == '<') {
            size_t end = html.find('>', i + 1);
            if (end == std::string::npos) { out.append(html, i, std::string::npos); break; }
            std::string raw = html.substr(i, end - i + 1);
            std::string inner = html.substr(i + 1, end - i - 1);
            size_t p = 0;
            while (p < inner.size() && (inner[p] == ' ' || inner[p] == '\t' || inner[p] == '\r' || inner[p] == '\n')) ++p;
            bool closing = false;
            if (p < inner.size() && inner[p] == '/') { closing = true; ++p; }
            size_t ns = p;
            while (p < inner.size() && ((inner[p] >= 'A' && inner[p] <= 'Z') || (inner[p] >= 'a' && inner[p] <= 'z') || (inner[p] >= '0' && inner[p] <= '9'))) ++p;
            std::string tag = inner.substr(ns, p - ns);
            for (char& c : tag) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
            static const char* blocked[] = {"iframe", "object", "embed", "applet", "base", "link", "meta", "form"};
            bool blockedTag = false;
            for (const char* b : blocked) if (tag == b) { blockedTag = true; break; }
            if (blockedTag) {
                if (!closing && (tag == "iframe" || tag == "object" || tag == "embed" || tag == "applet")) {
                    insideDangerous = true;
                    dangerousName = tag;
                }
                i = end + 1;
                continue;
            }
            // Strip inline event handler attributes even though WebView2 scripts are disabled.
            if (!closing && !tag.empty()) {
                std::string cleaned = "<";
                if (closing) cleaned += "/";
                cleaned += inner;
                // simple attribute event strip: remove on...="..." / on...='...' / on...=bare
                size_t pos = 0;
                std::string safeInner = inner;
                std::string resultInner;
                while (pos < safeInner.size()) {
                    size_t next = pos;
                    while (next < safeInner.size() && safeInner[next] != '>' ) {
                        size_t attrStart = next;
                        while (next < safeInner.size() && (safeInner[next] == ' ' || safeInner[next] == '\t')) ++next;
                        if (next >= safeInner.size()) { resultInner.append(safeInner, attrStart, next - attrStart); break; }
                        size_t nameStart = next;
                        while (next < safeInner.size() && safeInner[next] != '=' && safeInner[next] != ' ' && safeInner[next] != '\t') ++next;
                        std::string aname = safeInner.substr(nameStart, next - nameStart);
                        std::string al = aname;
                        for (char& c : al) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
                        bool isOn = al.size() > 2 && al[0] == 'o' && al[1] == 'n';
                        if (next < safeInner.size() && safeInner[next] == '=') {
                            size_t valStart = next;
                            while (next < safeInner.size() && safeInner[next] == '=') ++next;
                            if (next < safeInner.size() && (safeInner[next] == '"' || safeInner[next] == '\'')) {
                                char q = safeInner[next++];
                                while (next < safeInner.size() && safeInner[next] != q) ++next;
                                if (next < safeInner.size()) ++next;
                            } else {
                                while (next < safeInner.size() && safeInner[next] != ' ' && safeInner[next] != '\t') ++next;
                            }
                            if (!isOn) resultInner.append(safeInner, attrStart, next - attrStart);
                        } else {
                            if (!isOn) resultInner.append(safeInner, attrStart, next - attrStart);
                        }
                        if (next == pos) ++next;
                        pos = next;
                    }
                    break;
                }
                out += "<" + resultInner + ">";
            } else {
                out += raw;
            }
            i = end + 1;
            continue;
        }
        if (insideDangerous) {
            if (html[i] == '<') {
                size_t end = html.find('>', i + 1);
                if (end == std::string::npos) break;
                std::string inner = html.substr(i + 1, end - i - 1);
                size_t p = 0;
                while (p < inner.size() && (inner[p] == ' ' || inner[p] == '\t' || inner[p] == '\r' || inner[p] == '\n')) ++p;
                if (p < inner.size() && inner[p] == '/') ++p;
                size_t ns = p;
                while (p < inner.size() && ((inner[p] >= 'A' && inner[p] <= 'Z') || (inner[p] >= 'a' && inner[p] <= 'z'))) ++p;
                std::string tag = inner.substr(ns, p - ns);
                for (char& c : tag) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
                if (tag == dangerousName) { insideDangerous = false; dangerousName.clear(); }
                i = end + 1;
                continue;
            }
            ++i;
            continue;
        }
        out.push_back(html[i]);
        ++i;
    }
    return out;
}

std::string RenderMarkdownHtmlUtf8(const std::string& markdownUtf8, const std::string& titleUtf8) {
    std::string body;
    body.reserve(markdownUtf8.size() * 2 + 1024);
    unsigned parserFlags = MD_FLAG_TABLES | MD_FLAG_STRIKETHROUGH | MD_FLAG_TASKLISTS |
                           MD_FLAG_PERMISSIVEURLAUTOLINKS | MD_FLAG_PERMISSIVEEMAILAUTOLINKS;
    md_html(markdownUtf8.data(), (MD_SIZE)markdownUtf8.size(), AppendHtmlChunk, &body, parserFlags, 0);
    body = SanitizeHtml(body);

    std::string html;
    html.reserve(body.size() + 4096);
    html += "<!DOCTYPE html>\n<html><head><meta charset=\"utf-8\">\n";
    html += "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n";
    html += "<title>" + HtmlEscape(titleUtf8) + "</title>\n";
    html += R"CSS(<style>
:root { color-scheme: dark; }
html, body { margin: 0; padding: 0; background: #1e1e1e; color: #d4d4d4; }
body {
  font-family: "Segoe UI", "Microsoft YaHei UI", system-ui, -apple-system, sans-serif;
  font-size: 14px; line-height: 1.62; padding: 16px 20px 40px 20px;
  word-wrap: break-word; overflow-wrap: anywhere;
}
h1,h2,h3,h4,h5,h6 { color: #f0f0f0; line-height: 1.3; margin: 1.25em 0 0.55em; font-weight: 600; }
h1 { font-size: 1.85em; border-bottom: 1px solid #3c3c3c; padding-bottom: 0.25em; }
h2 { font-size: 1.5em; border-bottom: 1px solid #333; padding-bottom: 0.2em; }
h3 { font-size: 1.25em; } h4 { font-size: 1.1em; } h5 { font-size: 1em; } h6 { font-size: 0.92em; color: #b0b0b0; }
p { margin: 0.65em 0; }
a { color: #6cb6ff; text-decoration: none; }
a:hover { text-decoration: underline; }
strong { color: #f2f2f2; }
em { color: #d8d8d8; }
del { color: #8a8a8a; }
ul, ol { padding-left: 1.7em; margin: 0.55em 0; }
li { margin: 0.22em 0; }
li.task-list-item { list-style: none; margin-left: -1.3em; }
input[type="checkbox"] { accent-color: #4ea1ff; margin-right: 0.45em; vertical-align: -1px; }
blockquote { margin: 0.8em 0; padding: 0.15em 0.9em; border-left: 3px solid #4ea1ff; background: #252526; color: #b9c0c8; }
code { font-family: Consolas, "Cascadia Mono", "Courier New", monospace; font-size: 0.93em; }
:not(pre) > code { background: #2d2d30; color: #ce9178; padding: 1px 5px; border-radius: 4px; }
pre { background: #252526; border: 1px solid #333; border-radius: 6px; padding: 11px 13px; overflow-x: auto; line-height: 1.45; margin: 0.8em 0; }
pre code { background: transparent; color: #d4d4d4; padding: 0; white-space: pre; }
table { border-collapse: collapse; margin: 0.8em 0; display: block; overflow-x: auto; max-width: 100%; }
th, td { border: 1px solid #3f3f46; padding: 5px 11px; text-align: left; }
th { background: #2d2d30; color: #f0f0f0; font-weight: 600; }
tr:nth-child(even) td { background: #232326; }
hr { border: 0; border-top: 1px solid #3c3c3c; margin: 1.2em 0; }
img { max-width: 100%; height: auto; border-radius: 4px; }
sup, sub { font-size: 0.75em; }
::selection { background: #264f78; }
::-webkit-scrollbar { width: 11px; height: 11px; }
::-webkit-scrollbar-track { background: #1e1e1e; }
::-webkit-scrollbar-thumb { background: #424245; border-radius: 5px; border: 2px solid #1e1e1e; }
::-webkit-scrollbar-thumb:hover { background: #55555a; }
</style>)CSS";
    html += "\n</head><body>\n";
    html += body;
    html += "\n</body></html>\n";
    return html;
}
