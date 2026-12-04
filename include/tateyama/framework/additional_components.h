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
#pragma once

#include <filesystem>
#include <vector>

#include <tateyama/framework/server.h>

namespace tateyama::framework {

/**
 * @brief loads the additional libraries and adds their components to the server.
 * @details For each library in the given order, this loads the library, and calls its entry function
 *     (tateyama_register_components()) with a component_registrar that adds the components to the server.
 *     Thus the components are placed after the components already added to the server, in the order of the libraries,
 *     for each kind of components.
 *     The libraries are loaded with RTLD_NOW and RTLD_LOCAL, and never unloaded,
 *     because the components need the code in the libraries until the end of the process.
 *     This writes a log before and after loading each library, and for the failure except std::bad_alloc.
 *     The same library must not appear twice in the given libraries, even by another path such as a symbolic link.
 *     This does not check whether the libraries are built with the same build of tateyama.
 *     This must be called before server::setup().
 *     If this fails, the components added before the failure remain in the server, and the server must not be started.
 * @param svr the server to add the components to
 * @param libraries the absolute paths of the additional libraries
 * @throws std::runtime_error if a path is not absolute, a library cannot be loaded, is already loaded in this call,
 *     does not have the entry function, or the registration fails but the entry function returns normally
 * @throws any exception thrown by the entry function, as is
 */
void add_additional_components(server& svr, std::vector<std::filesystem::path> const& libraries);

} // namespace tateyama::framework
