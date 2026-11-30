// Installing and uninstalling a plugin (docs/PLUGINS.md, "Installing"):
// Settings > Plugins' Install plugin... copies a plugin's folder into the
// plugins folder, as <id>/, and Uninstall removes it. Files only: the app
// stops the plugin first and reads the plugins folder again after.
#ifndef RAGTIME_PLUGIN_INSTALL_H
#define RAGTIME_PLUGIN_INSTALL_H

#include <string>

#include "ragtime/plugin/Manifest.h"

namespace ragtime::plugin
{

struct Installed
{
    Manifest manifest;
    std::string folder;         // where it went: <plugins>/<id>
    bool replaced = false;      // a plugin with that id was there, and is no more
    bool addedPackage = false;  // ragtime_plugin was copied in beside it
};

// The folder holding plugin.json: `root` itself, or the one folder in it
// that holds one (a zip often wraps the plugin in a folder of its name).
// "" when there is none, or more than one.
std::string findPluginFolder(const std::string& root);

// Reads the plugin.json in `source` and copies the folder to
// `plugins`/<id>/, leaving out __pycache__, *.pyc and .git. A plugin
// there already with the same id is replaced; what it saved, in its data
// folder, is not touched. A Python plugin (run[0] is python3, python or
// py) with no ragtime_plugin beside its program gets the one found next
// to `source` or one folder further up, as in Ragtime's source, where
// the plugins sit beside the package. False, with a reason in `error`,
// when it can't, and nothing in `plugins` changed.
bool installFolder(const std::string& source, const std::string& plugins, Installed& out, std::string& error);

// Removes `plugins`/<id>/. False, with a reason, when it can't.
bool uninstallFolder(const std::string& plugins, const std::string& id, std::string& error);

// Removes `dataDir`/<id>/, what the plugin saved.
bool removeData(const std::string& dataDir, const std::string& id, std::string& error);

} // namespace ragtime::plugin

#endif
