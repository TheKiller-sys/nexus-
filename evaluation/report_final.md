# NEXUS — Informe de evaluacion

- Fecha (epoch ms): `1796513440654`
- Nivel global: **0** (sin capacidad medida)
- Precision global: **91.8%**

## Dimensiones

| Dimension | Tareas | Aciertos | Precision | Nivel | Evidencia |
|---|---|---|---|---|---|
| abduction | 1 | 1 | 100% | 5 | cognition |
| abstraction | 1 | 1 | 100% | 5 | cognition |
| adaptability | 1 | 1 | 100% | 5 | autonomy |
| aetherlang_compose | 2 | 2 | 100% | 5 | aetherlang |
| aetherlang_condition | 2 | 2 | 100% | 5 | aetherlang |
| aetherlang_core | 2 | 2 | 100% | 5 | aetherlang |
| aetherlang_loop | 1 | 1 | 100% | 5 | aetherlang |
| aetherlang_reserved | 3 | 3 | 100% | 5 | aetherlang |
| architecture | 4 | 4 | 100% | 5 | architecture |
| causality | 3 | 3 | 100% | 5 | baseline |
| code_dependencies | 1 | 0 | 0% | 0 | code_comprehension |
| code_responsibility | 1 | 0 | 0% | 0 | code_comprehension |
| code_structure | 1 | 0 | 0% | 0 | code_comprehension |
| code_symbols | 3 | 0 | 0% | 0 | code_comprehension |
| comprehension | 5 | 5 | 100% | 5 | baseline |
| deduction | 4 | 4 | 100% | 5 | baseline |
| diagnosis | 4 | 4 | 100% | 5 | diagnosis |
| false_positive | 6 | 5 | 83.3% | 4 | false_positive |
| generalization | 1 | 1 | 100% | 5 | cognition |
| generalization_limited | 1 | 1 | 100% | 5 | learning |
| generalization_scope | 2 | 2 | 100% | 5 | generalization |
| hierarchical_abstraction | 2 | 2 | 100% | 5 | generalization |
| incremental | 1 | 1 | 100% | 5 | learning |
| induction | 2 | 2 | 100% | 5 | baseline |
| invariants | 2 | 2 | 100% | 5 | generalization |
| language | 2 | 2 | 100% | 5 | baseline |
| learning | 2 | 2 | 100% | 5 | baseline |
| learning_from_zero | 1 | 1 | 100% | 5 | learning |
| metacognition | 2 | 2 | 100% | 5 | baseline |
| planning | 4 | 4 | 100% | 5 | planning |
| prediction | 1 | 1 | 100% | 5 | baseline |
| representation | 3 | 3 | 100% | 5 | baseline |
| retention | 1 | 1 | 100% | 5 | learning |
| self_correction | 1 | 1 | 100% | 5 | autonomy |
| stability | 1 | 1 | 100% | 5 | baseline |
| synthesis | 5 | 5 | 100% | 5 | synthesis |
| transfer | 3 | 3 | 100% | 5 | learning |
| uncertainty | 3 | 3 | 100% | 5 | baseline |
| unknown_problems | 1 | 1 | 100% | 5 | autonomy |

## Baterias

| Bateria | Tareas | Aciertos | Precision |
|---|---|---|---|
| baseline | 20 | 20 | 100% |
| cognition | 10 | 10 | 100% |
| learning | 5 | 5 | 100% |
| autonomy | 4 | 4 | 100% |
| aetherlang | 10 | 10 | 100% |
| generalization | 8 | 8 | 100% |
| code_comprehension | 6 | 0 | 0% |
| architecture | 4 | 4 | 100% |
| diagnosis | 4 | 4 | 100% |
| planning | 4 | 4 | 100% |
| synthesis | 5 | 5 | 100% |
| false_positive | 6 | 5 | 83.3% |

## Estabilidad

```
NEXUS stability report
Timings:
  respond(assertion): mean 0.101515 ms, max 0.1998 ms over 100 reps
  respond(question): mean 0.040036 ms, max 0.1031 ms over 100 reps
Scaling (query cost vs knowledge size):
  109 concepts / 309 relations: 0.06842 ms per query
  509 concepts / 1509 relations: 0.05199 ms per query
  1009 concepts / 3009 relations: 0.082245 ms per query
  2009 concepts / 6009 relations: 0.13622 ms per query
Save/load round trip: OK
  concepts 11 -> 19, relations 17 -> 24
  answer preserved: yes
  before: [Entendido: perro ser vivo. He guardado 1 relación nueva.]
  after:  [Entendido: perro ser vivo. He guardado 1 relación nueva.]
Reproducibility: OK
  differing turns: 0 of 6
```
