#ifndef PTHASH_SINGLE_PHF_HPP
#define PTHASH_SINGLE_PHF_HPP

/* SPRING2: single_phf with Minimal=false (no free-slot / elias-fano mapper). */

#include "builders_util.hpp"
#include "encoders.hpp"
#include "external_memory_builder_single_phf.hpp"
#include "internal_memory_builder_single_phf.hpp"

namespace pthash {

template <typename Hasher, typename Bucketer, typename Encoder, bool Minimal>
struct single_phf {
  static_assert(!Minimal, "SPRING2 pthash carve keeps Minimal=false only "
                          "(free-slot elias-fano mapper removed).");
  typedef Encoder encoder_type;
  static constexpr bool minimal = Minimal;

  template <typename Iterator>
  build_timings build_in_internal_memory(Iterator keys, const uint64_t num_keys,
                                         build_configuration const &config) {
    build_configuration build_config = set_build_configuration(config);
    internal_memory_builder_single_phf<Hasher, Bucketer> builder;
    auto timings = builder.build_from_keys(keys, num_keys, build_config);
    timings.encoding_microseconds = build(builder, build_config);
    return timings;
  }

  template <typename Iterator>
  build_timings build_in_external_memory(Iterator keys, const uint64_t num_keys,
                                         build_configuration const &config) {
    build_configuration build_config = set_build_configuration(config);
    external_memory_builder_single_phf<Hasher, Bucketer> builder;
    auto timings = builder.build_from_keys(keys, num_keys, build_config);
    timings.encoding_microseconds = build(builder, build_config);
    return timings;
  }

  template <typename Builder>
  uint64_t build(Builder const &builder, build_configuration const &config) {
    auto start = clock_type::now();

    if (Minimal != config.minimal) {
      throw std::runtime_error(
          "template parameter 'Minimal' must be equal to config.minimal");
    }

    m_seed = builder.seed();
    m_num_keys = builder.num_keys();
    m_table_size = builder.table_size();
    m_bucketer = builder.bucketer();
    m_pilots.encode(builder.pilots().data(), m_bucketer.num_buckets());
    auto stop = clock_type::now();

    return to_microseconds(stop - start);
  }

  template <typename T> uint64_t operator()(T const &key) const {
    auto hash = Hasher::hash(key, m_seed);
    return position(hash);
  }

  uint64_t position(Hasher::hash_type hash) const {
    const uint64_t bucket = m_bucketer.bucket(hash.first());
    const uint64_t pilot = m_pilots.access(bucket);
    const uint64_t hashed_pilot = mix(pilot);
    return remap128(mix(hash.second() ^ hashed_pilot), m_table_size);
  }

  [[nodiscard]] uint64_t table_size() const { return m_table_size; }

private:
  static build_configuration
  set_build_configuration(build_configuration const &config) {
    build_configuration build_config = config;
    if (config.minimal != Minimal) {
      if (config.verbose) {
        std::cout << "setting config.verbose = " << (Minimal ? "true" : "false")
                  << std::endl;
      }
      build_config.minimal = Minimal;
    }
    return build_config;
  }

  uint64_t m_seed = 0;
  uint64_t m_num_keys = 0;
  uint64_t m_table_size = 0;
  Bucketer m_bucketer;
  Encoder m_pilots;
};

} // namespace pthash

#endif
