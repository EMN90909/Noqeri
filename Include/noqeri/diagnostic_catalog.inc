// GENERATED FROM Compiler/selfhost/diagnostic_catalog.noqeri by scripts/sync_diagnostic_catalog.py.
// Do not edit by hand; update Compiler/selfhost/diagnostic_catalog.noqeri and re-run the sync script.

struct DiagnosticCatalogEntry {
    std::string_view code;
    std::string_view severity;
    std::string_view phase;
    std::string_view title;
    std::string_view message;
    std::string_view help;
};

inline constexpr std::string_view kDiagnosticFallbackTitle = "diagnostic_code";
inline constexpr std::string_view kDiagnosticFallbackMessage = "See compiler output and Agent/diagnostics.json for code details.";
inline constexpr std::string_view kDiagnosticFallbackHelp = "Review the highlighted expression and the expected syntax/type; compare it with the matching example in Doc/LANGUAGE_REFERENCE.md.";

inline constexpr DiagnosticCatalogEntry kDiagnosticCatalog[] = {
    {"NQR-L1001", "error", "lexer", "unterminated_string", "String literal reached EOF without closing quote", "Add a closing double quote (\\\") to the string."},
    {"NQR-L1002", "error", "lexer", "unterminated_comment", "Block comment reached EOF without */", "Close the comment with */."},
    {"NQR-L1003", "error", "lexer", "invalid_hex_literal", "Hexadecimal prefix 0x requires at least one hex digit", "Write at least one hexadecimal digit after 0x, for example 0xFF."},
    {"NQR-P2001", "error", "parser", "nqr_p2001", "Write a value or expression here, such as 42, name, or add(1, 2).", "Write a value or expression here, such as 42, name, or add(1, 2)."},
    {"NQR-P2000", "error", "parser", "syntax_expected_token", "Parser expected a specific delimiter or token", "Check the preceding punctuation or closing bracket."},
    {"NQR-T3000", "error", "typeck", "unknown_type", "Referenced type name is not declared", "Use a built-in type (int, float, bool, string) or declare a record type."},
    {"NQR-T3002", "error", "typeck", "nqr_t3002", "Declare this name with let or const before using it, or check the spelling.", "Declare this name with let or const before using it, or check the spelling."},
    {"NQR-T3011", "error", "typeck", "nqr_t3011", "Check the function name, or declare a function with that name.", "Check the function name, or declare a function with that name."},
    {"NQR-T3004", "error", "typeck", "nqr_t3004", "Use a boolean expression, for example count > 0 or ready == true.", "Use a boolean expression, for example count > 0 or ready == true."},
    {"NQR-T3005", "error", "typeck", "nqr_t3005", "Return a value matching the function's declared return type.", "Return a value matching the function's declared return type."},
    {"NQR-T3012", "error", "typeck", "nqr_t3012", "Pass the number of arguments declared in the function signature.", "Pass the number of arguments declared in the function signature."},
    {"NQR-T3013", "error", "typeck", "nqr_t3013", "Pass a value of the expected type or convert it explicitly with as.", "Pass a value of the expected type or convert it explicitly with as."},
    {"NQR-T3014", "error", "typeck", "nqr_t3014", "Use let instead of const if this binding must change.", "Use let instead of const if this binding must change."},
    {"NQR-L1000", "error", "lexer", "nqr_l1000", "Remove this character or replace it with an operator or punctuation supported by Noqeri.", "Remove this character or replace it with an operator or punctuation supported by Noqeri."},
    {"NQR-P2004", "error", "parser", "nqr_p2004", "Assign to a declared variable or writable field, for example score = 10.", "Assign to a declared variable or writable field, for example score = 10."},
    {"NQR-P2010", "error", "parser", "nqr_p2010", "Only functions can be exported or external: export function name(...): Type { ... }.", "Only functions can be exported or external: export function name(...): Type { ... }."},
    {"NQR-P2011", "error", "parser", "nqr_p2011", "Initialize the variable (let count = 0) or state its type (let count: int).", "Initialize the variable (let count = 0) or state its type (let count: int)."},
    {"NQR-P2012", "error", "parser", "nqr_p2012", "Initialize const immediately, for example const limit = 10.", "Initialize const immediately, for example const limit = 10."},
    {"NQR-P2021", "error", "parser", "nqr_p2021", "Write function square(x: int) = x * x or annotate the return explicitly.", "Write function square(x: int) = x * x or annotate the return explicitly."},
    {"NQR-P2022", "error", "parser", "nqr_p2022", "Use for item in values { ... } with an array or slice.", "Use for item in values { ... } with an array or slice."},
    {"NQR-T3001", "error", "typeck", "assignment_type_mismatch", "Value type cannot be implicitly assigned to target type", "Change the initializer to match the declared type; use an explicit as cast for deliberate numeric conversions."},
    {"NQR-T3003", "error", "typeck", "nqr_t3003", "Rename one declaration or move it into a different scope.", "Rename one declaration or move it into a different scope."},
    {"NQR-T3006", "error", "typeck", "nqr_t3006", "Use numeric operands for arithmetic and bool for logical operators.", "Use numeric operands for arithmetic and bool for logical operators."},
    {"NQR-T3007", "error", "typeck", "nqr_t3007", "Replace the operand with int or float, or convert it explicitly.", "Replace the operand with int or float, or convert it explicitly."},
    {"NQR-T3010", "error", "typeck", "nqr_t3010", "Call a named function, such as print(value), instead of calling this expression.", "Call a named function, such as print(value), instead of calling this expression."},
    {"NQR-T3021", "error", "typeck", "nqr_t3021", "Remove the duplicate declaration or make its parameter and return types match the forward declaration.", "Remove the duplicate declaration or make its parameter and return types match the forward declaration."},
    {"NQR-T3024", "error", "typeck", "nqr_t3024", "Check the field spelling and the record declaration.", "Check the field spelling and the record declaration."},
    {"NQR-T3025", "error", "typeck", "nqr_t3025", "Use an integer index, for example values[0].", "Use an integer index, for example values[0]."},
    {"NQR-T3026", "error", "typeck", "nqr_t3026", "Index an array or slice with [index], or use a record field with .name.", "Index an array or slice with [index], or use a record field with .name."},
    {"NQR-T3034", "error", "typeck", "nqr_t3034", "Start with a nonempty collection such as [1, 2], or give the empty array an explicit type.", "Start with a nonempty collection such as [1, 2], or give the empty array an explicit type."},
    {"NQR-T3035", "error", "typeck", "nqr_t3035", "Use compatible element types such as [1, 2, 3] rather than mixing numbers and strings.", "Use compatible element types such as [1, 2, 3] rather than mixing numbers and strings."},
    {"NQR-T3057", "error", "typeck", "nqr_t3057", "Move break inside a repeat, while or for loop.", "Move break inside a repeat, while or for loop."},
    {"NQR-T3058", "error", "typeck", "nqr_t3058", "Move continue inside a repeat, while or for loop.", "Move continue inside a repeat, while or for loop."},
    {"NQR-M6000", "error", "modules", "nqr_m6000", "Use import \\\"./helper.noqeri\\\" for local files or import \\\"std/list\\\" for the standard library.", "Use import \\\"./helper.noqeri\\\" for local files or import \\\"std/list\\\" for the standard library."},
    {"NQR-M6002", "error", "modules", "nqr_m6002", "Use import \\\"./helper.noqeri\\\" for local files or import \\\"std/list\\\" for the standard library.", "Use import \\\"./helper.noqeri\\\" for local files or import \\\"std/list\\\" for the standard library."},
    {"NQR-T3060", "error", "typeck", "nqr_t3060", "Add a return annotation, for example function answer(): int { return 42 }.", "Add a return annotation, for example function answer(): int { return 42 }."},
    {"NQR-T3061", "error", "typeck", "nqr_t3061", "Add a return annotation, for example function answer(): int { return 42 }.", "Add a return annotation, for example function answer(): int { return 42 }."},
    {"NQR-A4201", "error", "alias", "conflicting_alias_mutation", "Cannot mutate storage while a live shared borrow overlaps", "Finish the last read before mutating; otherwise use .clone()/.copy(), move data into a Leash arena, or pass owned data by value."},
    {"NQR-L4101", "error", "borrowck", "escaping_local_borrow", "Reference borrowed from function-local storage cannot return", "Use caller-owned storage, make an explicit .clone()/.copy(), or place the allocation in a Leash arena whose lifetime covers the result."},
    {"NQR-L4106", "error", "borrowck", "nqr_l4106", "Use caller-owned storage, make an explicit .clone()/.copy(), or place the allocation in a Leash arena whose lifetime covers the result.", "Use caller-owned storage, make an explicit .clone()/.copy(), or place the allocation in a Leash arena whose lifetime covers the result."},
    {"NQR-L4108", "error", "borrowck", "nqr_l4108", "Use caller-owned storage, make an explicit .clone()/.copy(), or place the allocation in a Leash arena whose lifetime covers the result.", "Use caller-owned storage, make an explicit .clone()/.copy(), or place the allocation in a Leash arena whose lifetime covers the result."},
    {"NQR-L4102", "error", "borrowck", "nqr_l4102", "Keep the owner alive, use an explicit .clone()/.copy(), or rebind the value to caller-owned storage.", "Keep the owner alive, use an explicit .clone()/.copy(), or rebind the value to caller-owned storage."},
    {"NQR-L4107", "error", "borrowck", "nqr_l4107", "Keep the owner alive, use an explicit .clone()/.copy(), or rebind the value to caller-owned storage.", "Keep the owner alive, use an explicit .clone()/.copy(), or rebind the value to caller-owned storage."},
    {"NQR-P2040", "error", "parser", "invalid_align_attribute", "@align attribute requires positive power-of-two bytes", "Use e.g. @align(16) or @align(64)"},
    {"NQR-P2042", "error", "parser", "missing_then_in_conditional", "Conditional expression if ... then ... else requires 'then'", "Write 'if cond then a else b'"},
    {"NQR-P2043", "error", "parser", "invalid_repeat_count", "Fixed repeat array [val; N] requires 1..65536 count", "Supply a constant positive integer count"},
    {"NQR-T3130", "error", "typeck", "conditional_branch_mismatch", "'if ... then ... else ...' branches have incompatible types", "Make both branches produce compatible types"},
    {"NQR-T3131", "error", "typeck", "invalid_comprehension_source", "Comprehension requires array, slice, or list source", "Supply [T; N], [N]T, []T, or list<T>"},
    {"NQR-T3132", "error", "typeck", "immutable_reference_mutation", "Cannot mutate through immutable checked reference &T", "Use '&mut T' for mutable borrowed targets"},
    {"NQR-S3100", "error", "safety", "unsafe_required", "Raw pointer, extern, atomic, or asm operation needs unsafe", "Wrap only the raw operation in unsafe { ... }"},
    {"NQR-S6101", "error", "safety", "noalloc_violation", "@noalloc function allocates or calls an allocating helper", "Remove list/comprehension/heap allocation from @noalloc call path"},
    {"NQR-S6102", "error", "safety", "noblock_violation", "@noblock function calls a blocking primitive", "Remove blocking wait/sleep/lock calls from @noblock call path"},
    {"NQR-C0004", "error", "driver", "unknown_cli_flag", "Unsupported command-line flag passed to noqeri", "Run `noqeri --help` or `noqeri check <file>` with supported flags."},
    {"NQR-K5200", "error", "codegen", "invalid_llvm_output_path", "LLVM AOT output path is missing or its directory cannot be created", "Provide a valid executable, object, assembly, or LLVM IR output path."},
    {"NQR-K5204", "error", "codegen", "direct_llvm_unsupported_op", "Direct LLVM scalar lowering encountered an unsupported NIR operation", "Use valid scalar/pointer/atomic constructs or run selfhost `noqeri build-exe --backend=llvm`."},
    {"NQR-K5205", "error", "codegen", "llvm_ir_write_failed", "Could not write generated LLVM IR file to disk", "Check output directory permissions and available disk space."},
    {"NQR-K5206", "error", "codegen", "etch_unspecialized_generic", "Etch received an unspecialized generic function", "Ensure generic monomorphization specializes every called generic before codegen."},
    {"NQR-K5207", "error", "codegen", "etch_conflicting_instantiations", "Conflicting Etch instantiations detected for the same symbol", "Ensure generic instantiations resolve to distinct concrete signatures."},
    {"NQR-K5208", "error", "codegen", "unsupported_etch_isa", "Selected Etch ISA is not supported by this host", "Select --isa=generic or a host-supported profile."},
    {"NQR-K5210", "error", "codegen", "llvm_toolchain_launch_failed", "LLVM toolchain executable could not be launched", "Install clang/llvm tools or verify PATH configuration."},
    {"NQR-K5211", "error", "codegen", "llvm_rejected_native_source", "LLVM rejected the generated native source", "Inspect the generated IR/C input or report a backend lowering bug."},
    {"NQR-C8201", "error", "codegen", "cuda_c11_retired", "CUDA C11 bridge has been retired from the C++ host", "Use native GPU WGSL/Spark or selfhost compute targets."},
    {"NQR-ROC1002", "error", "continuity", "roc_contract_violation", "Resource or Operational Contract (ROC) capability violation", "Declare the required capability in @roc(caps=...) or remove the restricted effect."},
    {"NQR-LSE1003", "error", "continuity", "lse_evolution_violation", "Live State Evolution (LSE) schema compatibility violation", "Preserve safe widening/defaults or provide an explicit @lse(migrate=true) migration."},
    {"NQR-TIB1004", "error", "continuity", "tib_boundary_violation", "Typed Interop Boundary (TIB) foreign ABI or ownership violation", "Annotate extern functions with @abi(\"C\") and explicit @tib(own=...) ownership."}
};

inline std::string normalizeDiagnosticCode(std::string code) {
    if (code.rfind("NOE-", 0) == 0 || code.rfind("RIC-", 0) == 0) {
        code.replace(0, 4, "NQR-");
    }
    return code;
}

inline const DiagnosticCatalogEntry* findDiagnosticCatalogEntry(std::string_view rawCode) {
    std::string norm;
    if (rawCode.rfind("NOE-", 0) == 0 || rawCode.rfind("RIC-", 0) == 0) {
        norm = "NQR-";
        norm.append(rawCode.substr(4));
        rawCode = norm;
    }
    for (const auto& entry : kDiagnosticCatalog) {
        if (entry.code == rawCode) return &entry;
    }
    return nullptr;
}
