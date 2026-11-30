#include "api/status_labels.hpp"
#include <array>

namespace tessera::api {

namespace {

constexpr std::array<StatusLabel, 33> kStatusLabels{{
    {TESSERA_OK, "TESSERA_OK", "Operation completed"},
    {TESSERA_END_OF_TRACE, "TESSERA_END_OF_TRACE", "End of trace"},
    {TESSERA_INVALID_ARGUMENT, "TESSERA_INVALID_ARGUMENT", "Invalid argument"},
    {TESSERA_ABI_INCOMPATIBLE, "TESSERA_ABI_INCOMPATIBLE", "Incompatible ABI"},
    {TESSERA_BUFFER_TOO_SMALL, "TESSERA_BUFFER_TOO_SMALL", "Buffer too small"},
    {TESSERA_INVALID_HANDLE, "TESSERA_INVALID_HANDLE", "Invalid handle"},
    {TESSERA_WRONG_STATE, "TESSERA_WRONG_STATE", "Wrong state"},
    {TESSERA_UNSUPPORTED_CAPABILITY, "TESSERA_UNSUPPORTED_CAPABILITY",
     "Capability not available"},
    {TESSERA_UNKNOWN_CONTENT, "TESSERA_UNKNOWN_CONTENT", "Unknown content"},
    {TESSERA_AMBIGUOUS_CONTENT, "TESSERA_AMBIGUOUS_CONTENT",
     "Ambiguous content"},
    {TESSERA_INVALID_CONTENT, "TESSERA_INVALID_CONTENT", "Invalid content"},
    {TESSERA_IMPLEMENTATION_UNAVAILABLE, "TESSERA_IMPLEMENTATION_UNAVAILABLE",
     "Implementation not available"},
    {TESSERA_STALE_EPOCH, "TESSERA_STALE_EPOCH", "Stale epoch"},
    {TESSERA_INPUT_LATE, "TESSERA_INPUT_LATE", "Late input"},
    {TESSERA_INPUT_OUT_OF_ORDER, "TESSERA_INPUT_OUT_OF_ORDER",
     "Out-of-order input"},
    {TESSERA_INPUT_DUPLICATE, "TESSERA_INPUT_DUPLICATE", "Duplicate input"},
    {TESSERA_INPUT_INCOMPLETE, "TESSERA_INPUT_INCOMPLETE", "Incomplete input"},
    {TESSERA_INPUT_CONTRADICTORY, "TESSERA_INPUT_CONTRADICTORY",
     "Contradictory input"},
    {TESSERA_INVALID_TRACE, "TESSERA_INVALID_TRACE", "Invalid trace"},
    {TESSERA_BUDGET_EXCEEDED, "TESSERA_BUDGET_EXCEEDED", "Budget exceeded"},
    {TESSERA_CONTROL_PENDING, "TESSERA_CONTROL_PENDING", "Transaction pending"},
    {TESSERA_CHECKPOINT_INCOMPATIBLE, "TESSERA_CHECKPOINT_INCOMPATIBLE",
     "Incompatible checkpoint"},
    {TESSERA_CHECKPOINT_INVALID, "TESSERA_CHECKPOINT_INVALID",
     "Invalid checkpoint"},
    {TESSERA_IO_NO_SPACE, "TESSERA_IO_NO_SPACE", "I/O: no space left"},
    {TESSERA_IO_ACCESS_DENIED, "TESSERA_IO_ACCESS_DENIED",
     "I/O: access denied"},
    {TESSERA_IO_PUBLISH_FAILED, "TESSERA_IO_PUBLISH_FAILED",
     "I/O: publish failed"},
    {TESSERA_IO_OTHER, "TESSERA_IO_OTHER", "I/O error"},
    {TESSERA_OUT_OF_MEMORY, "TESSERA_OUT_OF_MEMORY", "Out of memory"},
    {TESSERA_BACKEND_FAILURE, "TESSERA_BACKEND_FAILURE", "Backend failure"},
    {TESSERA_NOT_SUBSCRIBED, "TESSERA_NOT_SUBSCRIBED", "Subscription inactive"},
    {TESSERA_BUSY, "TESSERA_BUSY", "Core busy running a frame"},
    {TESSERA_BIOS_MISSING, "TESSERA_BIOS_MISSING", "BIOS missing"},
    {TESSERA_BIOS_INVALID, "TESSERA_BIOS_INVALID", "Invalid BIOS"},
}};

constexpr std::string_view kUnknownStatusLabel = "Unknown status code";

} // namespace

std::span<const StatusLabel> status_labels() noexcept { return kStatusLabels; }

std::string_view status_label(tessera_status code) noexcept {
  for (const auto &entry : kStatusLabels) {
    if (entry.code == code)
      return entry.label;
  }
  return kUnknownStatusLabel;
}

std::string format_status(const tessera_context_v1 &context) {
  std::string message(status_label(context.code));
  message += " (code=" + std::to_string(context.code) +
             ", phase=" + std::to_string(context.phase) +
             ", os=" + std::to_string(context.os_code) + ")";
  if (context.flags & TESSERA_CONTEXT_CONTROL_CANCELLED)
    message += "; transaction " + std::to_string(context.transaction) +
               " cancelled, cause=" + std::to_string(context.cancel_reason);
  return message;
}

} // namespace tessera::api
