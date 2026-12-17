#include <unity.h>

#include "fault_eval.h"

void setUp() {}
void tearDown() {}

static WireObservation straightObservation() {
  WireObservation obs;
  clearWireObservation(obs);
  obs.remote_seen = true;
  for (uint8_t i = 0; i < WIRE_COUNT; ++i) {
    obs.far_of_local[i] = (uint8_t)(i + 1);
  }
  return obs;
}

void test_straight_map_passes() {
  const TestResult result = evaluateWireMap(straightObservation(), false);
  TEST_ASSERT_TRUE(result.valid);
  TEST_ASSERT_TRUE(result.pass);
  TEST_ASSERT_EQUAL(FaultKind::PassStraight, result.primary);
}

void test_crossover_map_passes() {
  WireObservation obs = straightObservation();
  obs.far_of_local[0] = 3;
  obs.far_of_local[1] = 6;
  obs.far_of_local[2] = 1;
  obs.far_of_local[5] = 2;
  const TestResult result = evaluateWireMap(obs, true);
  TEST_ASSERT_TRUE(result.pass);
  TEST_ASSERT_TRUE(result.from_remote);
  TEST_ASSERT_EQUAL(FaultKind::PassCrossover, result.primary);
}

void test_open_pin_fails() {
  WireObservation obs = straightObservation();
  obs.far_of_local[3] = 0;
  const TestResult result = evaluateWireMap(obs, false);
  TEST_ASSERT_FALSE(result.pass);
  TEST_ASSERT_EQUAL(FaultKind::Open, result.primary);
  TEST_ASSERT_TRUE(result.open_mask & (1u << 3));
}

void test_short_beats_open() {
  WireObservation obs = straightObservation();
  obs.far_of_local[6] = 0;
  obs.short_adj[0] = (uint8_t)(1u << 1);
  obs.short_adj[1] = (uint8_t)(1u << 0);
  const TestResult result = evaluateWireMap(obs, false);
  TEST_ASSERT_EQUAL(FaultKind::Short, result.primary);
  TEST_ASSERT_TRUE(result.short_mask & 0x03);
}

void test_swap_is_reported() {
  WireObservation obs = straightObservation();
  obs.far_of_local[0] = 2;
  obs.far_of_local[1] = 1;
  const TestResult result = evaluateWireMap(obs, false);
  TEST_ASSERT_FALSE(result.pass);
  TEST_ASSERT_EQUAL(FaultKind::Swap, result.primary);
}

void test_missing_remote() {
  WireObservation obs;
  clearWireObservation(obs);
  const TestResult result = evaluateWireMap(obs, false);
  TEST_ASSERT_EQUAL(FaultKind::NoRemote, result.primary);
}

void test_split_pair_fails_an_otherwise_good_map() {
  WireObservation obs = straightObservation();
  obs.split_pair = true;
  const TestResult result = evaluateWireMap(obs, false);
  TEST_ASSERT_FALSE(result.pass);
  TEST_ASSERT_EQUAL(FaultKind::SplitPair, result.primary);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_straight_map_passes);
  RUN_TEST(test_crossover_map_passes);
  RUN_TEST(test_open_pin_fails);
  RUN_TEST(test_short_beats_open);
  RUN_TEST(test_swap_is_reported);
  RUN_TEST(test_missing_remote);
  RUN_TEST(test_split_pair_fails_an_otherwise_good_map);
  return UNITY_END();
}
