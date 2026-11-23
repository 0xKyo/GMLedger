#!/usr/bin/env python3
"""Genera el borrador del mapa del mundo (hexágonos, tipo «Europa + península arábiga + parte de Rusia»).

Escribe en data/world/maps/ la entidad `map` y su sidecar .map.json con el MISMO formato que usa la herramienta de
mapas hexagonales de GM Ledger (capa `hex`: 2 caracteres por celda = bioma + elemento). Se puede abrir y retocar en la app.

Uso:  python scripts/worldmap/generar_mundo.py [--preview salida.png]
La vista previa usa los tiles reales de data/Tiles (necesita Pillow).

La geografía se define en «coordenadas de diseño» (60 × 40) y se rasteriza sobre la grilla de COLS × ROWS hexágonos.
"""
import json
import math
import os
import random
import re
import sys
import unicodedata
from collections import deque

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
WORLD = os.path.join(ROOT, 'data', 'world')
TILES = os.path.join(ROOT, 'data', 'Tiles')

COLS, ROWS, SIZE = 68, 48, 24.0
DW, DH = 60.0 * COLS / 64, 40.0 * ROWS / 44   # espacio de diseño: 1 hexágono mide siempre lo mismo (1 col = 0,9375 · 1 fila = 0,909)
SQRT3 = 1.7320508
KM_PER_HEX = 100

BIOMES = {'g': 'greenlands', 'r': 'drylands', 's': 'sandlands', 'd': 'deadlands', 'i': 'icelands', 'f': 'foundation', 'W': 'water'}
FEATS = {'V': (1, 'vulcano'), 'F': (2, 'forest'), '.': (3, 'tundra'), 't': (4, 'trees'), '~': (5, 'water'),
         'h': (6, 'hills'), '=': (7, 'river'), 'P': (8, 'portal'), 'M': (9, 'mountains'), 'o': (10, 'lake'),
         'v': (11, 'village'), 'C': (12, 'city'), 'T': (13, 'tower'), 'c': (14, 'community'), 'A': (15, 'cave'),
         'H': (16, 'hole'), 'x': (17, 'dead-Trees'), 'R': (18, 'ruins'), 'G': (19, 'graveyard'), 'w': (20, 'swamp'),
         'I': (21, 'floating-Island'), 'K': (22, 'keep'), 'W': (23, 'wonder'), 'Y': (24, 'cristals'),
         'S': (25, 'stones'), 'a': (26, 'farms'), 'z': (27, 'fog')}

rng = random.Random(1907)
cells = [[('W', '~') for _ in range(COLS)] for _ in range(ROWS)]
land = [[False] * COLS for _ in range(ROWS)]
hint = [[False] * COLS for _ in range(ROWS)]   # tierras «sin cartografiar» (otros continentes)
realm_of = [[None] * COLS for _ in range(ROWS)]  # índice del reino que pintó cada celda


# ------------------------------------------------------------------ geometría
def cname(c, r):
    s, n = '', c
    while True:
        s = chr(65 + n % 26) + s
        n = n // 26 - 1
        if n < 0:
            break
    return s + str(r + 1)


def cell_design(c, r):
    return ((c + 0.5) * DW / COLS, (r + 0.5 + 0.5 * (c & 1)) * DH / ROWS)


def to_px(x, y):
    """Espacio de diseño → píxeles del mapa (igual que MapHex::center)."""
    return (SIZE * (1.0 + 1.5 * (x * COLS / DW - 0.5)), SQRT3 * SIZE * (y * ROWS / DH))


def cell_center_px(c, r):
    return (SIZE * (1.0 + 1.5 * c), SQRT3 * SIZE * (0.5 + r + (0.5 if c & 1 else 0.0)))


def inside(poly, x, y):
    n, ok = len(poly), False
    j = n - 1
    for i in range(n):
        xi, yi = poly[i]
        xj, yj = poly[j]
        if (yi > y) != (yj > y) and x < (xj - xi) * (y - yi) / (yj - yi) + xi:
            ok = not ok
        j = i
    return ok


def wobble(x, y, amp):
    """Desplazamiento suave y determinista del punto: vuelve irregulares los bordes sin romper la forma."""
    if amp <= 0:
        return x, y
    nx = math.sin(y * 1.3 + 0.7) * 0.6 + math.sin(y * 3.1 + 2.0) * 0.3 + math.sin(x * 2.3) * 0.3
    ny = math.sin(x * 1.1 + 1.9) * 0.6 + math.sin(x * 2.9 + 0.4) * 0.3 + math.sin(y * 2.1) * 0.3
    return x + amp * nx, y + amp * ny


def cells_in(poly, amp=0.0):
    for r in range(ROWS):
        for c in range(COLS):
            x, y = wobble(*cell_design(c, r), amp)
            if inside(poly, x, y):
                yield c, r


def neighbors(c, r):
    q, rr = c, r - (c - (c & 1)) // 2
    for dq, dr in ((1, 0), (1, -1), (0, -1), (-1, 0), (-1, 1), (0, 1)):
        nq, nr = q + dq, rr + dr
        row = nr + (nq - (nq & 1)) // 2
        if 0 <= nq < COLS and 0 <= row < ROWS:
            yield nq, row


def pick(weights, rnd=None):
    total = sum(w for _, w in weights)
    x = (rnd or rng).random() * total
    for f, w in weights:
        x -= w
        if x <= 0:
            return f
    return weights[-1][0]


def fill(poly, biome=None, weights=None, only_land=True, keep_hint=False, amp=0.0, mark=None):
    for c, r in cells_in(poly, amp):
        if only_land and not land[r][c]:
            continue
        if hint[r][c] and not keep_hint:
            continue
        b, f = cells[r][c]
        if biome:
            b = biome
        if weights:
            f = pick(weights, random.Random(c * 7919 + r * 104729 + (mark if mark is not None else 97) * 13))
        cells[r][c] = (b, f)
        if mark is not None:
            realm_of[r][c] = mark


def make_land(poly, biome='g', feature='.', amp=0.0):
    for c, r in cells_in(poly, amp):
        land[r][c] = True
        hint[r][c] = False
        cells[r][c] = (biome, feature)


def carve_sea(poly):
    for c, r in cells_in(poly):
        land[r][c] = False
        hint[r][c] = False
        cells[r][c] = ('W', '~')


def make_hint(poly):
    for c, r in cells_in(poly):
        land[r][c] = True
        hint[r][c] = True
        cells[r][c] = ('i', pick([('z', 78), ('.', 14), ('M', 4), ('h', 4)]))


def nearest_land(c, r, allow_hint=False):
    seen, dq = {(c, r)}, deque([(c, r)])
    while dq:
        cc, rr = dq.popleft()
        if land[rr][cc] and (allow_hint or not hint[rr][cc]):
            return cc, rr
        for n in neighbors(cc, rr):
            if n not in seen:
                seen.add(n)
                dq.append(n)
    return c, r


def cell_at_design(x, y):
    """Celda cuyo centro está más cerca del punto de diseño."""
    best, bd = (0, 0), 1e9
    for c in range(max(0, int(x * COLS / DW) - 2), min(COLS, int(x * COLS / DW) + 3)):
        for r in range(max(0, int(y * ROWS / DH) - 3), min(ROWS, int(y * ROWS / DH) + 3)):
            cx, cy = cell_design(c, r)
            d = (cx - x) ** 2 + (cy - y) ** 2
            if d < bd:
                best, bd = (c, r), d
    return best


# ------------------------------------------------------------------ geografía
# Orden: tierras lejanas → continente → mares interiores → islas → biomas → relieve → ciudades.
# Dos continentes rodeados de agua: el del NORTE (los cinco reinos y las Marcas Rotas) y el del SUR (tierras poco exploradas y la
# península arábiga, unidas por un istmo). El Mar de Sal los separa; un paso angosto corre entre la Forja y las Arenas.
SOUTH = [(4, 33.5), (8, 31.6), (12, 30.9), (13.2, 30.3), (16, 30.6), (20, 30.9), (24, 31.3), (28, 32.5), (31, 34.2), (34, 34.6),
         (37, 33.6), (40, 32.5), (44, 31.9), (47.5, 31.9), (46.8, 32.6), (46.5, 34.5), (46.3, 36.4), (44, 37.6), (38, 38.1),
         (30, 37.6), (22, 38.2), (14, 37.4), (8, 36.4), (4.5, 35)]

MAIN = [(17, 4), (22, 2.5), (30, 2.5), (40, 2.2), (50, 2), (55, 2.2), (59, 3.5), (61.2, 6), (61.6, 12), (61.4, 18), (60.6, 22.6),
        (58, 25), (54.5, 26), (50, 26.1), (48, 26.2), (46, 25.5), (44, 25.4), (42.5, 25),
        (41, 24), (40.3, 25.6), (40.8, 27), (39.6, 28.6), (38.4, 28), (37.6, 26.4), (36.4, 24.8), (35.7, 22.6), (35, 20.4),
        (34, 19.2), (32.8, 19.8), (31.8, 22), (32.2, 24.5), (32.6, 27.5), (31.8, 29.3), (31, 28.6), (29.8, 26.4), (28.6, 24.4),
        (27.2, 22.6), (25.5, 23.2), (24.2, 24.2), (23.4, 25.6), (22.6, 26.6), (20.2, 27.2), (17.5, 27.9), (14.8, 28),
        (13.8, 28.4), (12.2, 27.5), (10.8, 25.8), (10, 23.5), (9.6, 21), (10.2, 18.8), (9.4, 16.5), (10.5, 14.2), (9.8, 12),
        (11.2, 9.6), (13, 8), (14.5, 6.2), (16, 5)]
ARABIA = [(47.8, 27.9), (54, 27.8), (58, 28.2), (61, 29.2), (61.6, 33), (60.4, 37), (56, 38.2), (51.5, 37.6), (50, 35.5),
          (49, 33), (47.6, 31.3), (48, 29.5)]

SEAS = {
    'Mar de la Niebla': [(31.5, 2), (34, 2), (34.2, 4), (37, 5.5), (37.5, 8.5), (35.5, 11), (32.8, 12.4), (30.8, 10.5),
                         (29.8, 7.5), (30.5, 5), (31.5, 4)],
    'Mar Quieto': [(40, 18), (47.5, 17.5), (49, 19.5), (48, 22), (44, 22.5), (40.5, 22)],
    'Las Dos Orillas': [(39.4, 21.8), (41.2, 21.8), (41.2, 25.2), (39.4, 25.2)],
    'Mar Cenizo': [(51.5, 18.5), (54.5, 18), (55.5, 20.5), (54.5, 23), (52, 23.2), (51, 21)],
    'Golfo Dorado': [(62, 30), (59.4, 30.6), (57.4, 32), (57.2, 33.6), (59, 35), (62, 36)],
}

ISLANDS = {
    'Isla Mayor': [(24.5, 26.5), (26, 26.2), (26.4, 28), (25, 28.6), (24.3, 27.6)],
    'Isla Grande': [(30.8, 31), (32.8, 30.6), (33.2, 31.6), (31.4, 32.2)],
    'Collar 1': [(36.5, 29.6), (37.5, 29.2), (37.8, 30), (36.7, 30.4)],
    'Collar 2': [(41.2, 29.2), (43, 29), (43.2, 29.8), (41.4, 30)],
    'Isla del Cobre': [(45, 27.6), (46.4, 27.4), (46.6, 28.4), (45.2, 28.6)],
    'Tres Hermanas': [(19.6, 28.8), (20.6, 28.6), (20.8, 29.4), (19.8, 29.6)],
    'Náufragas 1': [(3, 22), (5, 21.4), (6, 23), (4.6, 24.4), (2.8, 23.6)],
    'Náufragas 2': [(6.2, 19), (7.6, 19.6), (7.2, 20.6), (6, 20.2)],
    'Náufragas 3': [(2, 26.5), (3.2, 26.2), (3.4, 27.2), (2.2, 27.4)],
    'Faros Apagados': [(5, 16), (6.2, 15.8), (6.4, 16.8), (5.2, 17)],
    'Isla Pagaré': [(5.5, 10), (7.5, 9.5), (8, 12), (7.2, 15), (5.5, 14)],
    'Escarcha': [(6, 1.5), (12, 1.2), (13.5, 3), (12.5, 6), (9, 7.5), (6.2, 5.5)],
    # islas chicas al sur del continente del sur
    'Isla Perdida': [(19, 39.2), (21.4, 38.9), (22, 40), (20, 40.6)],
    'Los Dientes': [(30.5, 39.8), (32.4, 39.5), (33, 40.6), (31, 41)],
    'Isla Chica': [(42, 39.6), (43.4, 39.4), (43.8, 40.2), (42.4, 40.5)],
    'Isla Hueso': [(9, 40.2), (10.8, 39.8), (11.2, 41), (9.4, 41.4)],
    'Isla Vela': [(14.5, 41.6), (16, 41.2), (16.4, 42.4), (14.8, 42.6)],
    'Isla Brasa': [(36, 41.2), (37.6, 40.8), (38, 42), (36.4, 42.2)],
    'Isla Marfil': [(51.5, 40.4), (53, 40), (53.4, 41.2), (51.8, 41.5)],
    'Isla Sol': [(47, 40.5), (48.6, 40.2), (49, 41.4), (47.4, 41.6)],
    # mar Hondo (oeste)
    'Isla Gaviota': [(1.5, 12), (3, 11.6), (3.4, 13), (2, 13.4)],
    'Los Mellizos': [(2, 6), (3.4, 5.6), (3.6, 6.8), (2.2, 7)],
    'Isla Ancla': [(1.2, 30.5), (2.6, 30.2), (2.8, 31.4), (1.4, 31.6)],
    'Isla Espuma': [(7, 36.5), (8.4, 36.2), (8.8, 37.4), (7.2, 37.6)],
}

REALMS = {  # biomas y relieve por reino (los últimos pisan a los primeros). Aquí no hay lugares singulares sueltos:
            # las torres, ruinas, cuevas… las pone cada ficha de lugar y todas quedan vinculadas a una entidad.
    'Sur': ('s', SOUTH, [('.', 36), ('h', 22), ('M', 8), ('F', 8), ('z', 14), ('t', 8), ('o', 2), ('a', 2)]),
    'Marea': ('g', [(9.5, 9), (16, 8.5), (21, 12.5), (24, 16.5), (27, 19.5), (31.5, 19.5), (33.8, 19), (32.2, 22), (32.8, 27),
                    (31.8, 29.8), (30.5, 28.8), (28.5, 24.5), (26, 23), (23.2, 25.8), (22, 27.5), (14, 28.8), (9.8, 25),
                    (9.4, 17)], [('.', 50), ('t', 16), ('h', 14), ('F', 14), ('a', 6)]),
    'Sombra': ('i', [(16, 4.2), (38, 2.5), (38, 15), (34, 16.5), (28, 15.5), (22, 14), (16, 12), (14.5, 6.5)],
               [('.', 52), ('z', 22), ('F', 14), ('h', 12)]),
    'Podredumbre': ('d', [(38, 2.8), (50, 2.5), (51, 8), (51, 15), (46, 15), (40, 14.5), (38, 12)],
                    [('F', 66), ('t', 9), ('.', 9), ('w', 12), ('x', 4)]),
    'Marcas Rotas': ('f', [(38.5, 15), (51, 15.5), (52.5, 17), (53.5, 23), (50, 26), (48.5, 22.5), (39, 22.5), (38.5, 18)],
                     [('x', 48), ('.', 42), ('h', 10)]),
    'Forja': ('r', [(53, 2.5), (62, 2.2), (62, 25.5), (56, 25.5), (53.5, 23), (52.5, 16), (53, 10)],
              [('M', 44), ('h', 22), ('V', 12), ('.', 22)]),
    'Colmillos': ('r', [(49.5, 3), (52, 3), (53, 10), (52.5, 16), (50.5, 15), (50, 9)], [('M', 82), ('h', 18)]),
    'Mil Puertas': ('r', [(23, 15.5), (27, 14.8), (31, 15.2), (35, 17), (35.5, 19), (33.5, 19.2), (31.5, 20.5), (28, 19.3),
                          (25.5, 18.5), (23.5, 17.5)], [('M', 72), ('h', 18), ('.', 10)]),
    'Oro': ('s', [(34.5, 18.8), (38.5, 18), (38.8, 22), (48.5, 22.3), (49.3, 27), (41, 26), (40.5, 27), (39.5, 29), (36.8, 28.5),
                  (35, 24)], [('.', 54), ('a', 18), ('h', 22), ('t', 6)]),
    'Escarcha': ('i', ISLANDS['Escarcha'], [('.', 54), ('M', 16), ('z', 14), ('h', 16)]),
    'Costa norte': ('i', [(17, 2.2), (40, 2.2), (40, 4), (20, 5.2)], [('.', 66), ('z', 20), ('h', 14)]),
    'Arenas': ('s', ARABIA, [('.', 62), ('h', 26), ('M', 6), ('t', 6)]),
    'Levante': ('g', [(47.8, 27.9), (49.5, 28), (49.8, 31), (48.2, 31)], [('a', 40), ('.', 40), ('t', 20)]),
}

EXTRA = [  # (poligono, bioma, pesos): relieve concreto encima de los reinos
    ([(10.5, 13), (20, 13.5), (22, 20), (14, 21)], None, [('F', 52), ('t', 18), ('.', 30)]),             # bosques de Marea
    ([(11, 22), (20, 24), (22, 27), (14, 27.8), (11, 26)], 'r', [('h', 62), ('M', 10), ('.', 28)]),        # meseta de la costa sur
    ([(17, 22.5), (21, 22.8), (21, 23.8), (17, 23.5)], 'r', [('M', 100)]),                                 # Montes del Umbral
    ([(28.5, 23.5), (29.5, 23.3), (31, 27), (30.3, 27.8)], 'r', [('M', 60), ('h', 40)]),                   # espina del Cabo Largo
    ([(42, 10), (46, 12), (45, 13.5), (41.5, 12)], None, [('w', 100)]),                                    # pantanos del Aguacero
    ([(9.8, 20), (11.5, 20), (11.5, 22), (9.8, 22)], None, [('w', 70), ('.', 30)]),                        # estuario del Aurel
    ([(22, 7), (25, 7.5), (24, 9.5), (21.5, 9)], None, [('o', 55), ('.', 45)]),                            # lagos de la Sombra
    ([(26, 16.5), (27.5, 16.8), (27, 18), (25.8, 17.6)], None, [('o', 100)]),                              # lagos de las Mil Puertas
    ([(52, 31), (53.5, 31.3), (53, 32.5), (51.8, 32)], None, [('o', 60), ('t', 40)]),                      # oasis
    ([(55, 7), (59, 7), (59, 12), (55, 12)], None, [('V', 30), ('M', 40), ('.', 30)]),                      # corazón volcánico
    ([(37, 22), (41, 23), (41, 25), (37, 24)], None, [('a', 70), ('.', 30)]),                              # granero de Oro
    ([(8, 33.5), (16, 32.5), (20, 33), (14, 34.5)], 'g', [('t', 30), ('F', 25), ('.', 45)]),               # costa verde del sur
    ([(34, 34.5), (42, 33), (44, 34.5), (38, 35.5)], 'r', [('M', 55), ('h', 45)]),                         # sierras del sur
]

# ciudades y lugares: (nombre, x, y, elemento, bioma|None, etiqueta?)
PLACES = [
    # Marea
    ('Bīt Tāmtim', 16, 27.5, 'C', None, True), ('Bīt Nūrim', 12, 9.8, 'C', None, True), ('Eleppum Rabûm', 10.8, 17, 'v', None, True),
    ('Ālum Hubullim', 24.2, 24.6, 'C', None, True), ('Ālum Tābtim', 21.5, 26.4, 'v', None, True), ('Dūr Eleppim', 10.6, 21.4, 'C', None, True),
    ('Mūt Eleppī', 11.6, 26.3, 'C', None, True), ('Dūr Kaspim', 33.3, 19.8, 'K', None, True), ('Ālum Mūshim', 25.2, 27.4, 'C', None, True),
    # Sombra
    ('Ssehrema', 26, 10, 'C', None, True), ('Ssetharaa', 30.5, 13.6, 'K', None, True), ('Sheerissh', 20.5, 5.2, 'C', None, True),
    ('Ssirassa', 28.5, 12.2, 'v', None, True), ('Ssimmi-Ish', 19, 8.6, 'T', None, True), ('Ssilar', 35.6, 9.2, 'K', None, True),
    ('Ssevilash', 29.6, 15.4, 'C', None, True), ('Hessarra', 36.4, 12.6, 'v', None, True),
    # Oro
    ('Aurithor', 39.4, 24.2, 'C', None, True), ('Monaelith', 35.3, 21.4, 'C', None, True), ('Solaethim', 36.8, 25.2, 'C', None, True),
    ('Thanaurith', 43.6, 24.2, 'C', None, True), ('Legaethim', 37.2, 20.2, 'C', None, True), ('Maiaurith', 48, 25.2, 'v', None, True),
    ('Ouranethor', 45.6, 23.2, 'T', None, True), ('Bonaelith', 42, 23.8, 'v', None, True), ('Puerta del Alba', 39.5, 22.9, 'P', None, False),
    # Forja
    ('Khârdûn', 57, 11.8, 'C', None, True), ('Mûgkhâr', 58.2, 9.8, 'V', None, False), ('Gorndûn', 55.6, 14.6, 'C', None, True),
    ('Rûgdûn', 54.2, 17.2, 'C', None, True), ('Drakdûn', 56.2, 6, 'K', None, True), ('Tûddûn', 58.2, 4.4, 'C', None, True),
    ('Borgorn', 53.8, 6.3, 'v', None, True), ('Vokhtûrg', 55.4, 21, 'C', None, True),
    # Podredumbre y Marcas Rotas
    ('Lakhkral', 44, 8, 'C', None, True), ('Gulkral', 47, 10.5, 'v', None, True), ('Lorkral', 48.5, 6.5, 'v', None, True),
    ('Zurlakh', 46, 13.4, 'C', None, True), ('Nemkral', 40.2, 8.6, 'v', None, True), ('Torgul', 42.2, 11.8, 'a', None, True),
    ('Gornlakh', 51.6, 21.6, 'v', None, True), ('Cenizal', 47.5, 17.2, 'v', None, True),
]

LABELS = [  # (texto, x, y, icono)
    ('MAR HONDO', 4.2, 18.2, 'label'), ('MAR DE SAL', 22.5, 30.2, 'label'), ('MAR DE LA NIEBLA', 33.6, 7.6, 'label'),
    ('MAR QUIETO', 44, 20, 'label'), ('MAR CENIZO', 53, 20.8, 'label'), ('MAR BERMEJO', 48, 35.5, 'label'),
    ('GOLFO DORADO', 58.3, 31.5, 'label'), ('MAR DE HIELO', 30, 0.9, 'label'), ('Estrecho de la Puerta', 13.4, 29.2, 'label'),
    ('Las Dos Orillas', 40.3, 23.6, 'label'),
    ('LA MAREA', 14.5, 15.5, 'label'), ('LA SOMBRA', 26, 6.5, 'label'), ('EL ORO', 42.5, 21.8, 'label'),
    ('LA FORJA', 57.8, 16.5, 'label'), ('LA PODREDUMBRE', 44.5, 4.5, 'label'), ('LAS MARCAS ROTAS', 48.6, 24.3, 'label'),
    ('LAS ARENAS (por definir)', 54, 28.3, 'label'), ('ESCARCHA', 9.5, 4, 'label'), ('LAS MIL PUERTAS', 29, 17.8, 'label'),
    ('LOS COLMILLOS', 51.2, 12, 'label'),
    ('TIERRA BAJA', 19, 21.2, 'label'), ('TIERRAS DEL SUR', 25, 35.2, 'label'), ('Paso de las Arenas', 55, 27, 'label'),
    ('MAR DEL SUR', 26, 41.6, 'label'),
]

HAZARDS = [  # (texto, x, y, icono)
    # (vacío a propósito: los peligros marinos se irán haciendo como fichas y se agregan aquí)
]

RIVERS = {  # curvas de diseño
    'Aurel': [(24, 16.5), (20, 17), (16, 19), (12.5, 20.3), (10.2, 21.2)],
    'Ssul': [(31.8, 15.2), (32.2, 13.5), (32.6, 12.4)],
    'Gulkal': [(43.8, 4), (44.2, 7), (44.6, 10), (44.8, 13), (44.4, 16), (44.2, 18)],
    'Brasa': [(57, 11.8), (56, 13.5), (55.6, 14.6), (54.8, 16), (54, 17.3), (53.4, 18.4)],
    'Río Alba': [(33, 15.5), (36, 16.3), (39, 17.2), (40, 18.5)],
}
ROADS = {
    'Camino de Sal': [(12, 9.8), (10.6, 13), (10.4, 17), (10.4, 21.3), (11.6, 26.3), (14, 27.5), (16, 27.6), (21.5, 26.4), (24.2, 24.6)],
    'Paso de las Mil Puertas': [(33.3, 19.8), (32, 17.8), (30.6, 16.4), (29.6, 15.4)],
    'Camino Blanco': [(33.3, 19.8), (35.3, 21.4), (36.8, 25.2), (39.4, 24.2), (43.6, 24.2)],
    'Sendas de la Niebla': [(26, 10), (28.5, 12.2), (30.5, 13.6), (33, 16.8), (35, 18.6), (37.2, 20.2), (39.4, 24.2)],
    'Paso del Yunque': [(54.2, 17.2), (51, 18.5), (49.3, 21.5), (46.5, 23.4)],
    'Puentes de Raíz 1': [(44, 8), (47, 10.5), (46, 13.4)],
    'Puentes de Raíz 2': [(44, 8), (48.5, 6.5)],
}
RAIL = {'Gran Calzada de Hierro': [(57, 11.8), (55.6, 14.6), (54.2, 17.2), (55.4, 21)]}
LANES = {  # rutas marítimas
    'Gran Ruta de Sal': [(16, 28.8), (20, 29.5), (24, 29.8), (27, 31), (30, 32.6), (33, 33), (36, 32.2), (40, 31.2), (44, 30.6), (47, 29.6)],
    'Ruta del Adriático': [(30, 32.6), (33, 29.6), (33.6, 26), (33.8, 22), (33.4, 20.3)],
    'Ruta del Mar Hondo': [(11.2, 26.5), (8, 25.4), (5, 23.8), (4, 23)],
    'Ruta del Norte': [(13.4, 29.2), (9, 27.5), (8.6, 24), (8.4, 17), (9.4, 11), (12, 7.6), (14, 5), (15.6, 3), (24, 1.6), (32.4, 1.8),
                       (32.8, 4), (33.4, 7), (33.2, 10.5)],
    'Ruta de las Dos Orillas': [(40.4, 26), (40.3, 23.6), (41, 21.2), (44, 20.2), (46, 19.6)],
    'Paso del Istmo': [(47.6, 29.2), (48, 31), (48.2, 33), (47.9, 37), (47.6, 39.8)],
}


def build():
    make_land(SOUTH, amp=0.35)
    make_land(MAIN, amp=0.35)
    make_land(ARABIA, amp=0.35)
    for name, poly in SEAS.items():
        carve_sea(poly)
    for name, poly in ISLANDS.items():
        make_land(poly, amp=0.12)
    realm_list = list(REALMS.items())
    for i, (name, (biome, poly, weights)) in enumerate(realm_list):
        fill(poly, biome, weights, amp=0.7 if name not in ('Escarcha',) else 0.0, mark=i)
    # tierra que ningún reino pintó: toma el reino más cercano
    todo = deque()
    for r in range(ROWS):
        for c in range(COLS):
            if realm_of[r][c] is not None:
                todo.append((c, r))
    while todo:
        c, r = todo.popleft()
        for n in neighbors(c, r):
            nc, nr = n
            if land[nr][nc] and not hint[nr][nc] and realm_of[nr][nc] is None:
                realm_of[nr][nc] = realm_of[r][c]
                biome, _, weights = realm_list[realm_of[r][c]][1]
                cells[nr][nc] = (biome, pick(weights, random.Random(nc * 7919 + nr * 104729 + realm_of[nr][nc] * 13)))
                todo.append(n)
    for poly, biome, weights in EXTRA:
        fill(poly, biome, weights, amp=0.3)
    # el mar interior vuelve a ser agua (los reinos se pintaron sobre polígonos que lo incluían)
    for name, poly in SEAS.items():
        carve_sea(poly)
    # todo el mundo conocido queda rodeado de agua: el borde del lienzo es mar
    for r in range(ROWS):
        for c in range(COLS):
            if c < 2 or r < 1 or c >= COLS - 2 or r >= ROWS - 1:
                land[r][c] = False
                realm_of[r][c] = None
                cells[r][c] = ('W', '~')


PLACED = {}   # nombre -> (columna, fila) de cada lugar con nombre, tras colocarlo
PLACE_ALIASES = {'Puerta del Alba': 'La Puerta del Alba', 'Mûgkhâr': 'El Volcán Mûgkhâr'}   # nombre del mapa -> nombre de la ficha
LANDMARKS = set('PKCTvcAHRGIWYS')                                                             # elementos que exigen una entidad vinculada


def place_all():
    pins = []
    for name, x, y, feat, biome, labeled in PLACES:
        c, r = cell_at_design(x, y)
        if not land[r][c] or hint[r][c]:
            c, r = nearest_land(c, r)
        b, _ = cells[r][c]
        cells[r][c] = (biome or b, feat)
        if name:
            PLACED[name] = (c, r)
        if name and labeled:
            px, py = cell_center_px(c, r)
            pins.append((name, px, py, 'label', '#ffffff'))
    return pins


def strokes():
    out = []

    def add(pts, color, width):
        out.append({'color': color, 'width': width, 'points': [[round(v, 1) for v in to_px(x, y)] for x, y in pts]})
    for pts in LANES.values():   # ríos y caminos ya no son trazos: son rutas del mapa hexagonal (ver routes())
        add(pts, '#fff3b0', 3)
    return out


def col_name(c):
    s = ''
    c += 1
    while c > 0:
        c, m = divmod(c - 1, 26)
        s = chr(65 + m) + s
    return s


def hex_line(a, b):
    """Celdas (odd-q) de la línea recta entre dos celdas, ambas incluidas."""
    def ax(c, r):
        return c, r - (c - (c & 1)) // 2

    def off(q, ar):
        return q, ar + (q - (q & 1)) // 2
    (q1, r1), (q2, r2) = ax(*a), ax(*b)
    n = max(abs(q2 - q1), abs(r2 - r1), abs((q2 + r2) - (q1 + r1)))
    out = []
    for i in range(n + 1):
        t = i / n if n else 0.0
        qf, rf = q1 + (q2 - q1) * t + 1e-3, r1 + (r2 - r1) * t + 1e-3
        sf = -qf - rf
        q, rr, ss = round(qf), round(rf), round(sf)
        dq, dr, ds = abs(q - qf), abs(rr - rf), abs(ss - sf)
        if dq > dr and dq > ds:
            q = -rr - ss
        elif dr > ds:
            rr = -q - ss
        out.append(off(q, rr))
    return out


USED_SOURCES = set()


def river_cells(design, is_water):
    """Un río nace en una montaña o colina (la más cercana a su nacimiento de diseño) y baja por tierra hasta la costa, siguiendo
    de cerca la curva de diseño. Devuelve las celdas desde la fuente hasta la última celda de tierra junto al mar."""
    import heapq

    def px(c, r):
        return cell_center_px(c, r)
    # puntos de la curva de diseño, muestreados, en píxeles
    samples = []
    for (x0, y0), (x1, y1) in zip(design, design[1:]):
        n = max(1, int(math.hypot(x1 - x0, y1 - y0) / 0.25))
        for i in range(n + 1):
            samples.append(to_px(x0 + (x1 - x0) * i / n, y0 + (y1 - y0) * i / n))
    unit = SQRT3 * SIZE

    def off_course(c, r):
        x, y = px(c, r)
        return min(math.hypot(x - sx, y - sy) for sx, sy in samples) / unit
    sx0, sy0 = to_px(*design[0])
    src, best = None, 1e18
    for r in range(ROWS):
        for c in range(COLS):
            if cells[r][c][1] in 'Mh' and not is_water(c, r) and (c, r) not in USED_SOURCES:
                d = math.hypot(px(c, r)[0] - sx0, px(c, r)[1] - sy0)
                if d < best:
                    best, src = d, (c, r)
    if src is None:
        return []
    USED_SOURCES.add(src)
    ex, ey = to_px(*design[-1])

    def near_sea(c, r):
        return any(cells[nr][nc][0] == 'W' for nc, nr in neighbors(c, r))
    def search(goal_radius):
        dist = {src: 0.0}
        prev = {}
        heap = [(0.0, src)]
        while heap:
            d, cur = heapq.heappop(heap)
            if d > dist.get(cur, 1e18):
                continue
            if cur != src and near_sea(*cur) and (goal_radius is None or math.hypot(px(*cur)[0] - ex, px(*cur)[1] - ey) / unit <= goal_radius):
                return cur, prev
            for n in neighbors(*cur):
                nc, nr = n
                if is_water(nc, nr) or cells[nr][nc][1] == 'o':
                    continue
                step = 1.0 + 0.8 * off_course(nc, nr) + (1.5 if cells[nr][nc][1] == 'M' else 0.0) + (6.0 if cells[nr][nc][1] in LANDMARKS or cells[nr][nc][1] == 'V' else 0.0)
                nd = d + step
                if nd < dist.get(n, 1e18):
                    dist[n] = nd
                    prev[n] = cur
                    heapq.heappush(heap, (nd, n))
        return None, prev
    end, prev = search(4.0)   # la desembocadura cae cerca de la de diseño…
    if end is None:
        end, prev = search(None)  # …y si no se puede, en la costa más cercana
    if end is None:
        return [src]
    path = [end]
    while path[-1] != src:
        path.append(prev[path[-1]])
    path.reverse()
    return path


def routes():
    """Ríos y caminos del mundo como rutas de celdas contiguas. Los caminos se parten donde hay agua."""
    def is_water(c, r):
        b, f = cells[r][c]
        return b == 'W' or f in '~o'

    def to_cells(pts):
        seq = []
        prev = None
        for x, y in pts:
            c, r = cell_at_design(x, y)
            if prev is not None:
                seq.extend(hex_line(prev, (c, r))[1:])
            else:
                seq.append((c, r))
            prev = (c, r)
        out = []
        for cr in seq:
            if cr not in out:   # sin cruzarse consigo misma
                out.append(cr)
        return out
    out = []

    def add(name, kind, seq):
        pieces, cur = [], []
        for c, r in seq:
            if kind == 'road' and is_water(c, r):
                pieces.append(cur)
                cur = []
            else:
                cur.append((c, r))
        pieces.append(cur)
        pieces = [pc for pc in pieces if len(pc) >= 2]
        for i, pc in enumerate(pieces):
            nm = name if i == 0 else '%s (%d)' % (name, i + 1)
            out.append({'id': 'rt%02d' % (len(out) + 1), 'kind': kind, 'name': nm,
                        'cells': ['%s%d' % (col_name(c), r + 1) for c, r in pc]})
    for nm, pts in RIVERS.items():
        add(nm, 'river', river_cells(pts, is_water))
    for nm, pts in list(ROADS.items()) + list(RAIL.items()):
        add(nm, 'road', to_cells(pts))
    return out


def fold(s):
    s = unicodedata.normalize('NFD', s)
    s = ''.join(c for c in s if unicodedata.category(c) != 'Mn')
    return re.sub(r'\s+', ' ', s.lower()).strip(' *_[]|.,;:()«»"\'')


def parse_cell(name):
    m = re.fullmatch(r'([A-Z]+)(\d+)', name)
    if not m:
        return None
    col = 0
    for ch in m.group(1):
        col = col * 26 + (ord(ch) - 64)
    c, r = col - 1, int(m.group(2)) - 1
    return (c, r) if 0 <= c < COLS and 0 <= r < ROWS else None


def load_entities():
    """Lugares de data/world/locations con «fields.cell: <coordenada>» en el YAML: [(id, nombre, [alias], icono, (c, r))]."""
    out = []
    folder = os.path.join(WORLD, 'locations')
    if not os.path.isdir(folder):
        return out
    for fn in sorted(os.listdir(folder)):
        if not fn.endswith('.md'):
            continue
        txt = open(os.path.join(folder, fn), encoding='utf-8').read()
        fm = re.match(r'---\n(.*?)\n---', txt, re.S)
        m = re.search(r'^\s+cell:\s*"?([A-Z]+\d+)', fm.group(1), re.M) if fm else None   # la casilla vive en el YAML (fields.cell)
        if not m or not fm:
            continue
        cell = parse_cell(m.group(1))
        if not cell:
            continue
        head = fm.group(1)
        eid = re.search(r'^id:\s*(.*)$', head, re.M).group(1).strip()
        name = re.search(r'^name:\s*(.*)$', head, re.M).group(1).strip().strip('"')
        al = re.search(r'^aliases:\s*\[(.*)\]\s*$', head, re.M)
        aliases = [(x[0] or x[1]).strip().strip('"') for x in re.findall(r'"([^"]*)"|([^,\[\]]+)', al.group(1))] if al else []
        kind = (re.search(r'^\s+kind:\s*"?([^"\n]*)"?', head, re.M) or [None, ''])[1].strip()
        tags = (re.search(r'^tags:\s*\[(.*)\]', head, re.M) or [None, ''])[1]
        icon = ('ruin' if 'ruina' in tags else 'cave' if 'cueva' in tags else 'lighthouse' if 'faro' in tags else
                'dungeon' if kind == 'mazmorra' or 'mazmorra' in tags else 'city' if kind == 'ciudad' else
                'village' if kind == 'aldea' else 'poi')
        out.append((eid, name, [a for a in aliases if a], icon, cell))
    return out


def entity_lookup():
    by = {}
    for e in load_entities():
        for n in [e[1]] + e[2]:
            by.setdefault(fold(n), e)
    return by


def enforce_landmarks():
    """Un tile singular (ciudad, torre, ruina…) sin ficha vinculada vuelve a ser terreno corriente. Devuelve los que bajó."""
    by = entity_lookup()
    linked = set()
    for name, cell in PLACED.items():
        if fold(PLACE_ALIASES.get(name, name)) in by:
            linked.add(cell)
    for eid, name, aliases, icon, cell in load_entities():
        linked.add(cell)
    demoted = []
    for r in range(ROWS):
        for c in range(COLS):
            b, f = cells[r][c]
            if f in LANDMARKS and (c, r) not in linked:
                cells[r][c] = (b, '.')
                demoted.append((c, r, f))
    return demoted


def apply_entities():
    """Cada lugar de las fichas dibuja su propio tile en tierra (ciudad, aldea, ruina, cueva…), salvo los que ya tienen uno."""
    tiles = {'city': 'C', 'village': 'v', 'dungeon': 'K', 'ruin': 'R', 'cave': 'A', 'lighthouse': 'T'}
    fixed = set(PLACED.values())
    for eid, name, aliases, icon, (c, r) in load_entities():
        if icon in tiles and land[r][c] and (c, r) not in fixed:
            b, _ = cells[r][c]
            cells[r][c] = (b, tiles[icon])


def bfs_dist(sources, maxd):
    dist = {s: 0 for s in sources}
    dq = deque(sources)
    while dq:
        c, r = dq.popleft()
        if dist[(c, r)] >= maxd:
            continue
        for n in neighbors(c, r):
            if n not in dist:
                dist[n] = dist[(c, r)] + 1
                dq.append(n)
    return dist


def path_cells(points):
    out = set()
    for (x0, y0), (x1, y1) in zip(points, points[1:]):
        n = max(2, int(math.hypot(x1 - x0, y1 - y0) / 0.35))
        for i in range(n + 1):
            out.add(cell_at_design(x0 + (x1 - x0) * i / n, y0 + (y1 - y0) * i / n))
    return out


def realm_cells(*names):
    keys = list(REALMS.keys())
    alias = {'Costa norte': 'Sombra', 'Levante': 'Arenas'}
    out = set()
    for r in range(ROWS):
        for c in range(COLS):
            if land[r][c] and realm_of[r][c] is not None and alias.get(keys[realm_of[r][c]], keys[realm_of[r][c]]) in names:
                out.add((c, r))
    return out


def make_zones():
    """Hasta dónde llega cada Soberano: 3 = dominio directo, 2 = influencia fuerte, 1 = presencia."""
    def sea_in(x0, x1, y0, y1):
        out = set()
        for r in range(ROWS):
            for c in range(COLS):
                x, y = cell_design(c, r)
                if not land[r][c] and x0 <= x <= x1 and y0 <= y <= y1:
                    out.add((c, r))
        return out

    marcas = realm_cells('Marcas Rotas')
    mar_de_sal = sea_in(13, 49, 22.5, 34) | sea_in(11, 14, 27, 30.5)
    mar_quieto = sea_in(38, 49, 16.5, 25.4)
    cities = {n: PLACED[n] for n in PLACED if n in [p[0] for p in PLACES if p[3] in ('C', 'K')]}
    specs = [
        # id, nombre, color, ficha, reino propio, d2, d1, corredores (nivel 2), celdas nivel 2, celdas nivel 1
        ('mahirum', 'Mahirum — La Marea', '#1f9d94', 'mahirum', ['Marea'], 2, 4, [LANES['Gran Ruta de Sal'], LANES['Ruta del Mar Hondo'], LANES['Ruta del Adriático']],
         mar_de_sal | sea_in(2, 10, 12, 29), {c for c in bfs_dist(mar_de_sal, 1) if land[c[1]][c[0]]} | bfs_dist(mar_quieto, 1).keys() & set(mar_quieto)),
        ('sshavreth', 'Sshavreth — La Sombra', '#7e57c2', 'sshavreth', ['Sombra'], 2, 4, [ROADS['Sendas de la Niebla'], ROADS['Paso de las Mil Puertas']],
         realm_cells('Mil Puertas'), set().union(*[set(bfs_dist([cell], 1)) for cell in cities.values()])),
        ('aeluthor', 'Aeluthor — El Oro', '#e0a800', 'aeluthor', ['Oro'], 2, 5, [ROADS['Camino Blanco']], set(), set()),
        ('durgak', 'Dûrgak — La Forja', '#d9432f', 'durgak', ['Forja'], 2, 5, [RAIL['Gran Calzada de Hierro'], ROADS['Paso del Yunque']], marcas, set()),
        ('gulrunekh', 'Gulrûnekh — La Podredumbre', '#3f9b3b', 'gulrunekh', ['Podredumbre'], 2, 5, [ROADS['Puentes de Raíz 1'], ROADS['Puentes de Raíz 2'], LANES['Ruta de las Dos Orillas']],
         marcas, set()),
    ]
    zones = []
    raw = []
    for zid, name, color, slug, realms, d2, d1, corridors, extra2, extra1 in specs:
        own = realm_cells(*realms)
        dist = bfs_dist(own, d1)
        lv = [[0] * COLS for _ in range(ROWS)]
        for (c, r), d in dist.items():
            lv[r][c] = 3 if (c, r) in own else 2 if d <= d2 else 1
        for pts in corridors:
            for (c, r) in path_cells(pts):
                lv[r][c] = max(lv[r][c], 2)
        for (c, r) in extra2:
            lv[r][c] = max(lv[r][c], 2)
        for (c, r) in extra1:
            lv[r][c] = max(lv[r][c], 1)
        eid = ''
        npc = os.path.join(WORLD, 'npcs', slug + '.md')
        if os.path.exists(npc):
            m = re.search(r'^id:\s*(.*)$', open(npc, encoding='utf-8').read(), re.M)
            eid = m.group(1).strip() if m else ''
        far = bfs_dist(own, COLS + ROWS)
        raw.append((lv, far))
        zones.append({'id': zid, 'name': name, 'color': color, 'entity': eid, 'levels': [''.join(str(v) for v in row) for row in lv]})
    # sin zonas en disputa: cada hexágono es de UN solo Soberano (el de mayor nivel; a igual nivel, el más cercano a su dominio),
    # y todo hexágono —también el sur, las Arenas y el mar— pertenece a alguno (como mínimo, presencia).
    INF = 10 ** 6
    owner = [[-1] * COLS for _ in range(ROWS)]
    level = [[0] * COLS for _ in range(ROWS)]
    for r in range(ROWS):
        for c in range(COLS):
            best = max(range(len(zones)), key=lambda i: (raw[i][0][r][c], -raw[i][1].get((c, r), INF), -i))
            owner[r][c] = best
            level[r][c] = max(1, raw[best][0][r][c])
    for i, z in enumerate(zones):
        z['levels'] = [''.join(str(level[r][c]) if owner[r][c] == i else '0' for c in range(COLS)) for r in range(ROWS)]
    return zones


def write_map(pins):
    doc = {
        'format': 1, 'image': '',
        'grid': {'type': 'none', 'size': 70.0, 'offset': [0.0, 0.0], 'color': '#ffffff', 'opacity': 0.25},
        'scale': {'unit': 'km', 'units_per_pixel': round(KM_PER_HEX / (SQRT3 * SIZE), 4), 'units_per_cell': KM_PER_HEX},
        'pins': [], 'tokens': [], 'strokes': strokes(),
        'fog': {'enabled': False, 'initial': 'hidden', 'ops': []},
    }
    ents = load_entities()
    by = entity_lookup()
    allpins = []
    linked = set()
    for text, px, py, icon, color in pins:   # los lugares con nombre propio enlazan con su ficha
        e = by.get(fold(PLACE_ALIASES.get(text, text)))
        if e:
            linked.add(e[0])
        allpins.append((text, px, py, icon, color, e[0] if e else ''))
    for eid, name, aliases, icon, (c, r) in ents:   # el resto de los lugares, con el icono de su tipo
        if eid in linked:
            continue
        px, py = cell_center_px(c, r)
        allpins.append((name, px, py, icon, '#e0b84a', eid))
    for text, x, y, icon in LABELS + HAZARDS:
        px, py = to_px(x, y)
        allpins.append((text, px, py, icon, '#ffffff' if icon == 'label' else '#e0b84a', ''))
    for i, (text, px, py, icon, color, target) in enumerate(allpins):
        p = {'id': 'p%02x%03d' % (i // 256, i % 256), 'x': round(px, 1), 'y': round(py, 1), 'icon': icon, 'label': text}
        if target:
            p['target'] = target
        if color != '#e0b84a':
            p['color'] = color
        doc['pins'].append(p)
    doc['image_size'] = [int(SIZE * (2 + 1.5 * (COLS - 1)) + 0.999), int(SQRT3 * SIZE * (ROWS + 0.5) + 0.999)]
    path = os.path.join(WORLD, 'maps', 'mapa-del-mundo.map.json')
    zones = None
    old_routes = None
    if os.path.exists(path) and '--routes' not in sys.argv:   # los caminos y ríos también se editan en la app: no se pisan
        try:
            old_routes = json.load(open(path, encoding='utf-8')).get('hex', {}).get('routes')
        except ValueError:
            pass
    if os.path.exists(path) and '--zones' not in sys.argv:   # las zonas se editan en la app (herramienta Zonas): no se pisan
        try:
            old = json.load(open(path, encoding='utf-8')).get('hex', {}).get('zones')
            if old and all(len(z['levels']) == ROWS and all(len(row) == COLS for row in z['levels']) for z in old):
                zones = old
                print('zonas: se conservan las del mapa existente (usar --zones para regenerarlas)')
        except (ValueError, KeyError):
            pass
    doc['hex'] = {'style': 'classic', 'cols': COLS, 'rows': ROWS, 'size': SIZE, 'tiles': '../Tiles',
                  'cells': [''.join(b + f for b, f in row) for row in cells], 'zones': zones or make_zones()}
    doc['hex']['routes'] = old_routes if old_routes else routes()
    os.makedirs(os.path.join(WORLD, 'maps'), exist_ok=True)
    with open(path, 'w', encoding='utf-8', newline='') as fh:
        json.dump(doc, fh, ensure_ascii=False, indent=1)
    md = os.path.join(WORLD, 'maps', 'mapa-del-mundo.md')
    if not os.path.exists(md):
        with open(md, 'w', encoding='utf-8', newline='') as fh:
            fh.write('\n'.join([
                '---', 'id: mapa-del-mundo-7c3e', 'type: map', 'name: "Mapa del mundo"',
                'summary: "Borrador hexagonal del mundo: un mar interior (el Mar de Sal), Europa, la península arábiga y parte de Rusia."',
                'tags: [mapa, borrador]', 'fields:', '  map_data: "maps/mapa-del-mundo.map.json"', '---', '',
                '# Mapa del mundo', '',
                'Borrador esquemático hecho con la herramienta de mapas hexagonales (1 hexágono ≈ %d km).' % KM_PER_HEX,
                'Generado por `scripts/worldmap/generar_mundo.py`; se puede retocar a mano en la app.', '']))
    return doc


def preview(path):
    from PIL import Image
    tw = 64
    th = int(tw * 207 / 238)
    W = int(tw * 0.75 * (COLS - 1) + tw) + 4
    H = int(th * (ROWS + 0.5)) + 4
    img = Image.new('RGBA', (W, H), (40, 40, 44, 255))
    cache = {}
    for r in range(ROWS):
        for c in range(COLS):
            b, f = cells[r][c]
            key = (b, f)
            if key not in cache:
                n, fn = FEATS[f]
                p = os.path.join(TILES, '%d-%s_%s.png' % (n, BIOMES[b], fn))
                cache[key] = Image.open(p).convert('RGBA').resize((tw, th), Image.LANCZOS) if os.path.exists(p) else None
            t = cache[key]
            if t is None:
                continue
            x = int(c * tw * 0.75) + 2
            y = int((r + (0.5 if c & 1 else 0)) * th) + 2
            img.paste(t, (x, y), t)
    img.convert('RGB').save(path)


if __name__ == '__main__':
    build()
    pins = place_all()
    apply_entities()
    demoted = enforce_landmarks()
    if demoted:
        print('lugares singulares sin ficha, bajados a terreno:', len(demoted), [(cname(c, r), f) for c, r, f in demoted][:12])
    doc = write_map(pins)
    counts = {}
    for row in cells:
        for _, f in row:
            counts[f] = counts.get(f, 0) + 1
    print('celdas: %d  pins: %d  trazos: %d' % (COLS * ROWS, len(doc['pins']), len(doc['strokes'])))
    print('agua: %d%%' % (100 * counts.get('~', 0) // (COLS * ROWS)))
    if '--preview' in sys.argv:
        preview(sys.argv[sys.argv.index('--preview') + 1])
