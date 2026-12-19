# Archive — Norme des processors et niveau d'exécution (branche `processors-rework`)

Document **figé** : il n'est plus tenu à jour. Il garde ce qu'une session neuve doit savoir du chantier sans relire ses conversations. Il réunit deux WIP menés sur la même branche : *ComBus processors* et *RunLevel manager*. Le concept et la doc sont dans la doc du projet, en anglais : [chaînes de traitement](../processing_chains.md), [syntaxe `.cbchain`](../configuration/cbchain_syntax.md), [les chaînes en détail](../../src/core/system/combus/processors/chains.md), [les processors](../../src/core/system/combus/processors/README.md), [module runlevel](../../src/core/system/modules/runlevel/README.md), [module clé](../../src/core/system/modules/key/README.md). L'historique détaillé est dans git (`git log main..processors-rework`, 86 commits avant la clôture).

Archivé le 2026-12-19. État : tout est commité et poussé, la validation interne est verte (§4) ; mergé dans `main` le 2026-12-19 (`925f11e`, `--no-ff`), branche supprimée. Point de test : le tag annoté `test/processors-rework-2026-12-19`. Ouvert le 2026-12-08 (le WIP processors existait depuis le 2026-10-25, le WIP RunLevel depuis le 2026-12-14).

---

## 1. Ce que le chantier a livré

**Les processors.**
- Un contrat publié (README des processors) : config constante, `dynCfg` = la même config en RAM, état privé qui part de zéro, l'heure par `cb_now_ms()`, une fenêtre de temps = un drapeau et un départ (passage de `millis()` à zéro sain), une étape pure, une donnée partagée = un producteur.
- Le pipeline en 32 bits signés ; un channel `zeroAt: neutral` est lu centré (0 au neutre), toute sortie est écrêtée à 0..65535. Les sticks, `TRACTION_BUS`, `STEERING_BUS`, `DUMP_BUS` sont centrés.
- Les fiches dans le Doxygen des headers (`@cbproc`, `@cbblock`, `@range`), lues par le builder (`proc_sheet.py`).
- Les **blocs** : une logique écrite pour un usage, avec son état et ses champs (`@reads`, `@writes`), que la chaîne lie aux bus. `cb_rev_stick_brake_update` (le frein d'inversion, neutre obligatoire au-dessus de la première, frein d'urgence), `traction_update` (inertie, roue libre, masse), `cb_two_speed_update` (deux vitesses de la dumper), `sim_switch_update`.
- Les processors couplés par pointeurs (`cb_brake`, `cb_cruise`, `cb_gear`, `gear_fsm`) sont rangés en `.cbpro.bak`, hors du build : exemples à réécrire en blocs.
- Les filets : `test_processors` (chaque processor et bloc du cœur), `test_chains_volvo` (les vraies chaînes de la dumper, de bout en bout, sur une heure truquée).

**Les chaînes (`.cbchain`).**
- Une chaîne par sous-système, un `in`, un `out`. Le corps (tous niveaux), puis `processing` et `simulation` (niveau `sim` seulement), en étapes ou en bloc. Les niveaux `minimal` et `sim`, choisis par `SIM_ENABLE_CTRL` (chaîne `sim_switch`).
- La pile de chaque boucle (`chain_runner`) et l'**instantané** : le fil d'une chaîne est lu en direct, tout autre bus dans la copie prise en début de boucle, après le système. Une boucle de retard entre deux chaînes, l'ordre ne compte pas.
- Un bus, un auteur ; le `in` d'une chaîne est une entrée ou son propre bus ; `in: none` pour une chaîne sans graine.
- Le remplacement par couche, étage par étage : module du cœur (`core/system/modules/`), cœur, type, machine. `protected:` (`none`, `chain`, `config`, `full`), vérifié contre **toutes** les couches du dessous (trouvé par le monkey des chaînes : une copie intermédiaire sans `protected:` l'ouvrait).
- `requires` par chaîne, par section, par étape ; un channel sous `requires` n'est nommé que par ce qui a le même drapeau.
- Les valeurs d'enum par leur nom (`RunLevel::IDLE`), dans les `.cbchain` comme dans le `value` d'un `.cb` ; les contrats hachent le nombre.
- L'étape nommée par sa clé (`- abs:` puis ses champs), la forme `name:` reste lue.
- Les fichiers d'une machine (`machines/config/machines/<x>/`) ne sont lus que par ses builds (`MACHINE_<X>`) ; le flag de la Volvo est devenu `MACHINE_VOLVO_A60H_BRUDER`.
- La dumper a sept chaînes (`steering`, `dump`, `brake`, `traction`, `gear`, `horn`, `sim_switch`) ; le poste de conduite au catalogue (`GEAR_CTRL`, `GEAR_SUB_CTRL`, `CRUISE_CTRL`, `SIM_ENABLE_CTRL`), `TRACTION_BUS` et `ENGINE_RPM_BUS` ; `DIRECTION_BUS` honnête (−1, 0, +1).
- `EnvCfg` n'a plus de chaînes écrites à la main (`inputChain`, `simChain` retirés).

**Le niveau d'exécution.**
- Le module `core/system/modules/runlevel/` : la chaîne du runlevel en `.cbchain`, protégée (`chain`). La règle d'accès à `RUNLEVEL` est écrite dans son README.
- `HALT` devient **`SHUTDOWN`, l'extinction du nœud** : plus rien n'est piloté, l'état sûr est celui du matériel, seul le nœud fautif s'éteint, seul un reset matériel en sort. Tenu par `shutdown_hold`. `RESET` est retiré de l'énumération.
- `POWER_SW` (`HAS_POWER_SWITCH`) : levé en `SHUTDOWN`, pour couper l'alimentation (relais). Essayé par le propriétaire sur le camion : alimentation de puissance coupée, `SHUTDOWN` tient.
- Le délai d'inactivité (2 min au repos en `RUNNING`) passe par la clé, la veille (15 min en `IDLE`) par la chaîne du runlevel ; `main.cpp` n'a plus de délai.
- La table des feux par niveau est vérifiée sur `RunLevel::COUNT` (module feux non branché, voir le WIP Light rework).

**La clé.**
- Le module `core/system/modules/key/` : un bloc (`cb_key_update`) dans une chaîne du corps, protégée (`chain`). États ÉTEINTE, DEMANDÉE, EN MARCHE.
- `KEY_BTN` porte des **impulsions** : une courte (relâchée avant le seuil) démarre, au relâchement ; une longue (qui atteint le seuil) arrête. Le seuil `longPressMs` vaut 200 ms par défaut (une source logique), 3000 ms sur la Volvo (un humain). Un interrupteur est émulé par sa source : 60 ms vers le haut, 300 ms vers le bas. **La télécommande ne garde aucun état** ; c'est la machine qui le stocke.
- La demande est refusée (retour à ÉTEINTE) si le niveau reste `IDLE` 100 ms (entrée tenue, faute douce) ; elle est consommée quand la machine s'arrête. Une boucle plus longue qu'une impulsion courte est signalée au journal.

## 2. Règles (validées)

Elles sont dans la doc anglaise, chacune à sa place ; cette archive ne les recopie pas :
- les règles d'un processor et d'un bloc : [README des processors](../../src/core/system/combus/processors/README.md) ;
- la pile, l'instantané, les auteurs, le remplacement et la protection : [les chaînes en détail](../../src/core/system/combus/processors/chains.md) ;
- l'écriture d'une chaîne et les erreurs du build : [syntaxe `.cbchain`](../configuration/cbchain_syntax.md) ;
- qui écrit `RUNLEVEL`, ce qu'est `SHUTDOWN` : [module runlevel](../../src/core/system/modules/runlevel/README.md) ;
- les impulsions et les états de la clé : [module clé](../../src/core/system/modules/key/README.md).

## 3. Décisions et pistes écartées

| Écarté | Pourquoi | Remplacé par |
|---|---|---|
| Trois étages de channels (`*_CTRL` du poste de conduite) et « une chaîne ne lit jamais une voisine » (2026-12-11) | trop de channels, une règle difficile à tenir | une chaîne par sous-système et l'instantané (2026-12-12, 2026-12-15) |
| Fixer l'ordre des chaînes, ou les lire en direct | chaque nouvelle chaîne devrait trouver sa place ; une lecture directe dépend de qui a tourné avant | l'instantané, une boucle de retard assumée |
| Remettre chaque sortie à sa valeur sûre à chaque boucle | chaque chaîne écrit sa sortie, la perte de la manette remet déjà les entrées au repos, et la mémoire d'une chaîne sur son propre bus serait effacée | rien |
| Liens entre processors par pointeurs ou par références (`ref:`), signaux de chaîne | la dépendance d'ordre que l'instantané supprime | les blocs |
| Champ `@runtime` dans une config | un état dans une config | `dynCfg`, la même config en RAM |
| Routage de couches par sélecteur dans une chaîne | | les niveaux `minimal` et `sim` |
| Étage système en tête et en queue de la pile | pas nécessaire une fois les chaînes de sécurité dans le cœur, protégées | les modules du cœur protégés |
| Le cliquet de `HALT` dans `main.cpp` (`runlevel_after_halt`), un verrou de canal (`lockAt:` dans le `.cb`) | à refaire dans chaque `main` ; trop de mécanique pour un cas | `shutdown_hold` et la règle d'accès à `RUNLEVEL` |
| Une boucle minimale de `HALT` (chaînes arrêtées, `BASE` au repos), un crochet `onHalt` dans `EnvCfg`, un miroir `TOW_RUNLEVEL` sur la remorque | intrusif ; casse le cadre « tableau + compte » d'`EnvCfg` ; une couche de plus | `SHUTDOWN` = extinction, les autres nœuds réagissent par leur failsafe |
| Le sommeil définitif du processeur en `SHUTDOWN` | plus de journal ni de tableau de bord pour chercher le fautif ; un vidage qui survivrait est une idée, sans doute jamais faite | sans coupure, la machine reste en `SHUTDOWN`, drivers désactivés |
| Deux bus `KEY_START` / `KEY_STOP`, une réservation de chaîne sur deux boucles, `KEY_BTN` tenu ON/OFF par la télécommande, `-D KEY_LONG_PRESS_MS` | fragile ; un état sur la télécommande ; une config utilisateur en flag | le bloc de la clé, sa config en YAML |
| Les formats `.cbcfg` (configs nommées) et `.cbproc` (étape nommée) | pas de besoin réel ; `.cbproc` reste refusé par le builder | la config en ligne dans la chaîne |
| L'étage `source` (chaînes sans état appelées par une source) | pas construit, pas de besoin | — |

Défaut figé par le filet puis disparu : la boîte de l'ancienne simulation oscillait en marche avant (`shiftGuardMs = 0`) ; le processor est rangé en `.cbpro.bak`.

## 4. Validation (2026-12-18 et 2026-12-19)

- pytest : 1949 verts.
- Monkey de la génération à grande échelle (6000 graines, 10000 à 15999) : 18002 verts. Monkey des chaînes, écrit à ce chantier (piles synthétiques contre un oracle, vraies chaînes surchargées, générées et compilées) : 6000 graines vertes ; 6 mutants du builder mordent.
- Mutants des derniers ajouts : protection contre la voisine seule (1 échec), filtre par machine (4 mutants, de 2 à 5 échecs).
- Compilations : les 10 envs firmware, et `test_runlevel`, `test_chains_volvo`, `test_processors`, `test_remote_source` sans téléverser. Les en-têtes générés de la Volvo gardent `longPressMs = 3000`.
- Unity sur la carte de test (`e8:6b:ea:f6:ee:50`), 2026-12-19 : les 8 suites, 410 cas (`test_combus_loopback` 103, `test_peer_link` 102, `test_one_type` 4, `test_remote_link` 3, `test_runlevel` 39, `test_processors` 79, `test_chains_volvo` 44, `test_remote_source` 36).
- Banc à deux cartes (carte de test et troisième carte `f8:b3:b7:42:f2:b8`), scénarios A, B, C : 53/53 ; la troisième carte remise sur `bench_echo`.
- Les suites Unity et le banc ont tourné avant les derniers commits (renommage de `protected:`, flag de la Volvo, filtre par machine) : ceux-ci ne touchent que le builder et la doc ; les compilations et les en-têtes générés ont été revérifiés après.
- Camion (`f8:b3:b7:44:81:78`), essais du propriétaire le 2026-12-18 : la clé (appui court au relâchement, appui long de 3 s), le refus avec un stick tenu, la faute douce, `SHUTDOWN` par coupure de l'alimentation de puissance. Pas essayé : le passage automatique en `IDLE` après 2 min.

### Pour la revue indépendante

À donner tel quel à l'agent qui fait la revue en bloc ([ia-guidelines](../ia-guidelines.md) §3.7).

- **Point de départ** : `git switch --detach test/processors-rework-2026-12-19`, le dernier commit de la branche avant son merge (la branche est supprimée après le merge). Comparer avec `main` d'avant le merge : `git log --oneline <merge>^1..test/processors-rework-2026-12-19`.
- **Revues extérieures déjà faites sur ce chantier** : aucune. Les revues Kimi 02 à 09 portaient sur le link rework. Seuls essais extérieurs : ceux du propriétaire sur le camion (ci-dessus).
- **Essais internes (Claude), à rejouer** :

  | Essai | Commande | Résultat |
  |---|---|---|
  | pytest | `python -m pytest scripts/combus_builder/tests` | 1949 verts |
  | monkey de la génération | `COMBUS_MONKEY_SEEDS=6000 COMBUS_MONKEY_SEED0=10000`, sur `test_monkey_generation.py` | 18002 verts |
  | monkey des chaînes | mêmes variables, sur `test_monkey_chains.py` | 6000 graines vertes (fait en deux fois : 10000 à 12591, puis 12592 à 15999) |
  | compilations | les 10 envs firmware, puis les envs de test sans téléverser | toutes OK |
  | Unity | `pio test -e <suite> --upload-port <port> --test-port <port>`, les 8 suites | 410 cas verts |
  | banc à deux cartes | `test/two_boards/bench.py --a <carte de test> --b <carte d'écho> A B C`, avec le Python de PlatformIO | 53/53 |

- **Mutants faits** (chacun a fait échouer au moins un test, puis le code a été restauré) :
  - la protection vérifiée contre la seule couche voisine ;
  - `chain` sans effet ;
  - le contrôle du `in` d'une autre chaîne retiré ;
  - les flags des étapes ignorés ;
  - `cfg` perdu dans la forme par clé ;
  - les includes des processors retirés (échec à la compilation) ;
  - le filtre par machine : tout garder, sans majuscules, sans garde `type_`, filtre non branché ;
  - et, plus tôt sur la branche : le refus de la clé qui ne retombe jamais, le démarrage à l'appui, `stop` sans `from`, `power_sw` placé après `shutdown_hold`, le contrat qui hache le nom d'une valeur d'enum.
- **Pas testé** :
  - le passage automatique en `IDLE` après 2 min sur le camion ;
  - une machine à plusieurs cartes (aucune carte fille n'a de firmware) ;
  - `POWER_SW` sur un vrai relais (le pilote des sorties de signal n'existe pas) ;
  - un second type ou une seconde machine avec des chaînes.
- **Où regarder en priorité** :
  - `chain_layers.py` : le remplacement par couche et la protection ;
  - `chains.py` : le fil d'une chaîne et le marquage `.inPrev`, la lecture dans l'instantané ;
  - `proc_chain.cpp` et `chain_runner.cpp` : l'instantané, le reset hors `RUNNING` ;
  - `cb_key.cpp` : la machine à états et le retard d'une boucle sur `RUNLEVEL` ;
  - `runlevel.cbchain` : l'ordre des étapes, `power_sw` avant `shutdown_hold` ;
  - `machine_type.py` : le filtre par machine.

## 5. Laissé de côté, et où c'est repris

| Sujet | Où |
|---|---|
| La boîte, le régime, les sous-vitesses, le régulateur et sa sécurité, `DRIVE_STATE_BUS` sans écrivain | [WIP - Traction](<../WIP - Traction.md>) |
| Le failsafe en `.cbchain` (deux écrivains d'un contributeur, `cb_or_fn`) | [WIP - Master](<../WIP - Master.md>) §4 |
| Le pilote des sorties de signal (`POWER_SW` est sur le bus sans effet matériel) | [WIP - Master](<../WIP - Master.md>) §4 |
| La garde de l'extinction volontaire, refusée tant qu'un nœud est attelé | [WIP - Master](<../WIP - Master.md>) §4 |
| `HAS_INPUT_PROC` à retirer, `HAS_SIM_PROC` en interrupteur du builder (`HAS_PROC_SIM`) | [WIP - Master](<../WIP - Master.md>) §4 |
| La vue 6 du tableau de bord par étage, niveau et thème, avec les blocs | [WIP - Master](<../WIP - Master.md>) §4 |
| Le retrait de `layerOk()` et les restes du chemin sans table entre nœuds | [WIP - Master](<../WIP - Master.md>) §4 |
| La carte fille et `SHUTDOWN` (ce qu'elle fait quand elle perd la carte mère) | [WIP - Master](<../WIP - Master.md>) §4, à revoir |
| Le module comme « link virtuel », la promotion de `BASE` par un module (module moteur) | [WIP - Traction](<../WIP - Traction.md>) |
| Une fréquence par chaîne (`every: 50ms`), si le besoin se fait sentir | [WIP - Master](<../WIP - Master.md>) §4 |
| La passe sur le Doxygen des processors (des briefs courts et lisibles) ; les vieilles docs de vision (`processors/~README.md`, `COMBUS_PROCESSORS_ROADMAP.md`) | [WIP - Master](<../WIP - Master.md>) §4 |
| La coloration des `.cbchain` | [WIP - Master](<../WIP - Master.md>) §5 |
| Revue indépendante en batterie, sur le tag ([ia-guidelines](../ia-guidelines.md) §3.7) | [WIP - Master](<../WIP - Master.md>) §1 bis |

## 6. Reprendre après ce chantier

- Lire d'abord [WIP - Master](<../WIP - Master.md>) : le chantier suivant est la traction simulée ([WIP - Traction](<../WIP - Traction.md>), la boîte).
- Les règles de travail : `CLAUDE.md`, puis [ia-guidelines.md](../ia-guidelines.md).
- Les outils de validation sont dans `.pio/` (ignoré par git, propre à ce poste) : `build_all.sh`, `pt.sh` (pytest) ; le banc par le Python de PlatformIO (`pyserial`), pas par le venv des tests.
