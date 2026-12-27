/// @file fixture.h
/// A session with the basic plugin, for the tests to drive.
#pragma once

#include <dp/Document.h>
#include <dp/Error.h>
#include <dp/Plugin.h>
#include <dp/Registry.h>
#include <dp/Session.h>

#include <nlohmann/json.hpp>

#include <cmath>
#include <memory>
#include <stdexcept>
#include <string>

extern "C" const DpPluginInfo *dpPluginEntry(void);

using namespace dp;
using nlohmann::json;

/// A registry with the core commands and the basic plugin.
struct Fixture {
    Registry registry;
    std::unique_ptr<Session> session;

    Fixture()
    {
        registerCoreCommands(registry);
        PluginLoadResult r =
            PluginLoader::registerPlugin(*dpPluginEntry(), registry);
        if (!r.loaded)
            throw std::runtime_error(r.error);
        session = std::make_unique<Session>(registry);
    }

    json run(const std::string &cmd, json params = json::object())
    {
        return session->execute(cmd, params);
    }

    json create(json params) { return run("feature.create", params); }

    Vec2 at(const std::string &name)
    {
        const Feature *f = session->document().findByName(name);
        return {f->params[0], f->params[1]};
    }

    std::string state(const std::string &name)
    {
        return run("feature.get", {{"id", name}})["state"];
    }
};

inline bool near(double a, double b) { return std::abs(a - b) < 1e-6; }

/// The code of the error a command fails with, "none" if it does not.
inline std::string errorCode(Fixture &fx, const std::string &cmd, json p)
{
    try {
        fx.run(cmd, p);
    } catch (const Error &e) {
        return e.code();
    }
    return "none";
}
