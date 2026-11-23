---
id: escala-de-poder-4b19
type: lore
name: Escala de poder
aliases: [Rol y nivel de poder, Escala de amenaza]
summary: "Escala agnóstica de sistema para medir enemigos y encuentros: rol (esbirro a evento) y nivel de poder de 1 a 10, con equivalentes sugeridos en DC20, D&D 5e y Dragonbane."
tags: [reglas, bestiario, agnostico]
---

# Escala de poder

La campaña no está atada a un sistema. Cada criatura, PNJ combatiente y obstáculo de las aventuras se describe con dos datos abstractos y con una descripción clara de lo que hace. Cuando el DJ elija sistema (DC20, D&D 5e, Dragonbane u otro), traduce esos dos datos a números con la tabla de equivalentes. Más adelante GM Ledger tendrá módulos para generar las fichas completas.

## Rol

| Rol | Qué significa en la mesa |
|---|---|
| **Esbirro** | Cae con un golpe o dos. Siempre viene en grupo. Sirve para presionar, flanquear y gastar recursos. |
| **Soldado** | El enemigo estándar. Un Soldado de poder igual al nivel del grupo es un reto justo para un personaje. |
| **Élite** | Vale por dos o tres Soldados. Tiene una habilidad que cambia el combate. Suele llevar escoltas. |
| **Jefe** | El centro de un encuentro. Aguanta a todo el grupo, actúa varias veces por ronda o tiene fases. |
| **Evento** | No se vence a golpes: es un desafío de entorno o una fuerza (una marea, un coro, un Leviatán). Se resuelve con ingenio, recursos o huida. |

## Nivel de poder (1 a 10)

El nivel de poder se compara con el **nivel del grupo**. Un encuentro "justo" suma un poder total parecido al nivel del grupo por cada personaje, con estas conversiones:

- 4 Esbirros de poder N valen como 1 Soldado de poder N.
- 1 Élite de poder N vale como 2 o 3 Soldados de poder N.
- 1 Jefe de poder N vale como 4 o 5 Soldados de poder N (para un grupo de cuatro).
- Sube el encuentro un nivel de poder si el terreno ayuda a los enemigos; bájalo si los personajes preparan una emboscada.

Una aventura marca el nivel de grupo esperado (por ejemplo "1–3") y cada encuentro indica **rol + poder** de sus enemigos (por ejemplo "Soldado 2").

## Equivalentes por sistema

| Rol | DC20 | D&D 5e | Dragonbane |
|---|---|---|---|
| Esbirro | Esbirro (Minion) del nivel indicado | CR muy bajo (1/8 a 1/4), o un secuaz del bloque | Monstruo de rango bajo, 1 o 2 PV por golpe |
| Soldado | Soldado / Estándar | CR igual a la mitad del nivel del grupo, redondeando hacia arriba | Monstruo estándar, con PV y armadura propios |
| Élite | Élite | CR igual al nivel del grupo menos 1 | Monstruo dañado con 2 acciones por ronda |
| Jefe | Jefe / Legendario | CR igual al nivel del grupo más 1 a 3 | Monstruo grande, con habilidad especial cada turno |
| Evento | Peligro de entorno | Peligro o desafío de habilidad | Evento de dificultad alta |

Cada ficha de monstruo, además, puede nombrar **criaturas equivalentes** en un bestiario conocido (por ejemplo "orco de guerra de D&D", "troll de Dragonbane"). Son un punto de partida: el DJ ajusta.

## Campos en GM Ledger

Las fichas de monstruo usan `role` (esbirro, soldado, élite, jefe, evento), `power` (1 a 10) y `equivalents` (texto libre con equivalentes por sistema). Los campos de reglas de un sistema concreto (`cr`, `hp`, `ac`, `attacks`) son opcionales y quedan para los módulos futuros.

Véase también [[Bestiario: cómo usar los monstruos]] y [[Reglas DC20: Reputación]].
