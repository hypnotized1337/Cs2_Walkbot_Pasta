#pragma once

#include <cstdint>
#include <vector>

namespace platform::windows
{
// The encoded picture file (JPEG or PNG) of the signed-in Windows account, in a size that suits a small avatar. Empty
// when the account has none. Read from this computer only; it is never sent anywhere.
[[nodiscard]] std::vector<std::uint8_t> read_account_picture();
} // namespace platform::windows
