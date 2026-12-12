# WIP - Traction module

Cahier des charges de la **traction simulée** du dumper : le premier ensemble à utiliser la pile d'exécution figée le 2026-12-12 ([WIP ComBus processors](<WIP - ComBus processors.md>) §5.9). Ouvert le 2026-12-11, réécrit le 2026-12-12 selon cette norme. Public : le propriétaire, qui corrige les valeurs par défaut, et les sessions de travail.

Ce que cela remplace : la simulation retirée le 2026-12-11 (gaz, traction, boîte virtuelle, sous-vitesses, régulateur), qui marchait « à moitié ». Les valeurs de départ viennent de cette ancienne simulation (git : `1b6d6cd^`, `volvo_A60H_bruder/combus/processors/sim/`) et de `core/config/hw/simulation_presets.h`.

---

## 1. Découpage en sous-systèmes

Chaque ligne est un `.cbchain` (une chaîne, un `in`, un `out`). `minimal` ne fait tourner que le traitement (section `processing`) ; `sim` y ajoute la simulation (section `simulation`).

| Sous-système | `in` → `out` | Traitement (tous niveaux) | Simulation (`sim` seulement) |
|---|---|---|---|
| `traction` | stick de gaz → `TRACTION_BUS` (signé) | recopie : le stick signé est la demande | **module `traction`** |
| `brake` | stick de frein → `BRAKE_BUS` | `abs`, `scale` : 0 à `CbusMaxVal` | chaîne : fusionne le freinage d'inversion (stick de gaz opposé au mouvement), écrit `BRAKING` |
| `cruise` | bouton de régulateur → `CRUISE_CTRL` (vitesse tenue, 0 = coupé) | — | chaîne de processors (voir D1) |
| `gear` | stick de gaz → `GEAR_CTRL` (rapport choisi, 1 à N) | — | chaîne : choix automatique par régime et hystérésis |
| `subgear` | boutons → `SUBGEAR_CTRL` (0 à 3) | — | chaîne : compteur |
| `sim_switch` | bouton de conduite directe → `SIM_ENABLE_CTRL` | bascule | — |

Tous les autres sous-systèmes du dumper (direction, benne, klaxon, feux) sont des chaînes de recopie au traitement, avec leurs rampes en simulation pour la direction et la benne.

## 2. Le module `traction`

Une seule pièce, car l'inertie, la boîte, le régime et les sous-vitesses se lisent entre elles et qu'un module ne lit pas un autre module du même étage.

| Lit | Écrit |
|---|---|
| `TRACTION_BUS` (la demande signée du traitement, ce tour) | `TRACTION_BUS` (vitesse appliquée aux roues) |
| `TRACTION_BUS@prev` (la vitesse appliquée au tour d'avant) | `ENGINE_RPM_BUS` |
| `BRAKE_BUS` (chaîne `brake`, même étage) | `GEAR_BUS` (rapport engagé) |
| `GEAR_CTRL`, `SUBGEAR_CTRL`, `CRUISE_CTRL` (chaînes du même étage) | |
| `RUNLEVEL` | |

Ses parties internes (inertie, boîte, sous-vitesses) sont des **fonctions pures, chacune dans son fichier et testée seule** ; le module ne fait que les enchaîner.

## 3. Comportements de la v1 (valeurs par défaut, à corriger)

Tout ce qui suit s'applique au niveau `sim`. Les chiffres viennent de l'ancienne simulation.

| Fonction | Comportement | Valeur de départ |
|---|---|---|
| Inertie | la vitesse des roues rejoint la demande par pas, comme un camion lourd | +1 % tous les 50 ms (0 à 100 % en 5 s) |
| Roue libre | demande relâchée : décélération douce | −1 % tous les 50 ms |
| Frein | `BRAKE_BUS` augmente la décélération, proportionnellement | jusqu'à 100 % par pas à pédale pleine |
| Inversion | le sens des roues suit la demande **à l'arrêt, 400 ms plus tard** ; entre-temps on freine (la chaîne `brake` fournit la force) | 400 ms |
| Boîte automatique | 6 rapports (D16J), passage au régime avec hystérésis, choisi par la chaîne `gear` | montée 1750 à 1850 tr/min (2100 au 6e), descente 700 à 1200 |
| Rapports | rapport de pont par vitesse | 168, 250, 333, 496, 670, 1000 ‰ |
| Régime | `ENGINE_RPM_BUS` = vitesse des roues × 1000 / rapport ; 0 à l'arrêt (le son ajoute le ralenti) | |
| Passage de rapport | l'accélération est gelée, le régime glisse de sa valeur au passage vers sa valeur naturelle | 500 ms |
| Temps d'accélération par rapport | plus le rapport est haut, plus l'accélération est lente | 5, 9, 22, 49, 114, 225 ms par pas |
| Frein moteur | demande relâchée : la décélération dépend du rapport (plus fort en bas) | à régler sur le camion |
| Masse | un seul paramètre qui multiplie les temps d'inertie | 1,0 |
| Sous-vitesses | `SUBGEAR_CTRL` 1 à 3 : rapport 1 forcé, plafond de vitesse, rampe plus lente | 20 %, 40 %, 60 % ; 500, 300, 150 ms |
| Régulateur | `CRUISE_CTRL` : le module suit le plus grand de la demande et de la vitesse tenue ; un coup de stick au-dessus la relève | |
| Hors `RUNNING` | états remis à zéro à chaque tour (règle 7 du §5.9) | |

**Exigence de sécurité du régulateur** : il s'annule au **frein**, au stick de gaz **arrière**, à tout changement de sens, et dès que la machine n'est plus en `RUNNING`. Il ne peut jamais redémarrer tout seul après une annulation. La chaîne `cruise` lit directement les sticks et `RUNLEVEL` ; elle publie sa vitesse tenue dans `CRUISE_CTRL`.

**Hors v1** : pente et charge, patinage, différentiel entre moteurs, aide à la descente, choix manuel du rapport par boutons (`GEAR_UP_BTN` et `GEAR_DOWN_BTN` restent sans effet ; la chaîne `gear` les prendra plus tard).

## 4. À trancher

| # | Question | Proposition |
|---|---|---|
| D1 | Forme du régulateur | **chaîne de processors à l'étage simulation** : le module `traction` lit alors sa sortie (une chaîne tourne avant un module). Le poser au traitement obligerait à le faire tourner aussi en `minimal`, où il n'a aucun effet. S'il devient trop lourd pour des étapes, on en fait un module au traitement. |
| D2 | Réglages | v1 : profil C++ `constexpr` dans la config du type (`kGearShift_VolvoD16J` existe) ; un `.cbcfg` quand ce format sera fait. |
| D3 | Noms et portée | `HORN_BUS`, `LIGHTS_BUS`… et le fait que les demandes entre sous-systèmes (`CRUISE_CTRL`, `GEAR_CTRL`, `SUBGEAR_CTRL`) restent hors du fil : à l'inventaire des channels (§5.9). |

## 5. Tests

Unity sur la carte, horloge simulée (`cb_time_set_source`), sans câblage. Un test par ligne du §3 et de l'exigence de sécurité, plus :

- `minimal` : `TRACTION_BUS` égale le stick signé, sans que la simulation tourne ;
- toute sortie reste bornée à 0 à `CbusMaxVal` (ou à la plage signée du bus) ;
- passage de `sim` à `minimal` en cours de mouvement : pas de saut des roues, états remis à zéro ;
- régressions déjà vues : un garde de passage à 0 ms ne doit pas figer la rampe ; un stick qui ne revient pas exactement au neutre ne doit pas faire osciller le sens ; aucune fenêtre de temps en date absolue (passage de `millis()` à zéro).

Côté builder (pytest) : les règles de lecture et d'auteur du §5.9, la photo `@prev`, la fiche `@cbmodule`.

## 6. Ordre de travail

Après l'ordre de mise en production du builder (WIP processors §5.9, points 1 à 4) :

1. Fiche `@cbmodule` et appel du module par le `chain_runner`.
2. `traction` en `minimal` (recopie du stick signé), puis module squelette en `sim` qui reproduit cette recopie.
3. Inertie, roue libre, frein (chaîne `brake` en simulation), masse, inversion à 400 ms.
4. Boîte (chaîne `gear`), régime, passage de rapport, frein moteur.
5. Sous-vitesses.
6. Régulateur et son annulation.

Chaque étape : tests Unity verts, puis essai du propriétaire sur le camion, roues levées, avant la suivante.

<!-- EOF WIP - Traction module.md -->
