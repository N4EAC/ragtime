#include "ragtime/plugin/Install.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>
#include <initializer_list>

#include "ragtime/files/SessionFiles.h"

namespace ragtime::plugin
{

namespace fs = std::filesystem;

namespace
{

bool readText(const fs::path& path, std::string& out)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return true;
}

bool leftOut(const fs::path& name)
{
    std::string s = files::utf8FromPath(name);
    if (s == "__pycache__" || s == ".git") return true;
    return s.size() > 4 && s.compare(s.size() - 4, 4, ".pyc") == 0;
}

// Copies the folder `from` into `to`, which is made. Links to folders are
// not followed, so a loop can't run on.
bool copyFolder(const fs::path& from, const fs::path& to, std::string& error)
{
    std::error_code ec;
    fs::create_directories(to, ec);
    if (ec)
    {
        error = "can't make " + files::utf8FromPath(to) + ": " + ec.message();
        return false;
    }
    for (fs::directory_iterator it(from, ec), end; !ec && it != end; it.increment(ec))
    {
        const fs::path& p = it->path();
        if (leftOut(p.filename())) continue;
        std::error_code e;
        if (it->is_symlink(e) && it->is_directory(e)) continue;
        if (it->is_directory(e))
        {
            if (!copyFolder(p, to / p.filename(), error)) return false;
        }
        else if (it->is_regular_file(e))
        {
            fs::copy_file(p, to / p.filename(), fs::copy_options::overwrite_existing, e);
            if (e)
            {
                error = "can't copy " + files::utf8FromPath(p) + ": " + e.message();
                return false;
            }
        }
    }
    if (ec)
    {
        error = "can't read " + files::utf8FromPath(from) + ": " + ec.message();
        return false;
    }
    return true;
}

bool isPython(const Manifest& m)
{
    if (m.run.empty()) return false;
    const std::string& program = m.run[0];
    return program == "python3" || program == "python" || program == "py";
}

bool hasPackage(const fs::path& folder)
{
    std::error_code ec;
    return fs::is_regular_file(folder / "ragtime_plugin" / "__init__.py", ec);
}

} // namespace

std::string findPluginFolder(const std::string& root)
{
    fs::path base = files::pathFromUtf8(root);
    std::error_code ec;
    if (fs::is_regular_file(base / "plugin.json", ec)) return root;
    std::string found;
    for (fs::directory_iterator it(base, ec), end; !ec && it != end; it.increment(ec))
    {
        std::error_code e;
        if (!it->is_directory(e) || !fs::is_regular_file(it->path() / "plugin.json", e)) continue;
        if (!found.empty()) return std::string();
        found = files::utf8FromPath(it->path());
    }
    return found;
}

bool installFolder(const std::string& source, const std::string& plugins, Installed& out, std::string& error)
{
    out = Installed();
    fs::path from = files::pathFromUtf8(source);
    std::string text;
    if (!readText(from / "plugin.json", text))
    {
        error = "there is no plugin.json in " + source;
        return false;
    }
    if (!parseManifest(text, out.manifest, error)) return false;
    const std::string& id = out.manifest.id;
    if (!validPluginId(id))
    {
        error = "its id isn't one a folder can be named";
        return false;
    }

    std::error_code ec;
    fs::path root = files::pathFromUtf8(plugins);
    fs::path target = root / files::pathFromUtf8(id);
    fs::path fromAbs = fs::weakly_canonical(fs::absolute(from, ec), ec);
    if (!ec && fs::exists(target, ec) && fs::equivalent(fromAbs, target, ec))
    {
        error = "it is installed from there already";
        return false;
    }

    fs::path fresh = root / ("." + id + ".installing");
    fs::path old = root / ("." + id + ".old");
    fs::remove_all(fresh, ec);
    fs::remove_all(old, ec);
    if (!copyFolder(from, fresh, error))
    {
        fs::remove_all(fresh, ec);
        return false;
    }
    if (isPython(out.manifest) && !hasPackage(fresh))
    {
        fs::path up = fromAbs.parent_path();
        for (const fs::path& near : {up, up.parent_path()})
        {
            if (near.empty() || !hasPackage(near)) continue;
            if (!copyFolder(near / "ragtime_plugin", fresh / "ragtime_plugin", error))
            {
                fs::remove_all(fresh, ec);
                return false;
            }
            out.addedPackage = true;
            break;
        }
    }

    if (fs::exists(target, ec))
    {
        fs::rename(target, old, ec);
        if (ec)
        {
            error = "can't move the plugin that is there: " + ec.message();
            fs::remove_all(fresh, ec);
            return false;
        }
        out.replaced = true;
    }
    fs::rename(fresh, target, ec);
    if (ec)
    {
        error = "can't put it in the plugins folder: " + ec.message();
        std::error_code e;
        if (out.replaced) fs::rename(old, target, e);
        fs::remove_all(fresh, e);
        out.replaced = false;
        return false;
    }
    fs::remove_all(old, ec);
    out.folder = files::utf8FromPath(target);
    return true;
}

bool uninstallFolder(const std::string& plugins, const std::string& id, std::string& error)
{
    if (!validPluginId(id))
    {
        error = "no such plugin";
        return false;
    }
    std::error_code ec;
    fs::path target = files::pathFromUtf8(plugins) / files::pathFromUtf8(id);
    if (!fs::exists(target, ec))
    {
        error = "it isn't in the plugins folder";
        return false;
    }
    fs::remove_all(target, ec);
    if (ec)
    {
        error = "can't remove " + files::utf8FromPath(target) + ": " + ec.message();
        return false;
    }
    return true;
}

bool removeData(const std::string& dataDir, const std::string& id, std::string& error)
{
    if (!validPluginId(id))
    {
        error = "no such plugin";
        return false;
    }
    std::error_code ec;
    fs::remove_all(files::pathFromUtf8(dataDir) / files::pathFromUtf8(id), ec);
    if (ec)
    {
        error = "can't remove what it saved: " + ec.message();
        return false;
    }
    return true;
}

} // namespace ragtime::plugin
