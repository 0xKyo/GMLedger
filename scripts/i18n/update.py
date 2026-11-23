#!/usr/bin/env python3
"""Regenera src/i18n/Strings.cpp a partir de strings_en.py y verifica la cobertura.

La clave de cada traducción es el texto en ESPAÑOL del código (ver src/i18n/I18n.h). Flujo para agregar un texto:
  1. En el código: TR("Texto en español")  (o i18n::tr / i18n::winTitle para títulos de ventana).
  2. Agregar  "Texto en español": "English text",  en strings_en.py.
  3. python scripts/i18n/update.py            (regenera Strings.cpp y lista lo que falte o sobre)
  4. El test `i18n: todo texto envuelto en TR() del código tiene traducción` falla si falta algo.

Uso:  python scripts/i18n/update.py [--check]   (--check no escribe; sale con código 1 si faltan traducciones)
"""
import glob
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.normpath(os.path.join(HERE, '..', '..', 'src'))
sys.path.insert(0, HERE)
from strings_en import EN  # noqa: E402

S = r'"((?:[^"\\\n]|\\.)*)"'
LETTERS = r'[A-Za-zÁÉÍÓÚáéíóúñÑ¿¡]{2}'


def has_words(k):
    return re.search(LETTERS, re.sub(r'%[-+ #0-9.]*[a-zA-Z]', '', k)) is not None


def collect():
    """Claves en español que usa el código (llamadas a TR/tr/winTitle/beginPanel y tablas con etiquetas)."""
    keys = set()
    files = glob.glob(SRC + '/**/*.cpp', recursive=True) + glob.glob(SRC + '/**/*.h', recursive=True)
    for f in files:
        name = os.path.basename(f)
        if name in ('Strings.cpp', 'I18n.cpp', 'I18n.h'):
            continue
        t = open(f, encoding='utf-8').read()
        pats = [
            r'(?:\bTR|i18n::tr|i18n::winTitle|beginPanel)\(\s*' + S,
            r'\bconv\(\s*' + S,
            r'\{\s*' + S + r',\s*"[^"]*",\s*BlockType::',
            r'\{"(?:npc|location|faction|item|adventure|session|note|map|pc|monster|lore)",\s*' + S,
            r'\b(?:text|num|multi|choice|ref)\(\s*"[^"]*",\s*' + S,
            r'\{\s*"(?:member_of|located_in|ally|enemy|rules|leads|owns|parent_of|knows|worships|appears_in|related|requires)",\s*' + S,
        ]
        for p in pats:
            for m in re.finditer(p, t):
                keys.add(m.group(1))
        for m in re.finditer(r'\b(?:tb|blockButton)\(\s*' + S + r'\s*,\s*' + S, t):
            keys.update(m.groups())
        for m in re.finditer(r'\{Tool::\w+,\s*' + S + r',\s*' + S + r'\}', t):
            keys.update(m.groups())
        for m in re.finditer(r'\{"(?:save|undo|redo|palette|new_entity|back|forward|toggle_preview|fit_map)",\s*' + S, t):
            if not any(x in m.group(1) for x in ('Ctrl+', 'Alt+')) and m.group(1) != 'F':
                keys.add(m.group(1))
    out = set()
    for k in keys:
        k = k.replace('\\"', '"').replace('\\n', '\n').split('##')[0]
        if k and has_words(k):
            out.add(k)
    out.update(('oscuro', 'claro', 'pergamino'))
    out.discard('.md')
    return out


def lit(s):
    return '"' + s.replace('\\', '\\\\').replace('"', '\\"').replace('\n', '\\n') + '"'


def main():
    check = '--check' in sys.argv
    needed = collect()
    missing = sorted(k for k in needed if k not in EN)
    if missing:
        print('Faltan %d traducciones en strings_en.py:' % len(missing))
        for k in missing:
            print('   %r' % k)
    unused = sorted(k for k in EN if k not in needed)
    if unused:
        print('(aviso) %d entradas no se detectan en el código (válido si se usan por clave indirecta):' % len(unused))
        for k in unused:
            print('   %r' % k)
    if missing and check:
        return 1
    if not check:
        rows = ''.join('      {%s, %s},\n' % (lit(k), lit(EN[k])) for k in sorted(EN))
        src = ('// GENERADO por scripts/i18n/update.py desde scripts/i18n/strings_en.py: no editar a mano.\n'
               '// Tabla español -> inglés de la interfaz (ver i18n/I18n.h).\n'
               '#include "i18n/I18n.h"\n\nnamespace dw::i18n {\n\n'
               'const std::vector<std::pair<const char*, const char*>>& table() {\n'
               '  static const std::vector<std::pair<const char*, const char*>> t = {\n' + rows +
               '  };\n  return t;\n}\n\n}  // namespace dw::i18n\n')
        open(os.path.join(SRC, 'i18n', 'Strings.cpp'), 'w', encoding='utf-8', newline='').write(src)
        print('Strings.cpp regenerado: %d entradas' % len(EN))
    return 0


if __name__ == '__main__':
    sys.exit(main())
