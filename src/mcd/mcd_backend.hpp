#pragma once

#include "domain/wire.hpp"
#include "systems/emulated_system.hpp"

#include <memory>
#include <string_view>

namespace tessera::mcd {

std::unique_ptr<IEmulatedSystem>
make_backend(std::string_view id, wire::View content, wire::View memory);

} // namespace tessera::mcd
