#include "shared/helpers/TextNormalization.h"

#include <cstdint>
#include <stdexcept>
#include <string_view>

namespace {
std::u32string decodeUtf8(const std::string& text)
{
    std::u32string result;
    for (std::size_t index = 0; index < text.size();)
    {
        const unsigned char firstByte = text[index++];
        std::uint32_t codePoint;
        int continuationCount;
        if (firstByte < 0x80)
        {
            codePoint = firstByte;
            continuationCount = 0;
        }
        else if (firstByte >= 0xc2 && firstByte <= 0xdf)
        {
            codePoint = firstByte & 0x1f;
            continuationCount = 1;
        }
        else if (firstByte >= 0xe0 && firstByte <= 0xef)
        {
            codePoint = firstByte & 0x0f;
            continuationCount = 2;
        }
        else if (firstByte >= 0xf0 && firstByte <= 0xf4)
        {
            codePoint = firstByte & 7;
            continuationCount = 3;
        }
        else
        {
            throw std::invalid_argument("Text normalization requires valid UTF-8");
        }

        for (int byteIndex = 0; byteIndex < continuationCount; ++byteIndex)
        {
            if (index == text.size() || (static_cast<unsigned char>(text[index]) & 0xc0) != 0x80)
            {
                throw std::invalid_argument("Text normalization requires valid UTF-8");
            }
            codePoint = (codePoint << 6) | (static_cast<unsigned char>(text[index++]) & 0x3f);
        }

        // Reject overlong encodings, UTF-16 surrogates and values outside Unicode.
        if ((continuationCount == 1 && codePoint < 0x80)
            || (continuationCount == 2 && codePoint < 0x800)
            || (continuationCount == 3 && codePoint < 0x10000) || codePoint > 0x10ffff
            || (codePoint >= 0xd800 && codePoint <= 0xdfff))
        {
            throw std::invalid_argument("Text normalization requires valid UTF-8");
        }
        result.push_back(static_cast<char32_t>(codePoint));
    }
    return result;
}

char32_t fold(char32_t value)
{
    if (value < 0x80)
    {
        if (value >= U'A' && value <= U'Z')
        {
            return value + (U'a' - U'A');
        }
        return value;
    }
    static constexpr std::u32string_view groups[] = {
        U"aAàáảãạâầấẩẫậăằắẳẵặÀÁẢÃẠÂẦẤẨẪẬĂẰẮẲẴẶ",
        U"eEèéẻẽẹêềếểễệÈÉẺẼẸÊỀẾỂỄỆ", U"iIìíỉĩịÌÍỈĨỊ",
        U"oOòóỏõọôồốổỗộơờớởỡợÒÓỎÕỌÔỒỐỔỖỘƠỜỚỞỠỢ",
        U"uUùúủũụưừứửữựÙÚỦŨỤƯỪỨỬỮỰ", U"yYỳýỷỹỵỲÝỶỸỴ", U"dDđĐ"
    };
    for (const auto& group : groups)
    {
        if (group.find(value) != std::u32string::npos)
        {
            return group[0];
        }
    }
    // ponytail: Vietnamese/ASCII folding only; use a Unicode library for other languages.
    return value;
}

bool isVietnameseMark(char32_t value)
{
    return value == 0x300 || value == 0x301 || value == 0x303 || value == 0x309
        || value == 0x323 || value == 0x302 || value == 0x306 || value == 0x31b;
}

bool isSeparator(char32_t value)
{
    return value <= 0x20 || value == 0x7f || value == 0xa0 || value == 0x3000
        || (value >= 0x2000 && value <= 0x206f)
        || (value < 0x80 && !((value >= U'a' && value <= U'z')
            || (value >= U'0' && value <= U'9')));
}

}

std::u32string text_normalization::normalize(const std::string& text)
{
    std::u32string result;
    for (char32_t value : decodeUtf8(text))
    {
        if (isVietnameseMark(value) && !result.empty()
            && std::u32string_view(U"aeiouy").find(result.back()) != std::u32string_view::npos)
        {
            continue;
        }
        value = fold(value);
        if (isSeparator(value))
        {
            if (!result.empty() && result.back() != U' ')
            {
                result.push_back(U' ');
            }
        }
        else
        {
            result.push_back(value);
        }
    }
    if (!result.empty() && result.back() == U' ')
    {
        result.pop_back();
    }
    return result;
}
