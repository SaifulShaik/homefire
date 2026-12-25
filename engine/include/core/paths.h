#pragma once

#include <filesystem>

namespace homefire {

// Where things that belong to the person using Homefire are kept, such as downloaded models.
std::filesystem::path user_data_folder();

}  // namespace homefire
