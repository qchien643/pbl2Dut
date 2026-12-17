#ifdef NDEBUG
#undef NDEBUG
#endif

#include "repositories/FilmRepository.h"
#include "shared/errors/ApplicationError.h"
#include "repositories/Repository.h"
#include "shared/helpers/TextNormalization.h"

#include <algorithm>
#include <cassert>
#include <iostream>
#include <random>

std::vector<EntityId> search(const FilmRepository& repo, const std::string& query)
{
    LinkedList<const Film*> result;
    repo.searchTitle(query, result);
    std::vector<EntityId> ids;
    for (const Film* film : result) ids.push_back(film->id());
    return ids;
}

void testRequirementsAndUnicode()
{
    FilmRepository films;
    films.insert(Film(1, u8"Nguyễn Trãi", 100));
    films.insert(Film(2, u8"Người Nhện", 100));
    films.insert(Film(3, "nguxyz abc def", 100));
    for (const std::string query : {"nguyen trai", "trai nguyen", "nguy", "guy", "nguyn trai",
                                   u8"NGUYỄN TRÃI", u8"Nguye\u0302\u0303n Tra\u0303i"})
        assert(search(films, query) == std::vector<EntityId>{1});
    assert(text_normalization::normalize(u8"ĐẶNG-THỊ  ÁNH") == U"dang thi anh");
    assert(text_normalization::normalize(u8"Nguyễn") == text_normalization::normalize(u8"Nguye\u0302\u0303n"));
    assert(text_normalization::normalize(" -- ABC \t ") == U"abc");
    assert(text_normalization::normalize("---").empty());
    assert(search(films, "nhne").empty()); // No common trigram: deliberately outside scope.
    assert(search(films, "---").empty());
    assert(search(films, " ").size() == 3);
    assert(search(films, "nguyn trxx").empty());
    FilmRepository spelling;
    spelling.insert(Film(1, "nguyen", 90));
    spelling.insert(Film(2, "abcdef", 90));
    for (const std::string query : {"nguyn", "nguyenn", "nguyem"})
        assert(search(spelling, query) == std::vector<EntityId>{1});
    assert(search(spelling, "abcedf") == std::vector<EntityId>{2});
    assert(search(spelling, "ngxyn").empty());

    films.insert(Film(4, u8"東京映画", 90));
    assert(search(films, u8"東京映") == std::vector<EntityId>{4});
    for (const std::string invalid : {std::string("nh"), std::string("\xc0\xaf", 2),
                                     std::string("\xed\xa0\x80", 3), std::string("\xf4\x90\x80\x80", 4)})
    {
        LinkedList<const Film*> output;
        output.pushBack(films.findById(1));
        bool failed = false;
        try { films.searchTitle(invalid, output); }
        catch (const ApplicationError& error) { assert(error.code() == ErrorCode::SearchWordTooShort); failed = true; }
        catch (const std::invalid_argument&) { failed = true; }
        assert(failed && output.size() == 1 && *output.begin() == films.findById(1));
        failed = false;
        try { films.searchTitleSequential(invalid, output); }
        catch (const ApplicationError& error) { assert(error.code() == ErrorCode::SearchWordTooShort); failed = true; }
        catch (const std::invalid_argument&) { failed = true; }
        assert(failed && output.size() == 1 && *output.begin() == films.findById(1));
    }
    for (const std::string query : {"", " ", "---", "trai nguyen", "nguyn trai"})
    {
        LinkedList<const Film*> sequential;
        films.searchTitleSequential(query, sequential);
        std::vector<EntityId> ids;
        for (const Film* film : sequential) ids.push_back(film->id());
        assert(search(films, query) == ids);
    }
}

void testUtf8Boundaries()
{
    assert(text_normalization::normalize(u8"A ¢ € 🎬") == U"a ¢ € 🎬");
    assert(text_normalization::normalize(std::string("A\0B", 3)) == U"a b");
    assert(text_normalization::normalize(u8"A\u0301 / Đ") == U"a d");

    const std::string invalidSequences[] = {
        "\x80", "\xc2", "\xe2\x82", "\xf0\x9f\x8e", // Stray/truncated bytes.
        "\xe2\x28\xa1",                            // Invalid continuation.
        "\xc0\xaf", "\xe0\x80\x80", "\xf0\x80\x80\x80", // Overlong encodings.
        "\xed\xa0\x80", "\xf4\x90\x80\x80"       // Surrogate/outside Unicode.
    };
    for (const std::string& text : invalidSequences)
    {
        bool rejected = false;
        try
        {
            text_normalization::normalize(text);
        }
        catch (const std::invalid_argument&)
        {
            rejected = true;
        }
        assert(rejected);
    }
}

void testCrud()
{
    FilmRepository films;
    films.insert(Film(10, u8"Mắt Biếc", 90));
    films.insert(Film(20, u8"Mắt Biếc Khác", 90));
    const Film* address = films.findById(10);
    assert(address->normalizedTitle() == U"mat biec");
    assert(films.update(10, Film(10, u8"Mắt Bão", 90)));
    assert(films.findById(10) == address);
    assert(address->normalizedTitle() == U"mat bao");
    assert(search(films, "biec") == std::vector<EntityId>{20});
    assert(search(films, "bao") == std::vector<EntityId>{10});
    assert(films.update(10, Film(10, u8"MẮT BÃO", 120)));
    assert(address->normalizedTitle() == U"mat bao");
    assert(search(films, "bao") == std::vector<EntityId>{10});
    assert(films.erase(20) && search(films, "biec").empty());
    assert(search(films, "mat") == std::vector<EntityId>{10});
    FilmRepository staged;
    staged.insert(Film(1, u8"Nguyễn Trãi", 100));
    const Film* stagedAddress = staged.findById(1);
    films.replaceWith(staged);
    assert(search(films, "nguyen trai") == std::vector<EntityId>{1});
    assert(films.findById(1) == stagedAddress && search(films, "bao").empty());
    assert(search(staged, "bao") == std::vector<EntityId>{10});
    films.replaceWith(films);
    assert(search(films, "nguyen trai") == std::vector<EntityId>{1});
    FilmRepository empty;
    films.replaceWith(empty);
    assert(search(films, "nguyen").empty());

    // Posting pointers refer to stored nodes, not the temporary input Film.
    films.insert(Film(40, "Shared title", 90));
    films.insert(Film(2, "Shared title", 90));
    films.insert(Film(30, "Shared title", 90));
    assert(search(films, "shared") == (std::vector<EntityId>{2, 30, 40}));
    LinkedList<const Film*> borrowed;
    films.searchTitle("shared", borrowed);
    for (const Film* film : borrowed) assert(film == films.findById(film->id()));
    assert(films.erase(30));
    assert(search(films, "shared") == (std::vector<EntityId>{2, 40}));
    assert(films.update(40, Film(40, "Sharedd title", 90)));
    assert(search(films, "sharedd") == (std::vector<EntityId>{2, 40}));
}

void testDifferential()
{
    FilmRepository films;
    std::mt19937 random(643);
    const std::string titles[] = {u8"Nguyễn Trãi", u8"Người Nhện", u8"Mắt Biếc", "aaa aaaa",
                                  "abc def ghi", "abcdefghi", "xyz abcy abcdef", "Nguyen Nguyen"};
    for (int id = 1; id <= 120; ++id)
        films.insert(Film(id, titles[random() % 8] + " " + std::to_string(1000 + id), 90));
    const std::string queries[] = {"nguy", "nguyn trai", "trai nguyen", "nhen", "abcdef",
                                   "aaaa", "aaa ghi", "abc", "abcedf", "xyz", "1001", "notfound"};
    for (int step = 0; step < 80; ++step)
    {
        const int id = 1 + random() % 120;
        if (step % 3 == 0) films.erase(id);
        else if (films.findById(id)) films.update(id, Film(id, titles[random() % 8], 100));
        for (const auto& query : queries)
        {
            std::vector<EntityId> expected;
            LinkedList<const Film*> records;
            films.list(records);
            for (const Film* film : records)
                assert(film->normalizedTitle() == text_normalization::normalize(film->title()));
            LinkedList<const Film*> sequential;
            films.searchTitleSequential(query, sequential);
            for (const Film* film : sequential) expected.push_back(film->id());
            std::sort(expected.begin(), expected.end());
            assert(search(films, query) == expected);
        }
    }
}

void testExactTitleLookup()
{
    FilmRepository films;
    const std::string titles[] = {"Avatar", "Avatar 2", "avatar", "Up", "U2 3D", "---",
                                   u8"Nguyễn Trãi", "Nguyen Trai", u8"Nguye\u0302\u0303n Tra\u0303i"};
    EntityId id = 0;
    for (const auto& title : titles) assert(films.insert(Film(++id, title, 90)));
    for (const auto& title : titles) assert(films.titleExistsExact(title));
    assert(!films.titleExistsExact("Avatar", 1));
    assert(!films.titleExistsExact("AVATAR"));
    assert(!films.titleExistsExact("Avatr"));
    assert(!films.titleExistsExact("Nguyen  Trai"));
    assert(films.insert(Film(++id, "Avatar", 90)));
    assert(films.titleExistsExact("Avatar", 1)); // Another ID with the same title.
    assert(films.erase(id));
    assert(films.update(1, Film(1, "Renamed", 90)));
    assert(!films.titleExistsExact("Avatar")); // Bits remain; postings still contain Avatar 2.
    assert(films.titleExistsExact("Renamed"));
    assert(films.erase(1) && !films.titleExistsExact("Renamed")); // Missing posting after erase.
    assert(films.insert(Film(1, "Avatar", 90)) && films.titleExistsExact("Avatar"));
    assert(films.erase(4) && !films.titleExistsExact("Up")); // No trigram: scan fallback.

    TrigramIndex<Film> index;
    const Film avatar(1, "Avatar", 90), avani(2, "Avani", 90), katana(3, "Katana", 90);
    for (const Film* film : {&avatar, &avani, &katana})
        index.write(*film, film->normalizedTitle(), [film] { return film; });
    const auto* smallest = index.smallestPosting({"ava", "vat", "ata", "tar"});
    assert(smallest && smallest->size() == 1 && smallest->front() == &avatar);
    assert(!index.smallestPosting({"ava", "zzz"}) && !index.smallestPosting({}));
}

void testBloomFalsePositiveAndDifferential()
{
    FilmRepository films;
    BloomFilter shadow(1000, .01);
    for (EntityId id = 1; id <= 1000; ++id)
    {
        const std::string title = "Present film " + std::to_string(id);
        assert(films.insert(Film(id, title, 90)));
        shadow.add(title);
    }
    bool falsePositive = false;
    for (unsigned i = 0; i < 100000 && !falsePositive; ++i)
    {
        const std::string title = "Absent film " + std::to_string(i);
        if (shadow.mightContain(title))
        {
            falsePositive = true;
            assert(!films.titleExistsExact(title));
        }
    }
    assert(falsePositive);
    const std::string titles[] = {"Up", "54", "---", "Avatar", "Avatar 2", "avatar",
                                  "Nguyen Trai", u8"Nguyễn Trãi", "Another title"};
    std::mt19937 random(643);
    for (unsigned step = 0; step < 100; ++step)
    {
        const EntityId id = 1 + random() % 1000;
        if (step % 3 == 0) films.erase(id);
        else films.update(id, Film(id, titles[random() % 9], 90));
        for (const auto& title : titles)
            for (EntityId excluded : {EntityId{0}, id})
            {
                bool expected = false;
                LinkedList<const Film*> records;
                films.list(records);
                for (const Film* film : records)
                    if (film->id() != excluded && film->title() == title) expected = true;
                assert(films.titleExistsExact(title, excluded) == expected);
            }
    }
    LinkedList<const Film*> records;
    films.list(records);
    for (const Film* film : records) assert(films.titleExistsExact(film->title()));
}

int main()
{
    FilmRepository shortNames;
    shortNames.insert(Film(1, "bat", 90));
    assert(search(shortNames, "cat").empty());
    LinkedList<const Film*> scanned;
    shortNames.searchTitleSequential("cat", scanned);
    assert(scanned.empty());
    testRequirementsAndUnicode();
    testUtf8Boundaries();
    testCrud();
    testDifferential();
    testExactTitleLookup();
    testBloomFalsePositiveAndDifferential();
    std::cout << "Film search checks passed\n";
}
