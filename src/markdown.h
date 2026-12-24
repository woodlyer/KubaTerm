#pragma once
#include <string>

// Render Markdown text (UTF-8 or UTF-16) to a complete standalone HTML document.
std::string RenderMarkdownHtmlUtf8(const std::string& markdownUtf8, const std::string& titleUtf8);
