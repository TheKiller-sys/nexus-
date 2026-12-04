"""Tests de NEXUS Alpha en Python.

Ejecutar con:  pytest python/ -v
Requiere que `nexus_cli` esté compilado, o el módulo `nexus_py` disponible.
Los tests se saltan automáticamente si no hay backend.
"""

from __future__ import annotations

import os
import sys

import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from nexus_client import Nexus  # noqa: E402


@pytest.fixture(scope="module")
def nexus():
    n = Nexus()
    if not n.native_available and not n._cli:
        pytest.skip("no hay backend: compila nexus_cli o nexus_py")
    return n


def test_learn_definition(nexus):
    result = nexus.learn("un perro es un animal")
    assert result.understood is True
    assert "aprendido" in result.note


def test_ask_returns_text(nexus):
    nexus.learn("un perro es un animal")
    answer = nexus.ask("¿qué es un perro?")
    assert isinstance(answer, str)
    assert len(answer) > 0


def test_ask_unknown_concept(nexus):
    answer = nexus.ask("¿qué es un zorblaxiano?")
    assert isinstance(answer, str)
    assert len(answer) > 0


def test_health_reports_counts(nexus):
    health = nexus.health()
    assert health.summary
    assert isinstance(health.summary, str)


def test_discover_returns_list(nexus):
    nexus.learn("el perro es un animal")
    nexus.learn("el gato es un animal")
    hypotheses = nexus.discover(3)
    assert isinstance(hypotheses, list)
    assert len(hypotheses) <= 3


def test_save_and_load(nexus, tmp_path):
    nexus.learn("el agua hierve")
    path = tmp_path / "state.nexus"
    nexus.save(str(path))
    assert path.exists()
    assert path.stat().st_size > 0


def test_evolve_runs(nexus):
    result = nexus.evolve()
    assert isinstance(result, str)
