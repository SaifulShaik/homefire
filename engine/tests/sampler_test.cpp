#include "sampling/sampler.h"

#include "core/error.h"

#include <gtest/gtest.h>

#include <cmath>
#include <limits>

namespace homefire::test {
namespace {

// Four tokens whose chances are 10, 50, 15 and 25 percent.
const std::vector<float> scores = {std::log(0.1f), std::log(0.5f), std::log(0.15f), std::log(0.25f)};

void expect_candidates(const SamplingOptions& options, const std::vector<Candidate>& expected) {
  const auto found = candidates(scores, options);
  ASSERT_EQ(found.size(), expected.size());
  for (std::size_t i = 0; i < found.size(); ++i) {
    EXPECT_EQ(found[i].token, expected[i].token) << i;
    EXPECT_NEAR(found[i].probability, expected[i].probability, 1e-6) << i;
  }
}

TEST(Sampler, TemperatureChangesTheChances) {
  expect_candidates({.temperature = 1, .top_p = 1}, {{1, 0.5}, {3, 0.25}, {2, 0.15}, {0, 0.1}});
  // Half the temperature squares the chances, before they are scaled to add up to 1 again.
  const double sum = 0.25 + 0.0625 + 0.0225 + 0.01;
  expect_candidates({.temperature = 0.5, .top_p = 1}, {{1, 0.25 / sum}, {3, 0.0625 / sum}, {2, 0.0225 / sum}, {0, 0.01 / sum}});
}

TEST(Sampler, TopKKeepsTheLikeliestTokens) {
  expect_candidates({.temperature = 1, .top_k = 2, .top_p = 1}, {{1, 2.0 / 3}, {3, 1.0 / 3}});
  expect_candidates({.temperature = 1, .top_k = 100, .top_p = 1}, {{1, 0.5}, {3, 0.25}, {2, 0.15}, {0, 0.1}});
}

TEST(Sampler, TopPKeepsTokensUntilTheirShareIsReached) {
  expect_candidates({.temperature = 1, .top_p = 0.7}, {{1, 2.0 / 3}, {3, 1.0 / 3}});
  expect_candidates({.temperature = 1, .top_p = 0.76}, {{1, 0.5 / 0.9}, {3, 0.25 / 0.9}, {2, 0.15 / 0.9}});
  expect_candidates({.temperature = 1, .top_p = 0}, {{1, 1}});
  // Top-k comes first, so the shares are those of the tokens it kept: 0.56, 0.28 and 0.17.
  expect_candidates({.temperature = 1, .top_k = 3, .top_p = 0.55}, {{1, 1}});
}

TEST(Sampler, StaysFiniteForHugeScores) {
  const std::vector<float> huge = {3000, 2999, -3000};
  const auto found = candidates(huge, {.temperature = 1, .top_p = 1});
  ASSERT_EQ(found.size(), 2u) << "the chance of the last one is too small to matter";
  EXPECT_NEAR(found[0].probability, 1 / (1 + std::exp(-1.0)), 1e-6);
  EXPECT_NEAR(found[1].probability, 1 / (1 + std::exp(1.0)), 1e-6);
  EXPECT_EQ(candidates(huge, {.temperature = 1e-300, .top_p = 1}).size(), 1u);
}

TEST(Sampler, TemperatureZeroTakesTheLikeliest) {
  Sampler sampler({.temperature = 0});
  EXPECT_EQ(sampler.pick(scores), 1);
  EXPECT_EQ(sampler.pick(std::vector<float>{1, 3, 2, 3}), 1) << "the first one, if two are equal";
}

TEST(Sampler, PicksEachTokenAsOftenAsItShould) {
  Sampler sampler({.temperature = 1, .top_p = 0.76, .seed = 1});
  constexpr int picks = 100'000;
  std::vector<int> count(scores.size());
  for (int i = 0; i < picks; ++i) ++count[static_cast<std::size_t>(sampler.pick(scores))];
  const std::vector<double> chance = {0, 0.5 / 0.9, 0.15 / 0.9, 0.25 / 0.9};
  for (std::size_t i = 0; i < count.size(); ++i) {
    // Chance alone stays within four standard deviations in all but 1 of 16,000 cases.
    const double expected = picks * chance[i];
    EXPECT_NEAR(count[i], expected, 4 * std::sqrt(expected * (1 - chance[i]))) << i;
  }
}

TEST(Sampler, TheSameSeedGivesTheSamePicks) {
  const auto picks = [](std::uint64_t seed) {
    Sampler sampler({.temperature = 2, .top_p = 1, .seed = seed});
    std::vector<TokenId> result;
    for (int i = 0; i < 100; ++i) result.push_back(sampler.pick(scores));
    return result;
  };
  EXPECT_EQ(picks(5), picks(5));
  EXPECT_NE(picks(5), picks(6));
}

TEST(Sampler, RefusesOptionsOutOfRange) {
  constexpr double nan = std::numeric_limits<double>::quiet_NaN();
  for (const double temperature : {-0.1, 2.1, nan}) EXPECT_THROW(Sampler({.temperature = temperature}), Error) << temperature;
  for (const double top_p : {-0.1, 1.1, nan}) EXPECT_THROW(Sampler({.top_p = top_p}), Error) << top_p;
  EXPECT_THROW(Sampler({.top_k = -1}), Error);
}

TEST(Sampler, RefusesScoresThatAreNotNumbers) {
  for (const double temperature : {0.0, 1.0}) {
    Sampler sampler({.temperature = temperature});
    EXPECT_THROW(sampler.pick(std::vector<float>{1, std::numeric_limits<float>::quiet_NaN()}), Error);
    EXPECT_THROW(sampler.pick(std::vector<float>{1, std::numeric_limits<float>::infinity()}), Error);
  }
}

}  // namespace
}  // namespace homefire::test
