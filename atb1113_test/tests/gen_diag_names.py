"""Standalone display-label generator using the self-contained library schema."""
import importlib.util
from pathlib import Path
import sys

lib = Path(__file__).resolve().parents[2] / 'lib/atb1113'
spec = importlib.util.spec_from_file_location('atb_generate_diag', lib / 'generate_diag.py')
generator = importlib.util.module_from_spec(spec)
spec.loader.exec_module(generator)


def generate(source, destination):
    generator.generate_names(source, destination)


if __name__ == '__main__':
    generate(*sys.argv[1:])
