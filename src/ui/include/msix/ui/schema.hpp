// MSix UI — JSON Schema subset for validating bridge request parameters.
//
// Supported keywords (JSON Schema 2020-12 semantics):
//   type (string or array of strings; "integer" means a number with no fraction),
//   enum, const, properties, required, additionalProperties (bool or schema),
//   items (schema), minItems, maxItems, minLength, maxLength (in Unicode code points),
//   minimum, maximum, exclusiveMinimum, exclusiveMaximum, description, title.
// Any other keyword is rejected when the schema is compiled, so a typo in a host
// application's schema fails at registration instead of silently accepting input.
// `pattern` is deliberately unsupported: a backtracking regex on untrusted input is a
// denial-of-service risk; validate formats in the handler instead.
#pragma once

#include "msix/ui/export.hpp"
#include "msix/ui/json.hpp"
#include "msix/ui/result.hpp"

#include <memory>
#include <string>

namespace msix::ui {

/// A validation failure: JSON Pointer to the offending value and a reason.
struct SchemaViolation {
    std::string path;    ///< e.g. "/items/2/price" ("" is the root).
    std::string message; ///< e.g. "must be >= 0".
};

class Schema {
public:
    virtual ~Schema() = default;
    /// True when `value` is valid; otherwise false, with the first violation in `violation`.
    virtual bool validate(const json::Value& value, SchemaViolation* violation = nullptr) const = 0;
    /// The schema document it was compiled from.
    virtual const json::Value& document() const noexcept = 0;

    /// Compiles a schema document. Errc::invalid_argument names the bad keyword.
    static MSIX_UI_API Result<std::shared_ptr<const Schema>> compile(const json::Value& document);
    /// Convenience: parse JSON text, then compile.
    static MSIX_UI_API Result<std::shared_ptr<const Schema>> compile_text(std::string_view json_text);
};

using SchemaPtr = std::shared_ptr<const Schema>;

} // namespace msix::ui
