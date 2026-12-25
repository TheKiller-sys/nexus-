#include <iostream>

#include "core/nexus.hpp"
#include "evaluation/aetherlang.hpp"
#include "evaluation/benchmark.hpp"

int main() {
    using namespace nexus::evaluation;
    using namespace nexus;

    // 1. Nested-block AetherLang tasks.
    std::cout << "=== nested aetherlang ===\n";
    {
        AetherLangInterpreter interp;
        for (const auto& t : aetherlang_battery()) {
            if (t.id != "e06" && t.id != "e08") continue;
            Nexus n;
            n.learn_grammar("aetherlang",
                            "print | statement | print <expr> | output | imprimir,print,mostrar\n"
                            "let | statement | let <name> = <expr> | binding | let,variable,asignar\n"
                            "if | statement | if <cond> { <block> } else { <block> } | conditional | si,if,condicional\n"
                            "repeat | statement | repeat <count> { <block> } | loop | repetir,repeat,bucle\n");
            const auto g = n.generate_code(t.input, domain::Competence::Control, "aetherlang", {});
            const std::string code = g.ok ? g.best.code : std::string("<") + g.reason + ">";
            const auto run = interp.run(code);
            std::cout << "[" << t.id << "] intent=[" << t.input << "]\n"
                      << "  code=[" << code << "]\n"
                      << "  ok=" << (run.ok ? "true" : "false");
            if (!run.ok) std::cout << " error=[" << run.error << "]";
            std::cout << " expect=[" << t.verifier_spec << "]\n";
        }
    }

    // 2. "no" tasks: what does respond return and what are the seeds?
    std::cout << "\n=== no tasks trace ===\n";
    {
        for (const char* q : {"es un quark un animal", "es el quark un animal"}) {
            Nexus n;
            const auto r = n.respond(q);
            std::cout << "[" << q << "]\n  text=[" << r.text << "]"
                      << " shape=" << to_string(r.shape)
                      << " epistemic=" << to_string(r.thought.epistemic) << "\n";
            for (const auto& tr : r.trace) std::cout << "  trace: " << tr << "\n";
        }
    }

    // 3. b09: "que causa la lluvia".
    std::cout << "\n=== b09 trace ===\n";
    {
        Nexus n;
        (void)n.respond("la lluvia causa suelo mojado");
        const auto r = n.respond("que causa la lluvia");
        std::cout << "text=[" << r.text << "] shape=" << to_string(r.shape)
                  << " epistemic=" << to_string(r.thought.epistemic) << "\n";
        for (const auto& tr : r.trace) std::cout << "  trace: " << tr << "\n";
    }

    return 0;
}
