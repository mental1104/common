#pragma once

#include <chrono>
#include <cstdint>
#include <random>
#include <sstream>
#include <string>

namespace mental1104 {
namespace detail {

uint64_t mix_seed();

template <typename Engine> Engine &thread_local_engine() {
  typedef typename Engine::result_type seed_type;
  static thread_local Engine engine(static_cast<seed_type>(mix_seed()));
  return engine;
}

} // namespace detail

template <typename Engine = std::mt19937_64>
inline std::string random_hex(std::size_t blocks = 2) {
  auto &rng = detail::thread_local_engine<Engine>();
  std::uniform_int_distribution<uint64_t> dist;
  std::stringstream ss;
  ss << std::hex;
  for (std::size_t i = 0; i < blocks; ++i) {
    ss << dist(rng);
  }
  return ss.str();
}

template <typename Engine = std::mt19937_64>
inline std::string key_with_random_suffix(const std::string &prefix,
                                          std::size_t blocks = 1) {
  std::stringstream ss;
  ss << prefix << ":" << random_hex<Engine>(blocks);
  return ss.str();
}

} // namespace mental1104
