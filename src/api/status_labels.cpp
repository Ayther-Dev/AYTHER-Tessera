#include "api/status_labels.hpp"
#include <array>

namespace tessera::api {

namespace {

constexpr std::array<StatusLabel, 33> kStatusLabels{{
    {TESSERA_OK, "TESSERA_OK", "Operación completada"},
    {TESSERA_END_OF_TRACE, "TESSERA_END_OF_TRACE", "Fin de traza"},
    {TESSERA_INVALID_ARGUMENT, "TESSERA_INVALID_ARGUMENT",
     "Argumento inválido"},
    {TESSERA_ABI_INCOMPATIBLE, "TESSERA_ABI_INCOMPATIBLE", "ABI incompatible"},
    {TESSERA_BUFFER_TOO_SMALL, "TESSERA_BUFFER_TOO_SMALL",
     "Buffer insuficiente"},
    {TESSERA_INVALID_HANDLE, "TESSERA_INVALID_HANDLE",
     "Identificador inválido"},
    {TESSERA_WRONG_STATE, "TESSERA_WRONG_STATE", "Estado incorrecto"},
    {TESSERA_UNSUPPORTED_CAPABILITY, "TESSERA_UNSUPPORTED_CAPABILITY",
     "Capacidad no disponible"},
    {TESSERA_UNKNOWN_CONTENT, "TESSERA_UNKNOWN_CONTENT",
     "Contenido desconocido"},
    {TESSERA_AMBIGUOUS_CONTENT, "TESSERA_AMBIGUOUS_CONTENT",
     "Contenido ambiguo"},
    {TESSERA_INVALID_CONTENT, "TESSERA_INVALID_CONTENT", "Contenido inválido"},
    {TESSERA_IMPLEMENTATION_UNAVAILABLE, "TESSERA_IMPLEMENTATION_UNAVAILABLE",
     "Implementación no disponible"},
    {TESSERA_STALE_EPOCH, "TESSERA_STALE_EPOCH", "Época obsoleta"},
    {TESSERA_INPUT_LATE, "TESSERA_INPUT_LATE", "Entrada tardía"},
    {TESSERA_INPUT_OUT_OF_ORDER, "TESSERA_INPUT_OUT_OF_ORDER",
     "Entrada fuera de orden"},
    {TESSERA_INPUT_DUPLICATE, "TESSERA_INPUT_DUPLICATE", "Entrada duplicada"},
    {TESSERA_INPUT_INCOMPLETE, "TESSERA_INPUT_INCOMPLETE",
     "Entrada incompleta"},
    {TESSERA_INPUT_CONTRADICTORY, "TESSERA_INPUT_CONTRADICTORY",
     "Entrada contradictoria"},
    {TESSERA_INVALID_TRACE, "TESSERA_INVALID_TRACE", "Traza inválida"},
    {TESSERA_BUDGET_EXCEEDED, "TESSERA_BUDGET_EXCEEDED", "Presupuesto agotado"},
    {TESSERA_CONTROL_PENDING, "TESSERA_CONTROL_PENDING",
     "Transacción pendiente"},
    {TESSERA_CHECKPOINT_INCOMPATIBLE, "TESSERA_CHECKPOINT_INCOMPATIBLE",
     "Checkpoint incompatible"},
    {TESSERA_CHECKPOINT_INVALID, "TESSERA_CHECKPOINT_INVALID",
     "Checkpoint inválido"},
    {TESSERA_IO_NO_SPACE, "TESSERA_IO_NO_SPACE", "E/S sin espacio"},
    {TESSERA_IO_ACCESS_DENIED, "TESSERA_IO_ACCESS_DENIED",
     "E/S acceso denegado"},
    {TESSERA_IO_PUBLISH_FAILED, "TESSERA_IO_PUBLISH_FAILED",
     "E/S publicación fallida"},
    {TESSERA_IO_OTHER, "TESSERA_IO_OTHER", "Error de E/S"},
    {TESSERA_OUT_OF_MEMORY, "TESSERA_OUT_OF_MEMORY", "Memoria insuficiente"},
    {TESSERA_BACKEND_FAILURE, "TESSERA_BACKEND_FAILURE", "Fallo del backend"},
    {TESSERA_NOT_SUBSCRIBED, "TESSERA_NOT_SUBSCRIBED", "Suscripción inactiva"},
    {TESSERA_BUSY, "TESSERA_BUSY", "Núcleo ocupado ejecutando un frame"},
    {TESSERA_BIOS_MISSING, "TESSERA_BIOS_MISSING", "Falta la BIOS"},
    {TESSERA_BIOS_INVALID, "TESSERA_BIOS_INVALID", "BIOS no válida"},
}};

constexpr std::string_view kUnknownStatusLabel = "Código de estado desconocido";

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
    message += "; transacción " + std::to_string(context.transaction) +
               " cancelada, causa=" + std::to_string(context.cancel_reason);
  return message;
}

} // namespace tessera::api
