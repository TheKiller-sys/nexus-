#pragma once

#include "infrastructure/config.hpp"

#include <optional>
#include <string>
#include <vector>

namespace nexus {

/// Symbol kinds in the intermediate representation. Deliberately language
/// agnostic: a Python `def`, a C++ function and a JS `function` all become
/// `SymbolKind::Function`.
enum class SymbolKind {
    Variable,
    Constant,
    Parameter,
    Function,
    Method,
    Class,
    Interface,
    Module,
    Import,
    Type,
    Unknown,
};

[[nodiscard]] const char* to_string(SymbolKind k) noexcept;

/// One symbol in the program IR.
struct IRSymbol {
    std::string name;
    SymbolKind kind{SymbolKind::Unknown};
    std::string declared_type;   ///< empty when the language has no static types
    std::string scope;           ///< enclosing function/class/module name
    std::size_t line{0};
    bool exported{false};
};

/// A control-flow construct. The IR keeps the shape, not the syntax: a `for`
/// in Python and a `for` in C++ both become `FlowKind::Loop`.
enum class FlowKind {
    Conditional,
    Loop,
    Recursion,
    Exception,
    Return,
    Unknown,
};

struct IRFlow {
    FlowKind kind{FlowKind::Unknown};
    std::string condition;   ///< free-form predicate text, may be empty
    std::string enclosing;   ///< enclosing symbol name
    std::size_t line{0};
};

/// A dependency edge between two components of the program.
struct IRDependency {
    std::string from;   ///< importer / caller
    std::string to;     ///< imported module / callee
    std::string kind;   ///< "import", "call", "inherit"
    std::size_t line{0};
};

/// A contract: what a component promises. Preconditions and postconditions are
/// free-form because the IR does not attempt to parse assertions.
struct IRContract {
    std::string component;
    std::string responsibility;
    std::vector<std::string> inputs;
    std::vector<std::string> outputs;
    std::vector<std::string> preconditions;
    std::vector<std::string> postconditions;
};

/// The intermediate representation of a program (§4.2). Every adapter produces
/// one of these; every downstream engine consumes it. No engine outside the
/// adapters should ever look at raw source.
struct ProgramIR {
    std::string language;
    std::string source_name;
    std::vector<IRSymbol> symbols;
    std::vector<IRFlow> flows;
    std::vector<IRDependency> dependencies;
    std::vector<IRContract> contracts;

    [[nodiscard]] std::size_t symbol_count() const noexcept { return symbols.size(); }
    [[nodiscard]] const IRSymbol* find_symbol(const std::string& name) const;
    [[nodiscard]] std::vector<const IRSymbol*> symbols_of(SymbolKind kind) const;
};

/// Structural comprehension of one component (§4.4). This is the answer to
/// "what does this piece of code actually do", derived from the IR and not
/// from keyword matching.
struct ComponentUnderstanding {
    std::string name;
    std::string responsibility;
    std::vector<std::string> inputs;
    std::vector<std::string> outputs;
    std::vector<std::string> operations;
    std::vector<std::string> dependencies;
    std::vector<std::string> conditions;
    std::vector<std::string> effects;
    std::vector<std::string> contracts;
    double confidence{0.5};
};

/// Base contract for a language adapter (§4.3). Each concrete adapter parses
/// one language into IR. Adding a language means adding an adapter, never
/// touching the cognitive core.
class LanguageAdapter {
public:
    virtual ~LanguageAdapter() = default;

    [[nodiscard]] virtual const char* language() const noexcept = 0;
    [[nodiscard]] virtual bool can_parse(const std::string& source_name) const = 0;
    [[nodiscard]] virtual ProgramIR parse(const std::string& source,
                                          const std::string& source_name) const = 0;
    [[nodiscard]] virtual bool validate_syntax(const std::string& source) const = 0;
};

/// Python adapter: indentation-based blocks, `def`, `class`, `import`.
class PythonAdapter final : public LanguageAdapter {
public:
    [[nodiscard]] const char* language() const noexcept override { return "python"; }
    [[nodiscard]] bool can_parse(const std::string& source_name) const override;
    [[nodiscard]] ProgramIR parse(const std::string& source,
                                  const std::string& source_name) const override;
    [[nodiscard]] bool validate_syntax(const std::string& source) const override;
};

/// C++ adapter: brace-delimited blocks, functions, classes, `#include`.
class CppAdapter final : public LanguageAdapter {
public:
    [[nodiscard]] const char* language() const noexcept override { return "cpp"; }
    [[nodiscard]] bool can_parse(const std::string& source_name) const override;
    [[nodiscard]] ProgramIR parse(const std::string& source,
                                  const std::string& source_name) const override;
    [[nodiscard]] bool validate_syntax(const std::string& source) const override;
};

/// JavaScript/TypeScript adapter: `function`, arrow functions, `import`.
class JavaScriptAdapter final : public LanguageAdapter {
public:
    [[nodiscard]] const char* language() const noexcept override { return "javascript"; }
    [[nodiscard]] bool can_parse(const std::string& source_name) const override;
    [[nodiscard]] ProgramIR parse(const std::string& source,
                                  const std::string& source_name) const override;
    [[nodiscard]] bool validate_syntax(const std::string& source) const override;
};

/// Semantic programming engine (§4). Holds the adapters, produces IR and
/// derives structural understanding from it.
class SemanticProgrammingEngine {
public:
    explicit SemanticProgrammingEngine(Config config = default_config());

    /// Picks the adapter by extension and parses. Returns nullopt when no
    /// adapter claims the file.
    [[nodiscard]] std::optional<ProgramIR> parse(const std::string& source,
                                                 const std::string& source_name) const;

    /// Parses with an explicitly named language.
    [[nodiscard]] std::optional<ProgramIR> parse_as(const std::string& language,
                                                    const std::string& source,
                                                    const std::string& source_name) const;

    /// Derives structural understanding of every named component in the IR.
    [[nodiscard]] std::vector<ComponentUnderstanding> comprehend(const ProgramIR& ir) const;

    /// Understanding of a single component by name.
    [[nodiscard]] std::optional<ComponentUnderstanding> comprehend_component(
        const ProgramIR& ir, const std::string& name) const;

    /// Lists the languages this engine can handle.
    [[nodiscard]] std::vector<std::string> supported_languages() const;

private:
    Config config_;
    PythonAdapter python_;
    CppAdapter cpp_;
    JavaScriptAdapter js_;
};

}  // namespace nexus
