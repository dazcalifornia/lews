#include "game/scripting.hpp"

#include "core/log.hpp"

namespace lews {

Scripting::Scripting() {
    lua_.open_libraries(sol::lib::base, sol::lib::math,
                        sol::lib::string, sol::lib::table);
    bind_api();
}

void Scripting::bind_api() {
    sol::table api = lua_["lews"].get_or_create<sol::table>();

    api["log"] = [](const std::string& msg) {
        log::info("[lua] %s", msg.c_str());
    };
    api["set_block"] = [this](int x, int y, int z, int type) {
        if (set_block) set_block(x, y, z, type);
    };
    api["get_block"] = [this](int x, int y, int z) -> int {
        return get_block ? get_block(x, y, z) : 0;
    };
}

bool Scripting::run_string(const std::string& code) {
    sol::protected_function_result r = lua_.safe_script(code, sol::script_pass_on_error);
    if (!r.valid()) {
        sol::error err = r;
        log::error("lua: %s", err.what());
        return false;
    }
    return true;
}

bool Scripting::run_file(const std::string& path) {
    sol::protected_function_result r =
        lua_.safe_script_file(path, sol::script_pass_on_error);
    if (!r.valid()) {
        sol::error err = r;
        log::error("lua: %s", err.what());
        return false;
    }
    return true;
}

void Scripting::on_block_broken(int x, int y, int z) {
    sol::protected_function hook = lua_["on_block_broken"];
    if (!hook.valid()) return;
    sol::protected_function_result r = hook(x, y, z);
    if (!r.valid()) {
        sol::error err = r;
        log::error("lua on_block_broken: %s", err.what());
    }
}

}  // namespace lews
