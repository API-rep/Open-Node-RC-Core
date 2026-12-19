# WIP - Traction

Cahier des charges de la **traction simulée** du dumper : le premier ensemble à utiliser la pile d'exécution figée le 2026-12-12 ([chaînes en détail](../src/core/system/combus/processors/chains.md)). Ouvert le 2026-12-11, réécrit le 2026-12-12 selon cette norme. Public : le propriétaire, qui corrige les valeurs par défaut, et les sessions de travail.

Ce que cela remplace : la simulation retirée le 2026-12-11 (gaz, traction, boîte virtuelle, sous-vitesses, régulateur), qui marchait « à moitié ». Les valeurs de départ viennent de cette ancienne simulation (git : `1b6d6cd^`, `volvo_A60H_bruder/combus/processors/sim/`) et de `core/config/hw/simulation_presets.h`.

---

## 1. Découpage en sous-systèmes

Chaque ligne est un `.cbchain` (une chaîne, un `in`, un `out`). Le **corps** (en tête de fichier) tourne à tous les niveaux : c'est le `minimal`. `processing` et `simulation` ne tournent qu'au niveau `sim`, dans cet ordre.

| Sous-système | `in` → `out` | Corps (tous niveaux) | `processing` (`sim`) | `simulation` (`sim`) |
|---|---|---|---|---|
| `traction` | stick de gaz → `TRACTION_BUS` (signé) | recopie du stick ; `cb_sign_fn` écrit le sens du stick sur `DIRECTION_BUS` | — | **bloc `traction_update`** : coupe la demande par le frein, écrit la direction réelle des roues sur `DIRECTION_BUS` |
| `brake` | stick de frein → `BRAKE_BUS` | `abs`, `scale` : la pédale | **bloc `cb_rev_stick_brake_update`** (cœur) : le plus grand de la pédale et du frein d'inversion, tenu en plein à l'arrêt jusqu'au neutre | — |
| `cruise` | bouton de régulateur → `CRUISE_CTRL` (vitesse tenue, 0 = coupé) | `body: none` | — | chaîne de processors (voir D1) |
| `gear` | stick de gaz → `GEAR_CTRL` (rapport choisi, 1 à N) | `body: none` | — | chaîne : choix automatique par régime et hystérésis |
| `subgear` | boutons → `GEAR_SUB_CTRL` (0 à 3) | `body: none` | — | chaîne : compteur |
| `sim_switch` | bouton de conduite directe → `SIM_ENABLE_CTRL` | bascule | — | — |

Tous les autres sous-systèmes du dumper (direction, benne, klaxon, feux) sont des corps de recopie, avec leurs rampes en `simulation` pour la direction et la benne.

**Fait le 2026-12-13** : `traction` (corps, bloc squelette : la demande coupée par le frein, la direction réelle) et `brake` (corps, bloc `cb_rev_stick_brake_update`) tournent, avec `DIRECTION_BUS` honnête (−1, 0, +1, les autres valeurs réservées). La logique du sens tenu est **privée au bloc de frein** : `traction` ne la connaît pas. Restent : l'inertie, la boîte, les sous-vitesses et le régulateur, dans l'ordre du §6.

## 2. Le bloc `traction_update`

Un seul bloc, car l'inertie, la boîte, le régime et les sous-vitesses se lisent entre elles et qu'un bloc ne lit pas un autre bloc du même étage.

| Lit | Écrit |
|---|---|
| `TRACTION_BUS` (la demande du corps : le stick signé, ce tour) | `TRACTION_BUS` (vitesse appliquée aux roues) |
| `BRAKE_BUS` (la pédale et le frein d'inversion, ce tour) | `DIRECTION_BUS` (la direction réelle : −1, 0, +1) |
| `GEAR_CTRL`, `GEAR_SUB_CTRL`, `CRUISE_CTRL` (chaînes du même étage) | `ENGINE_RPM_BUS` |
| `RUNLEVEL` | `GEAR_BUS` (rapport engagé) |

Il ne connaît pas le stick de frein, ni la logique du sens tenu : le frein d'inversion arrive déjà fait dans `BRAKE_BUS`, la demande n'est jamais mise à zéro, c'est le frein qui l'arrête.

Ses parties internes (inertie, boîte, sous-vitesses) sont des **fonctions pures, chacune dans son fichier et testée seule** ; le bloc ne fait que les enchaîner.

## 3. Comportements de la v1 (valeurs par défaut, à corriger)

Tout ce qui suit s'applique au niveau `sim`. Les chiffres viennent de l'ancienne simulation.

| Fonction | Comportement | Valeur de départ |
|---|---|---|
| Inertie | la vitesse des roues rejoint la demande par pas, comme un camion lourd. **Fait (2026-12-13)** : `accelStep` 328 (1 % d'un côté) tous les `stepMs` 50, soit 0 à 100 % en 5 s | +1 % tous les 50 ms (0 à 100 % en 5 s) |
| Roue libre | demande relâchée : décélération douce. **Fait** : `coastStep` 328 | −1 % tous les 50 ms |
| Frein | `BRAKE_BUS` coupe la demande et augmente la décélération, proportionnellement. **Fait** : `brakeStep` 3277 (10 % d'un côté par pas à pédale pleine : arrêt en environ 0,5 s ; l'ancien réglage était 100 %) | 10 % par pas à pédale pleine, à régler sur le camion |
| Inversion | le stick tiré contre le sens de marche freine (la taille du stick) tant que la machine roule ; une fois arrêtée, le frein est **tenu en plein** tant que le stick n'est pas revenu au **neutre** : plus de délai de 400 ms, la machine ne repart jamais en arrière toute seule (comme un variateur RC : frein, neutre, marche arrière). Au neutre, l'autre sens est libre à l'instant. Bloc `cb_rev_stick_brake_update` (**2026-12-13**, demande du propriétaire : sécurité, la prise en main est peu intuitive) | neutre obligatoire |
| Mode manœuvre | **remplacé par la règle hybride (4b)** : en première le freinage normal ne demande plus le neutre, la machine repart dans l'autre sens dès l'arrêt (le frein d'urgence le demande toujours) ; champ `hybrid` de la `cfg` du bloc (vrai par défaut). **Pas de bus** : c'est une préférence du pilote, qui viendra de la config de SA télécommande, par un canal de config hors temps réel (« live config », WIP lien/télécommande : wifi, BT ou ESP-NOW, pour tout ce qui n'est pas critique en temps ni propre à la machine), sous forme d'un canal BOARD de rôle `_PREF` (`BRAKE_MANEUVER_PREF`). **Reste** : la variante hybride (neutre seulement si le freinage a démarré au-dessus de la 1re, rapport retenu au début du freinage, drapeau `HAS_BRAKE_NEUTRAL_HYBRID`), avec la boîte (§6 étape 4) | `false` = neutre obligatoire |
| Frein d'urgence | le stick tiré à l'extrême contre une machine qui roule = frein plein, même si on relâche un peu le stick, jusqu'au neutre. Seuil `emergencyAt` : 90 % du stick par défaut (`cfg: {}`), à baisser avec un stick à résistance variable (plus dur en fin de course) | 90 % du stick |
| Boîte automatique | 6 rapports (D16J), passage au régime avec hystérésis, choisi par la chaîne `gear` | montée 1750 à 1850 tr/min (2100 au 6e), descente 700 à 1200 |
| Rapports | rapport de pont par vitesse | 168, 250, 333, 496, 670, 1000 ‰ |
| Régime | `ENGINE_RPM_BUS` = vitesse des roues × 1000 / rapport ; 0 à l'arrêt (le son ajoute le ralenti) | |
| Passage de rapport | l'accélération est gelée, le régime glisse de sa valeur au passage vers sa valeur naturelle | 500 ms |
| Temps d'accélération par rapport | plus le rapport est haut, plus l'accélération est lente | 5, 9, 22, 49, 114, 225 ms par pas |
| Frein moteur | demande relâchée : la décélération dépend du rapport (plus fort en bas) | à régler sur le camion |
| Masse | un seul paramètre qui multiplie les temps d'inertie. **Fait** : `massPct` (100 = 1,0, les pas sont divisés par lui) | 1,0 |
| Sous-vitesses | `GEAR_SUB_CTRL` 1 à 3 : rapport 1 forcé, plafond de vitesse, rampe plus lente | 20 %, 40 %, 60 % ; 500, 300, 150 ms |
| Régulateur | `CRUISE_CTRL` : le bloc suit le plus grand de la demande et de la vitesse tenue (`cb_max_of_two_fn`) ; un coup de stick au-dessus la relève | |
| Hors `RUNNING` | états remis à zéro à chaque tour (`combus_simulation_reset()`) | |

**Exigence de sécurité du régulateur** : il s'annule au **frein**, au stick de gaz **arrière**, à tout changement de sens, et dès que la machine n'est plus en `RUNNING`. Il ne peut jamais redémarrer tout seul après une annulation. La chaîne `cruise` lit directement les sticks et `RUNLEVEL` ; elle publie sa vitesse tenue dans `CRUISE_CTRL`.

**Hors v1** : pente et charge, patinage, différentiel entre moteurs, aide à la descente, choix manuel du rapport par boutons (`GEAR_UP_BTN` et `GEAR_DOWN_BTN` restent sans effet ; la chaîne `gear` les prendra plus tard).

## 4. À trancher

| # | Question | Proposition |
|---|---|---|
| D1 | Forme du régulateur | **chaîne de processors à l'étage simulation** : le bloc `traction_update` lit alors sa sortie (une chaîne tourne avant un bloc). Le poser au corps obligerait à le faire tourner aussi en `minimal`, où il n'a aucun effet. S'il devient trop lourd pour des étapes, on en fait un bloc. |
| D2 | Réglages | v1 : profil C++ `constexpr` dans la config du type (`kGearShift_VolvoD16J` existe) ; un `.cbcfg` quand ce format sera fait. |
| D3 | Noms et portée | `HORN_BUS`, `LIGHTS_BUS`… et le fait que les demandes entre sous-systèmes (`CRUISE_CTRL`, `GEAR_CTRL`, `GEAR_SUB_CTRL`) restent hors du fil : à l'inventaire des channels. |

## 5. Tests

Unity sur la carte, horloge simulée (`cb_time_set_source`), sans câblage. Un test par ligne du §3 et de l'exigence de sécurité, plus :

- `minimal` : `TRACTION_BUS` égale le stick signé, sans que la simulation tourne ;
- toute sortie reste bornée à 0 à `CbusMaxVal` (ou à la plage signée du bus) ;
- passage de `sim` à `minimal` en cours de mouvement : pas de saut des roues, états remis à zéro ;
- régressions déjà vues : un garde de passage à 0 ms ne doit pas figer la rampe ; un stick qui ne revient pas exactement au neutre ne doit pas faire osciller le sens ; aucune fenêtre de temps en date absolue (passage de `millis()` à zéro).

Côté builder (pytest) : les règles de lecture et d'auteur des chaînes, l'instantané (lecture par défaut des autres chaînes), la fiche `@cbblock`.

## 6. Ordre de travail

Après la mise en production du builder des chaînes (norme des processors, close le 2026-12-19) :

1. Fait : la fiche `@cbblock` et l'appel des blocs par le `chain_runner`.
2. Fait : `traction` en `minimal` (recopie du stick signé), et le bloc squelette en `sim`, qui coupe la demande par le frein.
3. Fait : l'inversion avec retour au neutre obligatoire et le frein d'urgence (bloc `cb_rev_stick_brake_update`), l'inertie, la roue libre et la masse (bloc `traction_update`, 2026-12-13). Une machine qui entre en `sim` en roulant ne saute pas : le premier appel prend la demande comme vitesse.
4. Boîte (chaîne `gear`), en trois tranches :
   - **Cadre (précisé par le propriétaire, 2026-12-13)** : une machine qui embarque une **vraie boîte mécanique** (la chargeuse : boîte manuelle, un switch à la main) fait arriver son rapport sur `GEAR_BUS` par une entrée, en `minimal` comme en simulation, sans échelle (la boîte réelle fait l'échelle) ; une boîte réelle peut avoir un seul rapport. **La Volvo n'a pas de boîte** : c'est le **simulé de base du type de machine** qui lui donne deux vitesses silencieuses, 0 à 50 % (réglable, `lowUpTo`) puis 0 à 100 % de la vitesse max. Le résultat final est celui de l'inertie seule (le stick couvre toute la plage) ; le passage de la première à la seconde ne se voit qu'au tableau de bord et dans l'effet « repassage par le zéro » ou non après un frein d'urgence. **Cas ouvert** : une boîte mécanique *simulée* (chargeuse en simulation) : reprendre les rapports réels de la boîte pour calculer le régime moteur, et un effet de passage (surtout pour le son).
   - **4a. Fait (2026-12-13), à essayer sur le camion** : le bloc de cœur `cb_two_speed_update`, à l'étage `processing` de la chaîne `gear` (`body: none` : rien en `minimal`). Il lit la vitesse des roues (`speed: TRACTION_BUS`, sa taille seule) et écrit `GEAR_BUS` : 1 (basse) jusqu'à `lowUpTo` (le défaut du bloc : 200 ‰ = 20 % ; **500 ‰ = 50 % sur la chaîne de la dumper**, les 20 % essayés sur le camion le 2026-12-13 étaient insuffisants), 2 (haute) au-dessus, retour en basse `hysteresis` (20 ‰) plus bas pour ne pas osciller. **Rien n'est simulé du passage** : pas de creux de couple, pas d'échelle sur le stick, pas de bouton. **Le bouton de simulation n'est pris qu'à zéro** (rappel de l'ancien firmware) : bloc `sim_switch_update` de la dumper, qui perd l'appui tant qu'un stick (gaz, direction, benne) ou la pédale est hors de la bande de zéro (`restBand` 655 = 2 %), ou que la machine roule encore (`DIRECTION_BUS` ≠ 0).
   - **4b. Frein hybride. Fait (2026-12-13)** : le bloc de frein lit `GEAR_BUS` (champ `gear`) ; en première (les manœuvres, jusqu'à `lowUpTo` : 50 % sur la dumper) un coup de stick arrière freine puis la machine repart à l'envers sans passer par le neutre ; **au-dessus, le neutre est obligatoire** ; **en première le frein d'urgence lui-même ne l'exige pas** (frein plein tant que ça roule, puis repart à l'envers : les deux premières, avant et arrière). Le rapport qui compte est celui du début de la pression : si la boîte repasse en première pendant le freinage, le frein reste tenu. `hybrid: false` (champ de `cfg`) remet le neutre obligatoire dans tous les rapports ; il remplace `maneuver`. Pas de drapeau de compilation : un champ de `cfg` suffit.
   - **4c. Boîte mécanique simulée** (étage `simulation`, bloc `gear_update` de la dumper, preset C++ constexpr repris de `kVolvoD16J_steps`) : pour une vitesse de roues donnée plusieurs rapports sont possibles ; chacun a une **fenêtre de régime jouable** (`rpmMin`, `rpmMax`) et la boîte **choisit parmi les jouables** selon une politique. Automatique : politique moyenne, `policyPct` 50 % en `cfg` constexpr (0 = le plus bas jouable, régime haut ; 100 = le plus haut, régime bas), à remplacer plus tard par un bus de charge (retour de télémétrie : la consommation du moteur fait baisser le rapport virtuel). Séquentielle : les boutons +/− changent de rapport, avec l'effet de passage. Au passage : un creux de couple court (la traction coupe l'accélération et laisse rouler : la petite décélération entre rapports que l'ancien module n'avait pas) et un régime moteur avec sa propre inertie, qui tombe vers le régime du nouveau rapport (le son entend la chute). **En décélération, saut direct au rapport jouable le plus proche** (un seul passage, un seul creux, quel que soit le nombre de rapports sautés) ; la montée reste d'un rapport à la fois. L'ancien module (`processors/modules/gear/`, huit fonctions de processeur à états partagés, gel de 1000 ms) sert d'inspiration, on ne le reprend pas.
   - Ensuite : le frein moteur.
5. Sous-vitesses.
6. Régulateur et son annulation.

Chaque étape : tests Unity verts, puis essai du propriétaire sur le camion, roues levées, avant la suivante.

<!-- EOF WIP - Traction.md -->
