"""Generate public indices and optional display names from the local wire schema."""
import json
import pathlib
import re
import sys


def pages(source):
    text = pathlib.Path(source).read_text()
    result = []
    for page in range(5):
        body = re.search(r'enum puppy_diag_page'+str(page)+r'\s*\{(.*?)\};', text, re.S).group(1)
        names = re.findall(r'\bD'+str(page)+r'_[A-Z0-9_]+\b', body)
        assert names and names[-1] == f'D{page}_COUNT'
        assert 0 < len(names) - 1 <= 63
        result.append(names)
    return result


def generate_names(source, destination):
    fields = pages(source)
    out = ['/* Generated from the library wire schema; do not edit. */',
           'static const char *const diag_names[5][ATB_DIAG_MAX_FIELDS] = {']
    for names in fields:
        out.append('    {' + ', '.join(json.dumps(n[3:].lower()) for n in names[:-1]) + '},')
    out.append('};')
    for page, names in enumerate(fields):
        out.append(f'BUILD_ASSERT(ATB_D{page}_COUNT == {len(names)-1}, "Diagnostic schema mismatch");')
    pathlib.Path(destination).write_text('\n'.join(out)+'\n')


def generate(source, destination, names_destination=None):
    out = ['#ifndef ATB_DIAG_FIELDS_H', '#define ATB_DIAG_FIELDS_H']
    for page, names in enumerate(pages(source)):
        out.append('enum atb_diag_page'+str(page)+' { '+', '.join('ATB_'+n for n in names)+' };')
    out.append('#endif')
    pathlib.Path(destination).write_text('\n'.join(out)+'\n')
    if names_destination is not None:
        generate_names(source, names_destination)


if __name__ == '__main__':
    generate(*sys.argv[1:])
