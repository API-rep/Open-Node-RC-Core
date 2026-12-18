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
| `HALT` est final | la chaîne du runlevel | `halt_hold`, première étape de la chaîne du module : une fois `HALT`, la chaîne est réservée et rien derrière ne tourne. Le cliquet de `main.cpp` (`runlevel_after_halt()`) a été **retiré le 2026-12-18** : il ne se déclenchait jamais (personne n'écrit `RUNLEVEL` par-dessus `HALT`), et il aurait fallu le recoder dans chaque `main`. La règle d'accès à `RUNLEVEL` est écrite dans le README du module |
| `IDLE` | `case IDLE` | à l'entrée : arrêter, réveiller, désactiver les drivers ; sans clé active pendant `kSleepTimeoutMs` (15 min) → `SLEEPING` |
| `STARTING` | `case STARTING` | à l'entrée : arrêter, réveiller, activer ; passe tout de suite à `RUNNING` |
| `RUNNING` | `case RUNNING` | à l'entrée : arrêter, réveiller, activer ; puis la boucle des drivers DC (la vitesse de chaque moteur). Le délai d'inactivité n'est plus ici : c'est l'étape `idle_timeout` de la chaîne du runlevel (voir §4) |
| `TURNING_OFF` | `case TURNING_OFF` | arrêter, réveiller, désactiver ; passe tout de suite à `IDLE` (« pas de séquence d'arrêt avant l'hiver 2026 ») |
| `SLEEPING` | `case SLEEPING` | arrêter, endormir, désactiver ; rien d'autre |
| `HALT` | `case HALT` | à l'entrée, une fois : arrêter, endormir, désactiver ; rien ensuite |
| ~~`RESET`~~ | — | **retiré le 2026-12-18** de l'énumération, du `switch`, du dashboard et de la table des feux ; `HALT` vaut maintenant 5 |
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
- ~~`RESET` : à retirer de l'énumération~~ : fait (2026-12-18), `HALT` = 5.

## 5. Ordre de travail proposé

1. **Fait (2026-12-14), puis retiré (2026-12-18)** : la graine `runlevel_manager.h` et son cliquet `runlevel_after_halt()`. `halt_hold`, revenu à sa place quand la chaîne est passée dans le cœur, suffit ; la règle d'accès à `RUNLEVEL` est dans `src/core/system/modules/runlevel/README.md`.
2. ~~Déplacer le suivi, le `switch` et le cliquet dans `runlevel_manager.cpp`~~ : abandonné (pas de raison forte, le `switch` reste dans `main.cpp`, le cliquet est retiré).
3. `HALT` : `halt_hold` **reste** dans la chaîne du module (décidé le 2026-12-18) ; `RESET` **retiré** (2026-12-18, `HALT` = 5 : la table des feux est vérifiée sur `RunLevel::COUNT`, le YAML nomme les niveaux par `RunLevel::X`) ; reste la boucle minimale et le crochet par machine.
4. La clé et le refus de démarrer, les délais (revoir la règle d'inactivité du §4).
5. L'étage système en chaîne (tête et queue, §2.11), et le failsafe en `.cbchain`.

## 6. La clé, un sous-système à part (décidé le 2026-12-15, propriétaire)

**Décision.** La clé sort de la chaîne du runlevel : une chaîne dédiée, `key_runlevel`, qui a ses entrées, ses réactions, et dont la seule sortie est un **levier**, `KEY_ACTIVE`, la demande de marche. Le runlevel ne sait plus d'où vient la demande : il lit un levier. Le module du niveau d'exécution devient ainsi générique, au niveau du failsafe (§ conception du WIP processors §2.11), sans étage système.

```
ENTRÉES                     CHAÎNE « CLÉ »  (HAS_IGNIT_KEY)            SORTIE
KEY_BTN (appui, maintien)   key_on        : appui → 1             ┐
INPUTS_SAFE_INIT (repos)    key_off       : maintien 3 s → 0      ├─►  KEY_ACTIVE (le levier)
RUNLEVEL (réaction)         idle_timeout  : repos 2 min → 0       │
                            key_release   : se consomme quand     ┘
                                            le niveau est IDLE, SLEEPING ou HALT

CHAÎNE RUNLEVEL : halt_hold · failsafe · start · stop · safe_init · sleep_timeout · failsafe_soft
```

**La clé se consomme.** `key_release` (processeur `cb_runlevel_release_fn`, `base/cb_runlevel`, config : un masque de niveaux) remet `KEY_ACTIVE` à 0 tant que `RUNLEVEL` est dans le masque. `KEY_ACTIVE` ne reste donc plus accroché à 1 après un `IDLE` forcé (délai d'inactivité, faute douce, démarrage refusé) : redémarrer, c'est un nouvel appui, donc un nouveau front. Conséquences :
- **`resume` disparaît** : son rôle (un appui en `IDLE` alors que `KEY_ACTIVE` est déjà à 1) n'existe plus.
- La chaîne du runlevel a deux étapes de levier à la place de `runlevel` et `resume` : **`start`** (front montant de `KEY_ACTIVE` → `STARTING`, depuis n'importe quel niveau, pour réveiller aussi `SLEEPING`) et **`stop`** (front descendant → `TURNING_OFF`, **seulement depuis `RUNNING`**, pour qu'une consommation de la clé à l'arrêt ne relance pas un arrêt).
- **Le délai de veille** n'a plus besoin de regarder la clé : `sleep_timeout` (`cb_timeout_fn`, `from: IDLE`, `to: SLEEPING`, 15 min) compte le temps passé en `IDLE`. Le levier d'un `cb_runlevel_timeout_fn` est facultatif : un `inCh` absent compte comme « toujours vrai ». `kSleepTimeoutMs` et `stateTM` quittent `main.cpp`.

**Le piège du premier cycle.** La chaîne de la clé tourne avant celle du runlevel, et `RUNLEVEL` vaut encore `IDLE` pendant le cycle de l'appui. `key_on` **réserve la chaîne** quand il se déclenche (`claimed`) : `key_release` est sautée ce cycle-là, l'appui est vu par le runlevel, et le cycle suivant le niveau est déjà `STARTING` puis `RUNNING`. Sans cette réservation, l'appui serait annulé avant d'avoir servi.

**Garanties vues du pilote, inchangées** (les rangées 1 à 17 de `test_runlevel`, réécrites au niveau du pilote avec `KEY_BTN`) :
- un appui court en `IDLE` démarre, y compris après une faute douce ; un appui court en `RUNNING` ne change rien ; en `HALT`, ni appui ni clé ne sortent du niveau ;
- pendant une faute douce, ni appui ni clé ne redémarrent, et la faute levée ne redémarre rien toute seule : la clé est consommée, il faut rappuyer ;
- démarrage refusé tant qu'une entrée est tenue : le niveau reste `IDLE`, la clé est consommée au cycle suivant, un nouvel appui (entrées au repos) démarre.

**Machine sans clé** (`HAS_IGNIT_KEY` absent). Rien ne peut la remettre en marche une fois en `IDLE` ou `SLEEPING` : sans levier, un délai qui l'y envoie la perdrait. **Les deux délais (inactivité et veille) sont donc sous `HAS_IGNIT_KEY`**, comme la clé. Une machine sans clé reste au niveau où elle démarre. Le jour où une autre source (un bouton de la télécommande, un module) fournit le levier de démarrage, ce drapeau se généralise en « il existe un levier de démarrage » ; ce n'est pas construit.

**Ordre.** (1) le processeur `cb_runlevel_release_fn` et le levier facultatif du processeur de délai ; (2) la chaîne de la clé et la chaîne du runlevel de la Volvo ; (3) `main.cpp` sans délai de veille ni `stateTM` ; (4) les tests : la chaîne de la clé et les rangées au niveau du pilote ; (5) essai sur le camion.

<!-- EOF WIP - RunLevel manager.md -->

**Le délai d'inactivité passe dans la chaîne de la clé (2026-12-17).** `idle_timeout` n'écrit plus `IDLE` : c'est une étape de `key_runlevel` (avant `key_release`, sous `HAS_REMOTE`) qui remet `KEY_ACTIVE` à 0 après 2 min de repos, « comme si le pilote coupait le contact ». La chaîne du runlevel y voit la chute du levier (`stop`) : `RUNNING` → `TURNING_OFF` → `IDLE`, le même chemin qu'un arrêt par la clé (feux de stationnement et de cabine compris). Sans clé, plus de délai d'inactivité : la chaîne n'existe pas. Le processeur de délai est devenu générique, `cb_timeout_fn` (`base/cb_timeout`) : `to` et `from` sont des valeurs brutes, écrites avec un `static_cast<int32_t>(RunLevel::X)` quand c'est un niveau. Le nommer par l'enum directement dans une `.cbchain` demandera un support du builder (champ entier nommé par une énumération), à voir à la migration en `.cbchain`.

## 7. KEY_BTN reste une impulsion (décidé le 2026-12-17, à reprendre)

**Constat.** `key_on` et `key_off` (`cb_btn_push_fn`) mêlent deux métiers : le geste (`holdMs`, `trigger` : appui, maintien 3 s) et son interprétation (`bound` : la valeur de `KEY_ACTIVE`).

**Piste écartée.** Faire de `KEY_BTN` un état ON/OFF tenu par le mappeur, que la chaîne du délai réécrit quand elle arrête la machine et que le mappeur relit avant chaque écriture. Écartée parce qu'elle demande un retour de `KEY_BTN` vers la télécommande.

**Décision du propriétaire.**
- **Règle : c'est la machine qui stocke l'état.** La télécommande n'en garde aucun : elle envoie ce que fait le bouton, rien de plus. Si elle doit connaître un état, la machine le lui remonte par le lien.
- `KEY_BTN` reste une **impulsion** (le bouton brut, appuyé ou relâché) ; chaque appui fait un front.
- **L'appui long reste**, simulé côté machine par la chaîne de traitement de `KEY_BTN` (comme aujourd'hui `key_off`, maintien 3 s). Le geste se lit donc sur la machine, pas sur la télécommande.
- Reste à rendre propre la séparation du §7 (constat) : où vit la config du geste (`CbBtnCfg`, durée de l'appui long) par rapport à l'interprétation du module.

## 8. HALT devient l'extinction du nœud (décidé le 2026-12-18, à coder)

**Décision du propriétaire.** `HALT` n'est pas un état « à moitié éteint » (un processeur qui fait encore des choses, c'est `IDLE`). C'est la fin du nœud : soit le processeur s'arrête (si la carte le permet), soit l'alimentation est coupée.
- **Plus rien n'est piloté.** L'état sûr des sorties est l'affaire du matériel (résistances de tirage, coupure) : seul le matériel existant a un effet.
- **Rien n'est remis au repos avant.** Les autres cartes du nœud et les nœuds attelés voient le lien se taire et réagissent avec leur propre failsafe (perte d'un lien de carte : faute dure, tout le nœud s'éteint).
- **Seul le nœud fautif s'éteint.** Un nœud attelé qui subit la faute (défaut électrique…) s'éteint par sa propre logique ; sinon, la perte du lien le met en `IDLE`, ce qui désigne le fautif. C'est déjà le comportement actuel (perte de lien entre nœuds : faute douce).
- **Le nom** : `HALT` deviendra `SHUTDOWN` ; `HALT` pourra plus tard vouloir dire « préparer l'extinction » (vidage pour le debug…).

**Écarté (2026-12-18), essayé sans être commité** : une boucle minimale où les chaînes s'arrêtent et les canaux `BASE` reviennent à leur valeur sûre (trop intrusif pour rien : les autres nœuds réagissent d'office) ; un crochet `onHalt` (pointeur de fonction dans `EnvCfg`, il cassait le cadre « tableau d'objets + compte » et passait par `main`) ; un miroir de l'état du tracteur sur la remorque (`TOW_RUNLEVEL`, une couche de plus).

**À coder, dans l'ordre.**
1. **Fait (2026-12-18)** : `HALT` est renommé `SHUTDOWN` dans le code, les `.cb`, les tests et les README (`halt_hold` devient `shutdown_hold`). Les WIP gardent l'ancien nom dans leur historique.
2. **Fait (2026-12-18)**, la coupure : le canal `POWER_SW` (`core/system/hw/power_sw.cb`, `SYSTEM` `uplink`, valeur sûre `low`, `requires: [HAS_INPUT_PROC, HAS_POWER_SWITCH]`) et l'étape `power_sw` de la chaîne du runlevel (processeur `cb_runlevel_flag_fn`, sortie latérale), **placée en tête**, avant `shutdown_hold` qui réserve la chaîne : elle lève la coupure le tour qui suit l'écriture de `SHUTDOWN` (20 ms). Tests : `test_processors` (le processeur), `test_runlevel` (la coupure en `SHUTDOWN`, rien ailleurs ; mutant de placement : 1 échec). **Reste** : sans coupure, le processeur s'arrête (`esp_deep_sleep_start()` sans source de réveil, seuls le reset et la broche EN le relancent) ; à placer hors de `main`.
   **Le sommeil définitif est mis de côté (2026-12-18, propriétaire)** : un processeur endormi ne journalise plus et le dashboard s'éteint, alors qu'on veut chercher le fautif après une extinction ; le vidage qui survivrait au sommeil reste une idée, sans doute jamais faite. Une machine sans coupure reste donc en `SHUTDOWN`, chaînes en marche et drivers désactivés ; une machine avec coupure a `POWER_SW`.
3. **Plus tard** : le pilote des sorties de signal. Les `sigDev` ne sont pilotés par personne aujourd'hui (`sig_dev.cpp` vérifie la config et la journalise) ; tant qu'il manque, `POWER_SW` est sur le bus sans effet matériel. Il servira à tous les signaux (klaxon, feux…).
4. Plus tard aussi : la garde de l'extinction volontaire, refusée tant qu'un nœud est attelé.

## 9. Passer les chaînes du module en `.cbchain` : audit (2026-12-18, lecture seule)

Les chaînes de la clé, du runlevel et du failsafe sont encore écrites en C++. Ce qui bloque, point par point :

| Point | Statut | Constat |
|---|---|---|
| a. Chaîne sans `in:` (le failsafe n'a pas de graine) | **bloque** | `in` est obligatoire (`chains.py:67`, `REQUIRED_KEYS`) |
| b. Deux auteurs (`cb_or_fn` réécrit le contributeur, que `vbat_update()` écrit aussi) | **bloque** | la règle « un auteur » (`chain_layers.py`, `_check_authors`) le refuserait, à confirmer en écrivant la chaîne |
| c. Lecture en direct (`FAILSAFE_HARD` par le runlevel, les contributeurs par le failsafe) | **à décider** | une `.cbchain` lit les autres bus dans l'instantané : une boucle de retard (20 ms) par saut |
| d. Nom d'enum dans un champ entier (`to: RunLevel::SLEEPING`) | **fait** (`0edfa96`) | `Enum::NOM` |
| e. Ordre des chaînes (la clé avant le runlevel) | **pas un blocage** | par principe l'ordre n'importe pas (`chain_layers.py:14-22`) : une chaîne lit les autres dans l'instantané, avec une boucle de retard ; les chaînes d'une étape tournent triées par nom. Le piège du premier cycle (§6, `key_on` qui réserve la chaîne) est à refaire avec ce retard, tests des rangées 7 à 19 à l'appui |
| f. `#if` par étape | **fait** (`c52a25d`) | `requires:` par étape |
| g. `.cbchain` hors d'un type de machine | **bloque** | `.cbchain` est découvert partout sous `src/` (`parser.py:74`), mais une chaîne n'est acceptée que dans `core/config/combus/chains/`, `core/config/machines/<type>/` ou `machines/` (`chain_layers.py:34`, `_ORIGINS`, erreur « a chain lives in… ») : il faut une origine pour le système (`core/system/`), et décider son rang face aux autres (une machine peut-elle remplacer une chaîne du cœur ?) |

**Décisions du propriétaire (2026-12-18).**
- **g** : un dossier `core/system/modules/`, où passent `failsafe/` et `runlevel/` ; le builder y reconnaît une origine de chaînes. **Protection d'une chaîne** : une clé `protected:` dans le `.cbchain`, `full` / `chainOnly` / `configOnly` / `none`, `none` par défaut quand elle est absente. Les chaînes des modules qui portent la sécurité (failsafe, runlevel) seront protégées ; une machine ne change que ce qui est permis (au plus par un drapeau). Sens précis de chaque valeur à écrire avec le builder (aujourd'hui une machine remplace une chaîne en la récrivant plus près, par son rang ; remplacer seulement la config n'existe pas encore).
- **a** : `in: none` pour une chaîne sans graine (la valeur part de 0, la première étape la fixe, comme `cb_reset_fn` du failsafe). `none` en minuscules ne peut pas être un canal (les identifiants sont en majuscules) ; oublier `in:` reste une erreur. `out: none` est refusé.
- **b** : vu à l'écriture.
- **c** : la lecture par l'instantané (une boucle, 20 ms) est acceptée, aussi pour `FAILSAFE_HARD`.
- **e** : le retard d'une boucle est une règle ; la clé et le runlevel se récrivent en fonction (premier tour, réservation de `key_on`).

**Fait (2026-12-18)** : (1) le déplacement (`7af3742`, complété par `7f2a738`) ; (2) le builder : l'origine `core/system/modules/` (la plus générique, remplacée par toute autre sauf protection), `protected:` (`none` par défaut, `chainOnly` : seules les configs changent, `configOnly` : seule la chaîne change et les configs des étapes gardées restent, `full` : rien), `in: none` (`.inCh = std::nullopt`) et le refus de `out: none` ; tests `test_chain_layers` (L10, L11) et `test_chains` ; mutant sans contrôle de protection : 3 échecs. Lecture confirmée par le propriétaire : `chainOnly` = la chaîne seule est protégée, `configOnly` = la config seule est protégée.

**Ordre de travail** (un commit par étape) : (1) déplacer `failsafe/` et `runlevel/` vers `core/system/modules/`, sans changer le comportement ; (2) builder : l'origine `core/system/modules/`, `protected:`, `in: none`, avec leurs tests ; (3) la clé et le runlevel en `.cbchain` ; (4) le failsafe en `.cbchain`.

## 10. La clé devient un module (décidé le 2026-12-18, propriétaire)

**Pourquoi.** Passée en `.cbchain`, la chaîne de la clé lirait `RUNLEVEL` avec une boucle de retard : `key_release` consommerait la demande avant que le runlevel l'ait vue (appui en N, STARTING en N+1, consommation en N+1, TURNING_OFF en N+2). La clé est une petite machine à états avec mémoire, ce qu'une chaîne de processeurs exprime mal. Écartés : deux impulsions sur deux bus (`KEY_START`, `KEY_STOP`), et une réservation de chaîne sur deux boucles (fragile).

**Le module** (`core/system/modules/key/`, sous `HAS_IGNIT_KEY`) est un **bloc** (`cb_key_update`, `cb_key.h`) dans une chaîne du corps (`key.cbchain`, `protected: chainOnly`) : sa config est en YAML ; une machine la change dans sa propre `key.cbchain` (la Volvo : `longPressMs: 3000`). Un premier jet en module C++ appelé par le tic système, avec un `-D KEY_LONG_PRESS_MS`, a été remplacé avant tout commit (le propriétaire voulait un fichier de config YAML). Le builder cherche les blocs aussi dans `core/system/modules/` (`combus_scons_hook.py`).
- **Un seul bus de sortie**, `KEY_ACTIVE`, le levier « demande de marche » ; la chaîne du runlevel garde `start` (front montant) et `stop` (front descendant, depuis `RUNNING`).
- **`KEY_BTN` porte des impulsions** : une **courte** (relâchée avant le seuil) demande la marche, au relâchement ; une **longue** (qui atteint le seuil) demande l'arrêt, dès qu'elle l'atteint. Seul le changement compte : rien n'est maintenu.
- **Le seuil** est en millisecondes. Sans valeur (ou 0) : **200 ms**, pour une source logique. Un bouton actionné par un humain déclare le sien dans la config de la chaîne (3000 ms pour la PS4 de la Volvo). Une source qui émule un interrupteur à bascule (la télécommande DIY chez elle, le mappeur d'une radio RC sur la machine) produit une impulsion de **60 ms** vers le haut et de **300 ms** vers le bas. Le seuil par source viendra avec une deuxième source à clé.
- **Machine à états** : ÉTEINTE → (impulsion courte) DEMANDÉE ; DEMANDÉE → EN MARCHE quand le runlevel passe STARTING ou RUNNING, ou ÉTEINTE si le runlevel est resté IDLE (démarrage refusé : entrée tenue, faute douce) ; EN MARCHE → ÉTEINTE sur une impulsion longue, après 2 min au repos (le pilote « coupe le contact »), ou quand la machine s'arrête (IDLE, SLEEPING, SHUTDOWN : la demande est consommée). Le retard d'une boucle est géré là, à un seul endroit.
- **Garde** : si une boucle dure plus qu'une impulsion courte (60 ms), une impulsion peut être perdue ; le module le signale dans le journal.
- **Disparaissent** : la chaîne de la clé (`key_on`, `key_off`, `idle_timeout`, `key_release`) et son masque de niveaux.

**Fait (2026-12-18) : la chaîne du runlevel passe en `.cbchain`** (`core/system/modules/runlevel/runlevel.cbchain`, `protected: chainOnly`), dans le corps des chaînes, avec les mêmes étapes et configs que la version écrite à la main (`runlevel_config.h`, `proc_config.*` retirés ; la Volvo n'a plus de chaîne d'entrée en C++). Elle lit `KEY_ACTIVE` dans l'instantané : le démarrage vient une boucle après le relâchement (le bloc de la clé l'attend dans l'état REQUESTED). Le failsafe et les entrées sont écrits par le tic système avant l'instantané : pas de retard pour eux. `test_runlevel` fait tourner les chaînes générées pour son env (`combus_chain_key_body.h`, `combus_chain_runlevel_body.h`) ; `test_chains_volvo` pose le failsafe au repos (ses fautes partent « en faute »).

**Limite trouvée** : une chaîne écrite dans `machines/config/machines/<machine>/` (la `key.cbchain` de la Volvo) est découverte pour tout env du même type de machine : le builder ne filtre que par type, pas par machine. Aujourd'hui une seule machine existe ; à régler avant la deuxième.

