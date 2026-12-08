// Copyright 2026 atframework

#include <cli/cmd_option.h>

#include <string>
#include <vector>

#include "frame/test_macros.h"

CASE_TEST(cmd_option, get_segment_unclosed_quote_and_null) {
  std::string val;

  // Normal quoted segment followed by another argument.
  const std::string normal = "\"hello \\\"world\\\"\" rest";
  const char *next = atfw::util::cli::cmd_option::get_segment(normal.c_str(), val);
  CASE_EXPECT_EQ("hello \"world\"", val);
  CASE_EXPECT_EQ(std::string("rest"), std::string(next));

  // Unclosed quotes must stop at the terminating NUL and never advance past the buffer end.
  const char *unclosed_inputs[] = {"\"", "'", "\"abc", "'xyz", "\"abc\\", "\"abc\\\"", "prefix\"unclosed"};
  const char *expected_vals[] = {"", "", "abc", "xyz", "abc\\", "abc\"", "prefixunclosed"};
  for (size_t i = 0; i < sizeof(unclosed_inputs) / sizeof(unclosed_inputs[0]); ++i) {
    const std::string input(unclosed_inputs[i]);
    const char *end_ptr = atfw::util::cli::cmd_option::get_segment(input.c_str(), val);
    CASE_EXPECT_EQ(input.c_str() + input.size(), end_ptr);
    CASE_EXPECT_EQ(expected_vals[i], val);
  }

  // Null pointers must be handled safely.
  CASE_EXPECT_EQ(static_cast<const char *>(nullptr), atfw::util::cli::cmd_option::get_segment(nullptr, val));
  CASE_EXPECT_TRUE(val.empty());
  CASE_EXPECT_TRUE(atfw::util::cli::cmd_option::split_cmd(nullptr).empty());

  atfw::util::cli::cmd_option::ptr_type root = atfw::util::cli::cmd_option::create();
  std::vector<std::string> captured;
  root->bind_cmd("-s", [&](atfw::util::cli::callback_param params) {
    for (size_t i = 0; i < params.get_params_number(); ++i) {
      captured.push_back(params[i]->to_cpp_string());
    }
  });
  root->start(static_cast<const char *>(nullptr));
  root->start("-s \"unclosed_arg");
  CASE_EXPECT_EQ(1u, captured.size());
  if (captured.size() == 1u) {
    CASE_EXPECT_EQ("unclosed_arg", captured[0]);
  }
}
