#pragma once
#include "common.h"
#include "config.h"

struct HighlightSyntaxChoice {
    std::wstring id;
    std::wstring nameZh;
    std::wstring nameEn;
};

const std::vector<HighlightSyntaxChoice>& HighlightSyntaxChoices();
std::vector<HighlightRule> HighlightSyntaxRules(const std::wstring& id);
