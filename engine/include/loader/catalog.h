#pragma once

#include "cpu/weights.h"

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace homefire {

struct ModelFile {
  std::string_view name;
  std::uint64_t size;
  std::string_view sha256;
};

// A model Homefire can download. The revision, sizes and checksums are fixed, so everyone gets exactly
// the files Homefire was tested with, and a damaged or altered file is always noticed.
struct KnownModel {
  std::string_view name;
  std::string_view repository;  // on Hugging Face
  std::string_view revision;
  std::uint64_t hidden_size;  // how many numbers it has for each of its tokens
  std::span<const ModelFile> files;

  std::uint64_t size() const;    // of all its files together
  std::uint64_t memory(cpu::Precision precision) const;  // what its weights take up once they are loaded
};

std::span<const KnownModel> known_models();

// Finds a model by name, with or without its owner's name in front. Throws Error, listing the choices,
// if there is no such model.
const KnownModel& find_known_model(std::string_view name);

bool is_installed(const KnownModel& model);

// The names of the models that are on this computer.
std::vector<std::string> installed_models();

// The folder of a model on this computer, given the model's name or the folder itself. Throws Error if
// the model isn't there.
std::filesystem::path find_model_folder(std::string_view name_or_folder);

}  // namespace homefire
