#include "SpellBackend.h"

#include <algorithm>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

#if defined(_WIN32)
// The checker is looked for at run time, so the header's Windows 8 guard
// needn't hold the build back: on Windows 7 it simply isn't found.
#ifndef MIN_SPELLING_NTDDI
#define MIN_SPELLING_NTDDI 0
#endif
#include <windows.h>
#include <objbase.h>
#include <spellcheck.h>
#elif !defined(__APPLE__)
#include <dirent.h>
#include <dlfcn.h>
#include <sys/stat.h>
#include <sys/types.h>
#endif

namespace
{

// en_US, en-US and en_US.UTF-8 alike.
[[maybe_unused]] std::string normalTag(std::string tag)
{
    size_t cut = tag.find_first_of(".@");
    if (cut != std::string::npos) tag.erase(cut);
    for (char& c : tag)
    {
        if (c == '-') c = '_';
        else if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    }
    return tag;
}

// The first of the wanted languages that one of the available ones is,
// exactly or (for a bare "en") by its language; empty when none.
[[maybe_unused]] std::string pickLanguage(const std::vector<std::string>& wanted, const std::vector<std::string>& available)
{
    for (const std::string& want : wanted)
    {
        const std::string w = normalTag(want);
        if (w.empty()) continue;
        for (const std::string& have : available)
            if (normalTag(have) == w) return have;
        if (w.find('_') != std::string::npos) continue;
        for (const std::string& have : available)
            if (normalTag(have).rfind(w + "_", 0) == 0) return have;
    }
    return std::string();
}

[[maybe_unused]] void sortUnique(std::vector<std::string>& list)
{
    std::sort(list.begin(), list.end());
    list.erase(std::unique(list.begin(), list.end()), list.end());
}

#if defined(_WIN32)

std::wstring wide(const std::string& utf8)
{
    if (utf8.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(), nullptr, 0);
    std::wstring out((size_t)std::max(n, 0), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(), &out[0], n);
    return out;
}

std::string narrow(const wchar_t* text)
{
    if (text == nullptr || *text == 0) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return std::string();
    std::string out((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, -1, &out[0], n, nullptr, nullptr);
    out.resize((size_t)n - 1);
    return out;
}

ISpellCheckerFactory* factory()
{
    ISpellCheckerFactory* f = nullptr;
    if (FAILED(CoCreateInstance(__uuidof(SpellCheckerFactory), nullptr, CLSCTX_INPROC_SERVER,
                                __uuidof(ISpellCheckerFactory), reinterpret_cast<void**>(&f))))
        return nullptr;
    return f;
}

std::vector<std::string> strings(IEnumString* list, size_t most)
{
    std::vector<std::string> out;
    if (list == nullptr) return out;
    LPOLESTR s = nullptr;
    ULONG got = 0;
    while (out.size() < most && list->Next(1, &s, &got) == S_OK && got == 1)
    {
        out.push_back(narrow(s));
        CoTaskMemFree(s);
        s = nullptr;
    }
    list->Release();
    return out;
}

class WindowsSpeller : public SpellBackend
{
public:
    WindowsSpeller(ISpellChecker* checker, std::string language) : checker_(checker), language_(std::move(language)) {}
    ~WindowsSpeller() override { checker_->Release(); }

    bool known(const std::string& word) override
    {
        std::wstring w = wide(word);
        IEnumSpellingError* errors = nullptr;
        if (FAILED(checker_->Check(w.c_str(), &errors)) || errors == nullptr) return true;
        ISpellingError* error = nullptr;
        bool ok = errors->Next(&error) != S_OK;
        if (error != nullptr) error->Release();
        errors->Release();
        return ok;
    }

    std::vector<std::string> suggest(const std::string& word, size_t most) override
    {
        std::wstring w = wide(word);
        IEnumString* list = nullptr;
        if (FAILED(checker_->Suggest(w.c_str(), &list))) return {};
        return strings(list, most);
    }

    std::string language() const override { return language_; }
    std::string source() const override { return "Windows"; }

private:
    ISpellChecker* checker_;
    std::string language_;
};

#elif !defined(__APPLE__)

void* openLibrary(std::initializer_list<const char*> names)
{
    for (const char* name : names)
        if (void* lib = dlopen(name, RTLD_NOW | RTLD_LOCAL)) return lib;
    return nullptr;
}

template <typename F>
bool bind(void* lib, const char* name, F& fn)
{
    fn = reinterpret_cast<F>(dlsym(lib, name));
    return fn != nullptr;
}

// Enchant 2's C interface, declared here so the build needs no headers.
struct EnchantBroker;
struct EnchantDict;
using DescribeFn = void (*)(const char* tag, const char* provider, const char* desc, const char* file, void* data);

struct Enchant
{
    void* lib = nullptr;
    EnchantBroker* (*brokerInit)() = nullptr;
    void (*brokerFree)(EnchantBroker*) = nullptr;
    EnchantDict* (*requestDict)(EnchantBroker*, const char*) = nullptr;
    void (*freeDict)(EnchantBroker*, EnchantDict*) = nullptr;
    void (*listDicts)(EnchantBroker*, DescribeFn, void*) = nullptr;
    int (*check)(EnchantDict*, const char*, ssize_t) = nullptr;
    char** (*suggest)(EnchantDict*, const char*, ssize_t, size_t*) = nullptr;
    void (*freeList)(EnchantDict*, char**) = nullptr;

    // Loaded once and kept: Enchant's providers don't all unload cleanly.
    static Enchant* get()
    {
        static Enchant* loaded = []() -> Enchant* {
            auto* e = new Enchant;
            e->lib = openLibrary({"libenchant-2.so.2", "libenchant-2.so"});
            if (e->lib == nullptr || !bind(e->lib, "enchant_broker_init", e->brokerInit) ||
                !bind(e->lib, "enchant_broker_free", e->brokerFree) ||
                !bind(e->lib, "enchant_broker_request_dict", e->requestDict) ||
                !bind(e->lib, "enchant_broker_free_dict", e->freeDict) ||
                !bind(e->lib, "enchant_broker_list_dicts", e->listDicts) ||
                !bind(e->lib, "enchant_dict_check", e->check) || !bind(e->lib, "enchant_dict_suggest", e->suggest) ||
                !bind(e->lib, "enchant_dict_free_string_list", e->freeList))
                return nullptr;
            return e;
        }();
        return loaded;
    }

    std::vector<std::string> languages(EnchantBroker* broker) const
    {
        std::vector<std::string> out;
        listDicts(
            broker,
            [](const char* tag, const char*, const char*, const char*, void* data) {
                if (tag != nullptr) static_cast<std::vector<std::string>*>(data)->push_back(tag);
            },
            &out);
        sortUnique(out);
        return out;
    }
};

class EnchantSpeller : public SpellBackend
{
public:
    EnchantSpeller(Enchant* e, EnchantBroker* broker, EnchantDict* dict, std::string language)
        : e_(e), broker_(broker), dict_(dict), language_(std::move(language))
    {
    }
    ~EnchantSpeller() override
    {
        e_->freeDict(broker_, dict_);
        e_->brokerFree(broker_);
    }

    bool known(const std::string& word) override { return e_->check(dict_, word.c_str(), (ssize_t)word.size()) <= 0; }

    std::vector<std::string> suggest(const std::string& word, size_t most) override
    {
        size_t n = 0;
        char** list = e_->suggest(dict_, word.c_str(), (ssize_t)word.size(), &n);
        std::vector<std::string> out;
        for (size_t i = 0; list != nullptr && i < n && out.size() < most; ++i)
            if (list[i] != nullptr) out.push_back(list[i]);
        if (list != nullptr) e_->freeList(dict_, list);
        return out;
    }

    std::string language() const override { return language_; }
    std::string source() const override { return "Enchant"; }

private:
    Enchant* e_;
    EnchantBroker* broker_;
    EnchantDict* dict_;
    std::string language_;
};

// Hunspell's C interface, declared here too.
struct Hunhandle;

struct Hunspell
{
    void* lib = nullptr;
    Hunhandle* (*create)(const char*, const char*) = nullptr;
    void (*destroy)(Hunhandle*) = nullptr;
    int (*spell)(Hunhandle*, const char*) = nullptr;
    int (*suggest)(Hunhandle*, char***, const char*) = nullptr;
    void (*freeList)(Hunhandle*, char***, int) = nullptr;
    char* (*encoding)(Hunhandle*) = nullptr;

    static Hunspell* get()
    {
        static Hunspell* loaded = []() -> Hunspell* {
            auto* h = new Hunspell;
            h->lib = openLibrary({"libhunspell-1.7.so.0", "libhunspell-1.7.so", "libhunspell.so"});
            if (h->lib == nullptr || !bind(h->lib, "Hunspell_create", h->create) ||
                !bind(h->lib, "Hunspell_destroy", h->destroy) || !bind(h->lib, "Hunspell_spell", h->spell) ||
                !bind(h->lib, "Hunspell_suggest", h->suggest) || !bind(h->lib, "Hunspell_free_list", h->freeList) ||
                !bind(h->lib, "Hunspell_get_dic_encoding", h->encoding))
                return nullptr;
            return h;
        }();
        return loaded;
    }
};

// Where the .dic and .aff files are: $DICPATH, then the usual folders.
std::vector<std::string> dictionaryFolders()
{
    std::vector<std::string> out;
    if (const char* env = std::getenv("DICPATH"))
    {
        std::string all = env;
        size_t i = 0;
        while (i <= all.size())
        {
            size_t end = all.find(':', i);
            if (end == std::string::npos) end = all.size();
            if (end > i) out.push_back(all.substr(i, end - i));
            i = end + 1;
        }
    }
    if (const char* home = std::getenv("HOME")) out.push_back(std::string(home) + "/.local/share/hunspell");
    for (const char* dir : {"/usr/share/hunspell", "/usr/local/share/hunspell", "/usr/share/myspell",
                            "/usr/share/myspell/dicts", "/usr/local/share/myspell"})
        out.push_back(dir);
    return out;
}

bool isFile(const std::string& path)
{
    struct stat st{};
    return stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

// Each language's dictionary, the first found, as its path less ".dic".
std::vector<std::pair<std::string, std::string>> hunspellDictionaries()
{
    std::vector<std::pair<std::string, std::string>> out;
    for (const std::string& dir : dictionaryFolders())
    {
        DIR* d = opendir(dir.c_str());
        if (d == nullptr) continue;
        while (dirent* entry = readdir(d))
        {
            std::string name = entry->d_name;
            if (name.size() <= 4 || name.compare(name.size() - 4, 4, ".dic") != 0) continue;
            std::string tag = name.substr(0, name.size() - 4);
            // hyph_en_US.dic and th_en_US_v2.dic are other things.
            if (tag.rfind("hyph_", 0) == 0 || tag.rfind("th_", 0) == 0) continue;
            std::string base = dir + "/" + tag;
            if (!isFile(base + ".aff")) continue;
            bool seen = false;
            for (const auto& have : out) seen = seen || have.first == tag;
            if (!seen) out.emplace_back(tag, base);
        }
        closedir(d);
    }
    std::sort(out.begin(), out.end());
    return out;
}

bool isAscii(const std::string& s)
{
    for (unsigned char c : s)
        if (c >= 0x80) return false;
    return true;
}

class HunspellSpeller : public SpellBackend
{
public:
    HunspellSpeller(Hunspell* h, Hunhandle* handle, std::string language) : h_(h), handle_(handle), language_(std::move(language))
    {
        const char* enc = h_->encoding(handle_);
        std::string e = enc != nullptr ? normalTag(enc) : std::string();
        utf8_ = e == "utf_8" || e == "utf8";
    }
    ~HunspellSpeller() override { h_->destroy(handle_); }

    bool known(const std::string& word) override
    {
        // An old 8-bit dictionary only gets the words it can read.
        if (!utf8_ && !isAscii(word)) return true;
        return h_->spell(handle_, word.c_str()) != 0;
    }

    std::vector<std::string> suggest(const std::string& word, size_t most) override
    {
        if (!utf8_ && !isAscii(word)) return {};
        char** list = nullptr;
        int n = h_->suggest(handle_, &list, word.c_str());
        std::vector<std::string> out;
        for (int i = 0; list != nullptr && i < n && out.size() < most; ++i)
            if (list[i] != nullptr && (utf8_ || isAscii(list[i]))) out.push_back(list[i]);
        if (list != nullptr) h_->freeList(handle_, &list, n);
        return out;
    }

    std::string language() const override { return language_; }
    std::string source() const override { return "Hunspell"; }

private:
    Hunspell* h_;
    Hunhandle* handle_;
    std::string language_;
    bool utf8_ = true;
};

#endif

} // namespace

std::vector<std::string> spellLanguages()
{
    std::vector<std::string> out;
#if defined(_WIN32)
    ISpellCheckerFactory* f = factory();
    if (f == nullptr) return out;
    IEnumString* list = nullptr;
    if (SUCCEEDED(f->get_SupportedLanguages(&list))) out = strings(list, 1000);
    f->Release();
    sortUnique(out);
#elif !defined(__APPLE__)
    if (Enchant* e = Enchant::get())
    {
        if (EnchantBroker* broker = e->brokerInit())
        {
            out = e->languages(broker);
            e->brokerFree(broker);
        }
    }
    if (out.empty() && Hunspell::get() != nullptr)
        for (const auto& dict : hunspellDictionaries()) out.push_back(dict.first);
    sortUnique(out);
#endif
    return out;
}

std::unique_ptr<SpellBackend> openSpellBackend(const std::vector<std::string>& languages)
{
#if defined(_WIN32)
    ISpellCheckerFactory* f = factory();
    if (f == nullptr) return nullptr;
    std::vector<std::string> available;
    IEnumString* list = nullptr;
    if (SUCCEEDED(f->get_SupportedLanguages(&list))) available = strings(list, 1000);
    std::string tag = pickLanguage(languages, available);
    std::unique_ptr<SpellBackend> out;
    ISpellChecker* checker = nullptr;
    if (!tag.empty() && SUCCEEDED(f->CreateSpellChecker(wide(tag).c_str(), &checker)) && checker != nullptr)
        out = std::make_unique<WindowsSpeller>(checker, tag);
    f->Release();
    return out;
#elif !defined(__APPLE__)
    if (Enchant* e = Enchant::get())
    {
        if (EnchantBroker* broker = e->brokerInit())
        {
            std::string tag = pickLanguage(languages, e->languages(broker));
            EnchantDict* dict = tag.empty() ? nullptr : e->requestDict(broker, tag.c_str());
            if (dict != nullptr) return std::make_unique<EnchantSpeller>(e, broker, dict, tag);
            e->brokerFree(broker);
        }
    }
    if (Hunspell* h = Hunspell::get())
    {
        auto dicts = hunspellDictionaries();
        std::vector<std::string> tags;
        for (const auto& d : dicts) tags.push_back(d.first);
        std::string tag = pickLanguage(languages, tags);
        for (const auto& d : dicts)
        {
            if (d.first != tag) continue;
            Hunhandle* handle = h->create((d.second + ".aff").c_str(), (d.second + ".dic").c_str());
            if (handle != nullptr) return std::make_unique<HunspellSpeller>(h, handle, tag);
        }
    }
    return nullptr;
#else
    (void)languages;
    return nullptr;
#endif
}
