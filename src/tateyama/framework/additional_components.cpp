/*
 * Copyright 2018-2026 Project Tsurugi.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */
#include <tateyama/framework/additional_components.h>

#include <dlfcn.h>

#include <exception>
#include <map>
#include <new>
#include <stdexcept>
#include <string>

#include <glog/logging.h>

#include <tateyama/framework/component_registrar.h>
#include <tateyama/logging.h>
#include <tateyama/logging_helper.h>

#include "server_component_registrar.h"

namespace tateyama::framework {

namespace {

std::string dl_error() {
    char const* error = ::dlerror();
    return error == nullptr ? std::string{"unknown error"} : std::string{error};
}

component_entry_type* find_entry(std::filesystem::path const& library, std::map<void*, std::filesystem::path>& loaded) {
    if (! library.is_absolute()) {
        throw std::runtime_error("cannot load additional library " + library.string() + ": not an absolute path");
    }
    // the library is never unloaded, because the components need the code in the library,
    // and the library may have registered its data to others while loading
    void* handle = ::dlopen(library.c_str(), RTLD_NOW | RTLD_LOCAL);  // NOLINT(hicpp-signed-bitwise)
    if (handle == nullptr) {
        throw std::runtime_error("cannot load additional library " + library.string() + ": " + dl_error());
    }
    // dlopen() returns the same handle for the same file, even if it is given by another path
    if (auto [it, inserted] = loaded.emplace(handle, library); ! inserted) {
        throw std::runtime_error("cannot load additional library " + library.string() + ": already loaded as "
            + it->second.string());
    }
    ::dlerror();
    std::string const entry_name{component_entry_name};
    void* entry = ::dlsym(handle, entry_name.c_str());
    if (entry == nullptr) {
        throw std::runtime_error("cannot find the entry function " + entry_name + " in additional library "
            + library.string() + ": " + dl_error());
    }
    return reinterpret_cast<component_entry_type*>(entry);  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
}

} // namespace

void add_additional_components(server& svr, std::vector<std::filesystem::path> const& libraries) {
    std::map<void*, std::filesystem::path> loaded{};
    for (auto&& library : libraries) {
        LOG_LP(INFO) << "loading additional library: " << library.string();
        component_entry_type* entry{};
        try {
            entry = find_entry(library, loaded);
        } catch (std::runtime_error const& e) {
            LOG_LP(ERROR) << e.what();
            throw;
        }

        std::string const prefix = "cannot register the components of additional library " + library.string() + ": ";
        server_component_registrar registrar{svr};
        // the exceptions from the entry function propagate as is, with the library logged
        try {
            entry(registrar);
        } catch (std::bad_alloc const&) {
            throw;
        } catch (std::exception const& e) {
            LOG_LP(ERROR) << prefix << e.what();
            throw;
        } catch (...) {
            LOG_LP(ERROR) << prefix << "unknown exception";
            throw;
        }
        if (auto const& violation = registrar.violation(); violation) {
            auto message = prefix + *violation;
            LOG_LP(ERROR) << message;
            throw std::runtime_error(message);
        }
        VLOG_LP(log_debug) << "loaded additional library: " << library.string();
    }
}

} // namespace tateyama::framework
