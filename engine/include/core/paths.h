#pragma once

#include <filesystem>

namespace homefire {

// Where things that belong to the person using Homefire are kept, such as downloaded models.
std::filesystem::path user_data_folder();

// The place inside it for downloaded models, one folder for each.
std::filesystem::path models_folder();

// The files of the app, or an empty path if they aren't there. They are next to the program in a folder called
// "app", or in the project, where `npm run build` puts them.
std::filesystem::path app_folder();

}  // namespace homefire
