// plugin::installFolder and friends: Settings > Plugins' Install plugin...
// and Uninstall, on files in a scratch folder.
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>

#include "Check.h"
#include "ragtime/plugin/Install.h"

namespace fs = std::filesystem;
using namespace ragtime;

namespace
{

fs::path scratch(const std::string& name)
{
    fs::path dir = fs::temp_directory_path() / ("ragtime-" + name + "-test");
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);
    return dir;
}

void put(const fs::path& path, const std::string& text)
{
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary);
    out << text;
}

std::string read(const fs::path& path)
{
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

std::string manifest(const std::string& id, const std::string& version, const std::string& program = "python3")
{
    return "{\"id\":\"" + id + "\",\"name\":\"Board\",\"version\":\"" + version + "\",\"api\":1,\"app\":3,"
           "\"run\":[\"" + program + "\",\"main.py\"]}";
}

void testInstallFromTheSource()
{
    // As in Ragtime's source: plugins/python/<plugin>/ beside plugins/python/ragtime_plugin/.
    fs::path src = scratch("install-src");
    put(src / "python" / "ragtime_plugin" / "__init__.py", "# package\n");
    put(src / "python" / "ragtime_plugin" / "__pycache__" / "x.pyc", "junk");
    put(src / "python" / "board" / "plugin.json", manifest("board", "1.0"));
    put(src / "python" / "board" / "main.py", "print('hi')\n");
    put(src / "python" / "board" / "board" / "app.py", "x = 1\n");
    put(src / "python" / "board" / "board" / "app.pyc", "junk");
    put(src / "python" / "board" / "__pycache__" / "main.cpython-312.pyc", "junk");
    fs::path plugins = scratch("install-plugins");

    plugin::Installed done;
    std::string error;
    CHECK(plugin::installFolder((src / "python" / "board").string(), plugins.string(), done, error));
    CHECK_EQ(error, std::string());
    CHECK_EQ(done.manifest.id, std::string("board"));
    CHECK(!done.replaced);
    CHECK(done.addedPackage);
    fs::path at = plugins / "board";
    CHECK_EQ(fs::path(done.folder), at);
    CHECK_EQ(read(at / "main.py"), std::string("print('hi')\n"));
    CHECK_EQ(read(at / "board" / "app.py"), std::string("x = 1\n"));
    CHECK_EQ(read(at / "ragtime_plugin" / "__init__.py"), std::string("# package\n"));
    CHECK(!fs::exists(at / "board" / "app.pyc"));
    CHECK(!fs::exists(at / "__pycache__"));
    CHECK(!fs::exists(at / "ragtime_plugin" / "__pycache__"));
    CHECK(!fs::exists(plugins / ".board.installing"));

    // Again, a newer one: replaced whole, and a file it no longer has is gone.
    put(src / "python" / "board" / "plugin.json", manifest("board", "1.1"));
    fs::remove(src / "python" / "board" / "board" / "app.py");
    CHECK(plugin::installFolder((src / "python" / "board").string(), plugins.string(), done, error));
    CHECK(done.replaced);
    CHECK_EQ(done.manifest.version, std::string("1.1"));
    CHECK(!fs::exists(at / "board" / "app.py"));
    CHECK(!fs::exists(plugins / ".board.old"));

    // Installing the installed copy onto itself is refused, and it stays.
    CHECK(!plugin::installFolder(at.string(), plugins.string(), done, error));
    CHECK(!error.empty());
    CHECK(fs::exists(at / "plugin.json"));

    // Uninstalled: the folder goes; its data is a separate matter.
    fs::path data = scratch("install-data");
    put(data / "board" / "boards" / "1.json", "{}");
    CHECK(plugin::uninstallFolder(plugins.string(), "board", error));
    CHECK(!fs::exists(at));
    CHECK(fs::exists(data / "board" / "boards" / "1.json"));
    CHECK(!plugin::uninstallFolder(plugins.string(), "board", error));
    CHECK(plugin::removeData(data.string(), "board", error));
    CHECK(!fs::exists(data / "board"));
    CHECK(!plugin::uninstallFolder(plugins.string(), "..", error));
}

void testNotAPythonPlugin()
{
    fs::path src = scratch("install-native");
    put(src / "ragtime_plugin" / "__init__.py", "# package\n");
    put(src / "game" / "plugin.json", manifest("game", "2", "bin/game"));
    put(src / "game" / "bin" / "game", "ELF");
    fs::path plugins = scratch("install-native-plugins");
    plugin::Installed done;
    std::string error;
    CHECK(plugin::installFolder((src / "game").string(), plugins.string(), done, error));
    CHECK(!done.addedPackage);
    CHECK(!fs::exists(plugins / "game" / "ragtime_plugin"));
    CHECK_EQ(read(plugins / "game" / "bin" / "game"), std::string("ELF"));
}

void testRefused()
{
    fs::path src = scratch("install-bad");
    fs::path plugins = scratch("install-bad-plugins");
    plugin::Installed done;
    std::string error;
    CHECK(!plugin::installFolder(src.string(), plugins.string(), done, error));
    CHECK(error.find("plugin.json") != std::string::npos);
    put(src / "plugin.json", "{\"id\":\"Bad Id\"}");
    CHECK(!plugin::installFolder(src.string(), plugins.string(), done, error));
    CHECK(fs::is_empty(plugins));
}

void testFindPluginFolder()
{
    fs::path root = scratch("install-find");
    CHECK_EQ(plugin::findPluginFolder(root.string()), std::string());
    put(root / "board" / "plugin.json", manifest("board", "1"));
    put(root / "README.txt", "hello");
    CHECK_EQ(fs::path(plugin::findPluginFolder(root.string())), root / "board");
    put(root / "plugin.json", manifest("top", "1"));
    CHECK_EQ(fs::path(plugin::findPluginFolder(root.string())), root);
    fs::remove(root / "plugin.json");
    put(root / "other" / "plugin.json", manifest("other", "1"));
    CHECK_EQ(plugin::findPluginFolder(root.string()), std::string());    // two: which?
}

} // namespace

int main()
{
    testInstallFromTheSource();
    testNotAPythonPlugin();
    testRefused();
    testFindPluginFolder();
    return ragtime_test::finish();
}
