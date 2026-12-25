#pragma once

#include <filesystem>

namespace homefire {

// Where things that belong to the person using Homefire are kept, such as downloaded models.
std::filesystem::path user_data_folder();

// The place inside it for downloaded models, one folder for each.
std::filesystem::path models_folder();

}  // namespace homefire
