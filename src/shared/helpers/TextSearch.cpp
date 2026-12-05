#include "shared/helpers/TextSearch.h"
#include "shared/errors/ApplicationError.h"

#include <algorithm>
#include <stdexcept>
#include <string_view>

namespace {
std::string encode(std::u32string_view text)
{
    std::string result;
    for (char32_t value : text)
    {
        if (value < 0x80)
        {
            result.push_back(static_cast<char>(value));
        }
        else if (value < 0x800)
        {
            result.push_back(static_cast<char>(0xc0 | (value >> 6)));
            result.push_back(static_cast<char>(0x80 | (value & 0x3f)));
        }
        else if (value < 0x10000)
        {
            result.push_back(static_cast<char>(0xe0 | (value >> 12)));
            result.push_back(static_cast<char>(0x80 | ((value >> 6) & 0x3f)));
            result.push_back(static_cast<char>(0x80 | (value & 0x3f)));
        }
        else
        {
            result.push_back(static_cast<char>(0xf0 | (value >> 18)));
            result.push_back(static_cast<char>(0x80 | ((value >> 12) & 0x3f)));
            result.push_back(static_cast<char>(0x80 | ((value >> 6) & 0x3f)));
            result.push_back(static_cast<char>(0x80 | (value & 0x3f)));
        }
    }
    return result;
}

bool withinOneEdit(std::u32string_view query, std::u32string_view word)
{
    const std::size_t shorterLength = std::min(query.size(), word.size());
    if (std::max(query.size(), word.size()) - shorterLength > 1)
    {
        return false;
    }

    std::size_t firstDifference = 0;
    while (firstDifference < shorterLength && query[firstDifference] == word[firstDifference])
    {
        ++firstDifference;
    }
    if (firstDifference == shorterLength)
    {
        return true;
    }

    if (query.size() == word.size())
    {
        // Equal lengths: either replace one character or swap adjacent characters.
        if (query.substr(firstDifference + 1) == word.substr(firstDifference + 1))
        {
            return true;
        }
        // An adjacent transposition must leave the rest of the word unchanged.
        return firstDifference + 1 < shorterLength
            && query[firstDifference] == word[firstDifference + 1]
            && query[firstDifference + 1] == word[firstDifference]
            && query.substr(firstDifference + 2) == word.substr(firstDifference + 2);
    }
    if (query.size() > word.size())
    {
        return query.substr(firstDifference + 1) == word.substr(firstDifference);
    }
    return query.substr(firstDifference) == word.substr(firstDifference + 1);
}

bool wordMatches(std::u32string_view query, std::u32string_view word)
{
    if (word.find(query) != std::u32string_view::npos)
    {
        return true;
    }
    if (!withinOneEdit(query, word))
    {
        return false;
    }
    // Typo matching requires a shared trigram, just like candidate selection.
    for (std::size_t i = 0; i + 2 < query.size(); ++i)
    {
        if (word.find(query.substr(i, 3)) != std::u32string_view::npos)
        {
            return true;
        }
    }
    return false;
}

}

std::vector<std::u32string> text_search::queryWords(const std::u32string& normalized)
{
    std::vector<std::u32string> result;
    for (std::size_t start = 0; start < normalized.size();)
    {
        const std::size_t end = normalized.find(U' ', start);
        const std::size_t wordLength = end == normalized.npos ? end : end - start;
        result.push_back(normalized.substr(start, wordLength));
        start = end == normalized.npos ? normalized.size() : end + 1;
    }
    for (const auto& word : result)
    {
        if (word.size() < 3)
        {
            throw ApplicationError(ErrorCode::SearchWordTooShort, "Enter at least 3 characters per search word");
        }
    }
    std::sort(result.begin(), result.end());
    result.erase(std::unique(result.begin(), result.end()), result.end());
    return result;
}

std::vector<std::string> text_search::makeTrigrams(const std::u32string& normalized)
{
    std::vector<std::string> result;
    const std::u32string_view text(normalized);
    for (std::size_t i = 0; i + 2 < text.size(); ++i)
    {
        if (text[i] != U' ' && text[i + 1] != U' ' && text[i + 2] != U' ')
        {
            result.push_back(encode(text.substr(i, 3)));
        }
    }
    std::sort(result.begin(), result.end());
    result.erase(std::unique(result.begin(), result.end()), result.end());
    return result;
}

bool text_search::matches(const std::u32string& normalizedText, const std::vector<std::u32string>& query)
{
    const std::u32string_view text(normalizedText);
    for (std::u32string_view queryWord : query)
    {
        bool found = false;
        for (std::size_t start = 0; start < text.size();)
        {
            const std::size_t end = text.find(U' ', start);
            const std::size_t wordLength = end == text.npos ? end : end - start;
            const std::u32string_view word = text.substr(start, wordLength);
            start = end == text.npos ? text.size() : end + 1;
            if (wordMatches(queryWord, word))
            {
                found = true;
                break;
            }
        }
        if (!found)
        {
            return false;
        }
    }
    return !query.empty();
}
