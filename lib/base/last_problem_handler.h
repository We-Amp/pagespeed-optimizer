// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#ifndef PAGESPEED_LIB_BASE_LAST_PROBLEM_HANDLER_H_
#define PAGESPEED_LIB_BASE_LAST_PROBLEM_HANDLER_H_

#include <cstdarg>
#include <string>

#include "lib/base/message_handler.h"

namespace pagespeed {

// Keeps the last warning or error it is given.  Passed to an operation that
// returns only an error code, it holds the detail that belongs to the code.
class LastProblemHandler final : public MessageHandler {
 public:
  LastProblemHandler() { SetMinLogLevel(LogLevel::kWarning); }

  void Message(MessageType type, const char* format, ...) override {
    va_list args;
    va_start(args, format);
    MessageV(type, format, args);
    va_end(args);
  }

  // Empty when there was none.
  const std::string& last() const { return last_; }

 protected:
  void MessageV(MessageType type, const char* format, va_list args) override {
    if (MessageTypeToLogLevel(type) < min_log_level()) return;
    last_ = FormatMessage(format, args);
  }

 private:
  std::string last_;
};

}  // namespace pagespeed

#endif  // PAGESPEED_LIB_BASE_LAST_PROBLEM_HANDLER_H_
