# WIP - RunLevel manager

Le gestionnaire du niveau d'exécution : ce qui décide, tient et applique le `RunLevel` d'une machine. Ouvert le 2026-12-14, à partir du cliquet de `HALT` ([WIP ComBus processors](<WIP - ComBus processors.md>) §2.11) : en le posant, on a vu que `main.cpp` fait déjà le travail d'un gestionnaire sans en avoir la forme.
Public : le propriétaire et les sessions de travail. En français tant que le chantier est ouvert.

## 1. Pourquoi un gestionnaire

`main.cpp` appelle déjà deux gestionnaires : `sys_manager_update` (point 1, le système) et `chain_runner` (point 2, la pile des chaînes). Le troisième, la section 3 (« RunLevel state machine »), est resté un `switch` de `main`. Il y mélange trois métiers :
- **suivre** le niveau : `lastRunLevel`, `isNewRunLevel`, `stateTM` ;
- **garder ses règles** : `HALT` est final, ce qui peut changer de niveau, ce qui l'empêche ;
- **réagir** : arrêter, réveiller, désactiver les drivers, endormir, journaliser.

Un gestionnaire en `machines/system/` (comme `sys_manager` et `chain_runner` : il touche aux drivers de la machine) laisse `main.cpp` à trois appels. Le propriétaire a tranché `machines/` (2026-12-14) : la mécanique de la clé, les délais et beaucoup d'autres choses y trouveront leur place ; un noyau commun à la télécommande pourra s'en détacher plus tard.

## 2. Ce que `main.cpp` contient aujourd'hui (inventaire, 2026-12-14)

| Quoi | Où (`src/machines/main.cpp`) | Ce que ça fait |
|---|---|---|
| Suivi du niveau | section 3, avant le `switch` | `lastRunLevel`, `isNewRunLevel` (capturé avant le `switch`), `stateTM` |
| `HALT` est final | juste avant `isNewRunLevel` | `runlevel_after_halt()` (`runlevel_manager.h`) : si la boucle d'avant était `HALT`, on le remet sur le bus et on réagit en `HALT` |
| `IDLE` | `case IDLE` | à l'entrée : arrêter, réveiller, désactiver les drivers ; sans clé active pendant `kSleepTimeoutMs` (15 min) → `SLEEPING` |
| `STARTING` | `case STARTING` | à l'entrée : arrêter, réveiller, activer ; passe tout de suite à `RUNNING` |
| `RUNNING` | `case RUNNING` | à l'entrée : arrêter, réveiller, activer ; puis la boucle des drivers DC (la vitesse de chaque moteur). Le délai d'inactivité n'est plus ici : c'est l'étape `idle_timeout` de la chaîne du runlevel (voir §4) |
| `TURNING_OFF` | `case TURNING_OFF` | arrêter, réveiller, désactiver ; passe tout de suite à `IDLE` (« pas de séquence d'arrêt avant l'hiver 2026 ») |
| `SLEEPING` | `case SLEEPING` | arrêter, endormir, désactiver ; rien d'autre |
| `HALT` | `case HALT` | à l'entrée, une fois : arrêter, endormir, désactiver ; rien ensuite |
| `RESET` | `case RESET` | journal seulement, personne ne l'écrit |
| valeur inconnue | `default` | écrit `HALT` |

Ce qui est **à côté** du gestionnaire, mais lui est lié :
- la **chaîne du runlevel** de la machine, écrite à la main (`volvo_A60H_bruder/.../input/runlevel_config.h`, six étapes : `halt_hold`, `failsafe`, `runlevel`, `resume`, `safe_init`, `failsafe_soft`) et la chaîne de la clé (`key_runlevel`, `KEY_ACTIVE`) ; leurs tests sont dans `test_runlevel` ;
- les **failsafe** (`failsafe_chain.cpp`, `failsafe_soft_chain.cpp`), qui publient `FAILSAFE_HARD` et `FAILSAFE_SOFT` ;
- l'**étage système** du §2.11 du WIP processors (les deux points d'appel, tête et queue) ;
- `core/system/output/output_manager.h`, déjà inclus par `main` : à voir si les réactions « arrêter / réveiller / activer les drivers » lui reviennent.

## 3. Ce que le gestionnaire pourrait porter (propriétaire, 2026-12-14)

La mécanique de la **clé** (démarrer, éteindre, le refus quand une entrée est tenue), les **délais** (veille, inactivité), la boucle minimale de `HALT`, la porte d'entrée de `HALT` et le crochet de coupure de puissance par machine ([WIP processors](<WIP - ComBus processors.md>) §2.11), les réactions par niveau.

## 4. À vérifier

- **Le délai d'inactivité de `RUNNING` : réglé (2026-12-15).** L'ancien balayage de `main.cpp` tenait pour « actifs » tous les canaux `BASE` qui s'écartaient de plus de 5 % du neutre ; or cinq canaux analogiques de la Volvo reposent loin du neutre (`BRAKE_BUS` 0, `ENGINE_RPM_BUS` 0, `GEAR_BUS` 1, `GEAR_CTRL` 0, `GEAR_SUB_CTRL` 0, relevé dans le code généré), et les feux, la simulation et le klaxon comptaient aussi : la machine était toujours « active », le délai ne se déclenchait jamais. **Remplacé** par une étape de la chaîne du runlevel, `idle_timeout` (processeur `cb_runlevel_timeout_fn`, dans `base/cb_runlevel`) : tant que le niveau est `RUNNING` et que `INPUTS_SAFE_INIT` est vrai (toutes les entrées du pilote déclarées `safeAtInit` sont au repos), le temps de sa config (2 min) compte ; fini, `IDLE`. Une entrée qui bouge, ou un autre niveau, repart de zéro : un démarrage ne retombe jamais aussitôt. C'est une notion de base du cœur : pas de `DIRECTION_BUS`, une machine sans traction l'a aussi ; les feux et la simulation ne comptent plus. À garder en tête : un régulateur de vitesse qui tient la machine sans toucher un stick devra empêcher ce délai (il lui faudra son propre signal).
- **Le délai de veille (`IDLE` → `SLEEPING`, 15 min)** reste dans `main.cpp` (`kSleepTimeoutMs`) : il fonctionne. Il pourra suivre le même motif (`cb_runlevel_timeout_fn`, `from: IDLE`, `to: SLEEPING`) avec un levier adapté.
- Si quelque chose réactive les drivers pendant `HALT` après la séquence d'arrêt (qui ne se fait qu'une fois).
- Où part exactement la transmission en fin de boucle (le lien doit continuer en `HALT`).
- `RESET` : à retirer de l'énumération (propriétaire).

## 5. Ordre de travail proposé

1. **Fait (2026-12-14)** : la graine, `src/machines/system/runlevel_manager.h` avec `runlevel_after_halt()`, appelée par `main`. Test hôte (0 échec, 7 avec un mutant) et deux tests Unity dans `test_runlevel` (à jouer sur la carte de test).
2. Déplacer le suivi, le `switch` et le cliquet dans `runlevel_manager.cpp` (`runlevel_update(bus)`), **sans changer de comportement** ; `main.cpp` n'a plus que trois appels.
3. `HALT` : retirer `halt_hold` de la chaîne de la Volvo et `RESET` de l'énumération ; la boucle minimale et le crochet par machine.
4. La clé et le refus de démarrer, les délais (revoir la règle d'inactivité du §4).
5. L'étage système en chaîne (tête et queue, §2.11), et le failsafe en `.cbchain`.

<!-- EOF WIP - RunLevel manager.md -->
