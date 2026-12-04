"""NEXUS Alpha — cliente Python.

Uso:
    from nexus_client import Nexus

    n = Nexus()
    n.learn("un perro es un animal")
    print(n.ask("¿qué es un perro?"))
    print(n.health())

Si el módulo compilado `nexus_py` está disponible se usa directamente. Si no,
este cliente delega en el binario `nexus_cli` mediante subprocess, de modo que
la API funciona igual en ambos casos.
"""

from __future__ import annotations

import os
import shutil
import subprocess
from dataclasses import dataclass, field
from typing import List, Optional

try:  # pragma: no cover - depende del build
    import nexus_py as _native
except ImportError:  # pragma: no cover
    _native = None


@dataclass
class Health:
    concepts: int
    relations: int
    hypotheses: int
    episodes: int
    contradictions: int
    duplicates: int
    degrading: bool
    average_confidence: float
    summary: str


@dataclass
class LearnResult:
    understood: bool
    note: str
    concepts: List[int] = field(default_factory=list)
    relations: List[int] = field(default_factory=list)
    ambiguity: float = 0.0


class Nexus:
    """Fachada de alto nivel sobre NEXUS Alpha."""

    def __init__(self, config_path: Optional[str] = None, cli_path: Optional[str] = None):
        self._config_path = config_path
        self._cli = cli_path or self._find_cli()
        self._native = None

        if _native is not None:
            self._native = (
                _native.Nexus(_native.Config.from_file(config_path))
                if config_path
                else _native.Nexus()
            )

    # -- infraestructura ---------------------------------------------------

    @staticmethod
    def _find_cli() -> Optional[str]:
        candidates = [
            os.path.join("build", "nexus_cli"),
            os.path.join("build", "nexus_cli.exe"),
            os.path.join("build", "Release", "nexus_cli.exe"),
            os.path.join("build", "Debug", "nexus_cli.exe"),
        ]
        for c in candidates:
            if os.path.isfile(c):
                return c
        return shutil.which("nexus_cli")

    def _run_cli(self, *args: str) -> str:
        if not self._cli:
            raise RuntimeError(
                "nexus_cli no encontrado. Compila el proyecto o pasa cli_path."
            )
        cmd = [self._cli]
        if self._config_path:
            cmd += ["--config", self._config_path]
        cmd += list(args)
        proc = subprocess.run(cmd, capture_output=True, text=True, timeout=120)
        if proc.returncode not in (0, 1):
            raise RuntimeError(f"nexus_cli falló: {proc.stderr.strip()}")
        return proc.stdout.strip()

    @property
    def native_available(self) -> bool:
        return self._native is not None

    # -- API cognitiva -----------------------------------------------------

    def learn(self, text: str) -> LearnResult:
        if self._native is not None:
            r = self._native.learn(text)
            return LearnResult(
                understood=r.understood,
                note=r.note,
                concepts=list(r.concepts),
                relations=list(r.relations),
                ambiguity=r.ambiguity,
            )
        out = self._run_cli("learn", text)
        understood = out.startswith("aprendido")
        return LearnResult(understood=understood, note=out)

    def ask(self, text: str) -> str:
        if self._native is not None:
            return self._native.respond(text).text
        return self._run_cli("ask", text)

    def discover(self, limit: int = 5) -> List[str]:
        if self._native is not None:
            return [h.statement for h in self._native.discover(limit)]
        out = self._run_cli("discover", str(limit))
        return [line.strip() for line in out.splitlines() if line.strip()]

    def health(self) -> Health:
        if self._native is not None:
            summary = self._native.health_summary()
            return Health(
                concepts=self._native.concept_count(),
                relations=self._native.relation_count(),
                hypotheses=0,
                episodes=0,
                contradictions=0,
                duplicates=0,
                degrading="DEGRADACIÓN" in summary,
                average_confidence=0.0,
                summary=summary,
            )
        out = self._run_cli("health")
        return Health(0, 0, 0, 0, 0, 0, "DEGRADACIÓN" in out, 0.0, out)

    def evolve(self) -> str:
        if self._native is not None:
            self._native.evolve()
            return "evolución completada"
        return self._run_cli("evolve")

    def save(self, path: str) -> str:
        if self._native is not None:
            with open(path, "w", encoding="utf-8") as f:
                f.write(self._native.save())
            return f"estado guardado en {path}"
        return self._run_cli("save", path)

    def load(self, path: str) -> str:
        if self._native is not None:
            with open(path, "r", encoding="utf-8") as f:
                ok = self._native.load(f.read())
            return "estado cargado" if ok else "formato inválido"
        return self._run_cli("load", path)


if __name__ == "__main__":
    n = Nexus()
    print(f"nativo: {n.native_available}")
    print(n.learn("un perro es un animal"))
    print(n.ask("¿qué es un perro?"))
    print(n.health().summary)
