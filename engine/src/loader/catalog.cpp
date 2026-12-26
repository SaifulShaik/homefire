#include "loader/catalog.h"

#include "core/error.h"
#include "core/paths.h"

#include <format>
#include <numeric>
#include <string>

namespace homefire {
namespace {

// All three models use the same two tokenizer files.
constexpr ModelFile tokenizer = {"tokenizer.json", 2104556,
                                 "9ca9acddb6525a194ec8ac7a87f24fbba7232a9a15ffa1af0c1224fcd888e47c"};
constexpr ModelFile tokenizer_config = {"tokenizer_config.json", 3764,
                                        "4ec77d44f62efeb38d7e044a1db318f6a939438425312dfa333b8382dbad98df"};

constexpr ModelFile smollm2_135m[] = {
    {"config.json", 861, "8eb740e8bbe4cff95ea7b4588d17a2432deb16e8075bc5828ff7ba9be94d982a"},
    tokenizer,
    tokenizer_config,
    {"model.safetensors", 269060552, "5af571cbf074e6d21a03528d2330792e532ca608f24ac70a143f6b369968ab8c"},
};
constexpr ModelFile smollm2_360m[] = {
    {"config.json", 846, "224f72354f10d617a359cc82ad15a3c96e866b9b2ffadb81997eeea9e88e22ee"},
    tokenizer,
    tokenizer_config,
    {"model.safetensors", 723674912, "e6bffe7435d7ddc10fd3b9a9efd429dafbacb1cb17015fb5562664e7532bf86e"},
};
constexpr ModelFile smollm2_1_7b[] = {
    {"config.json", 908, "994f50b16abb4ae00880baefe03c10260b5bd608d2bf586f7056ca05a534feea"},
    tokenizer,
    tokenizer_config,
    {"model.safetensors", 3422777952, "f55217be716b6a997b97b9d8d7eb6fad02e00858f5010ec24f64603c3a98a0e8"},
};

constexpr KnownModel models[] = {
    {"SmolLM2-135M-Instruct", "HuggingFaceTB/SmolLM2-135M-Instruct", "12fd25f77366fa6b3b4b768ec3050bf629380bac",
     576, smollm2_135m},
    {"SmolLM2-360M-Instruct", "HuggingFaceTB/SmolLM2-360M-Instruct", "a10cc1512eabd3dde888204e902eca88bddb4951",
     960, smollm2_360m},
    {"SmolLM2-1.7B-Instruct", "HuggingFaceTB/SmolLM2-1.7B-Instruct", "31b70e2e869a7173562077fd711b654946d38674",
     2048, smollm2_1_7b},
};

}  // namespace

std::uint64_t KnownModel::memory(cpu::Precision precision) const {
  // The files hold 16 bits per weight. Counting full blocks is enough, because these models have no others.
  const std::uint64_t numbers = files.back().size / 2;
  constexpr std::uint64_t tokens = 49152;  // the same for all three
  return cpu::weights_size(tokens, hidden_size, cpu::embeddings_precision(precision)) +
         cpu::weights_size(numbers / hidden_size - tokens, hidden_size, precision);
}

std::uint64_t KnownModel::size() const {
  return std::accumulate(files.begin(), files.end(), std::uint64_t{0},
                         [](std::uint64_t sum, const ModelFile& file) { return sum + file.size; });
}

std::span<const KnownModel> known_models() { return models; }

const KnownModel& find_known_model(std::string_view name) {
  std::string choices;
  for (const KnownModel& model : models) {
    if (name == model.name || name == model.repository) return model;
    choices += std::format("\n  {}", model.name);
  }
  throw Error(std::format("There is no model called \"{}\". Homefire can download:{}", name, choices));
}

// The weights are downloaded last, so if they are there, everything is.
bool is_installed(const KnownModel& model) {
  return std::filesystem::exists(models_folder() / model.name / model.files.back().name);
}

std::vector<std::string> installed_models() {
  std::vector<std::string> names;
  for (const KnownModel& model : known_models()) {
    if (is_installed(model)) names.emplace_back(model.name);
  }
  return names;
}

std::filesystem::path find_model_folder(std::string_view name_or_folder) {
  if (std::filesystem::exists(std::filesystem::path(name_or_folder) / "config.json")) return name_or_folder;
  const KnownModel& model = find_known_model(name_or_folder);
  if (is_installed(model)) return models_folder() / model.name;
  throw Error(std::format("{0} isn't on this computer yet. Get it with: homefire download {0}", model.name));
}

}  // namespace homefire
