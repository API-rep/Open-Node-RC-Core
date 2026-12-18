# ComBus processors

Statut : **en cours de rédaction** (document `WIP`), ouvert le 2026-10-25 pendant le *ComBus link rework* (recadrage avant l'étape 2.4). Rien n'est implémenté de ce document, sauf les deux premiers flags de traitement (§3).
Public : le propriétaire et les futures sessions de travail sur la norme des processors.
Plan : §1 objectif, §2 intentions (dont §2.5 sécurité, décidé le 2026-10-26, §2.8 norme des channels communs, à traiter tôt, et §2.9 étages d'exécution et chaînes sans état, décidé le 2026-11-23, §2.10 étage système et état privé, décidé le 2026-12-05), §3 premier pas fait, §4 questions ouvertes.

## 1. Objectif

Séparer deux choses que le code mélange aujourd'hui :

| Couche | Ce qu'elle dit | Où |
|---|---|---|
| **Channel** | nom, type, portée (`BASE`, `SYSTEM`, `BOARD`), sens, diffusion | `.cb` — **normé par le link rework** |
| **Traitement** | quelle chaîne de processors calcule quels channels, avec quelle configuration, sur quelle carte | à normer (ce document) |

Le recadrage des `BASE none` (2026-10-25) a montré le besoin. Un channel calculé par une chaîne (par exemple `ESC_RPM_BUS`) est un `SYSTEM uplink`. Seule la carte qui fait tourner la chaîne doit le déclarer, sinon la diffusion voit plusieurs producteurs. La portée était juste ; ce qui manquait, c'est de savoir **qui fait le traitement**.

## 2. Intentions

### 2.1 Un flag de fonction par thème

- Chaque grand **thème** (ceux des `.cb` : `input`, `sim`, `light`, `failsafe`, `vbat`… ; `com` sera fusionné dans `failsafe`, §2.5) a un flag de traitement, `HAS_<THEME>_PROC`, posé dans l'env de la carte qui fait tourner ses chaînes.
- Les flags restent scriptables : un générateur de `platformio.ini` pourra les écrire, ce qui garde la souplesse sans tenue à la main.
- Les channels produits par les chaînes d'un thème ne sont déclarés que là où ce flag est défini. Les autres cartes du nœud les reçoivent par diffusion.

### 2.2 Paquets de traitement

- Une chaîne vit dans le dossier de son thème, sous la forme d'un **paquet** (`.cbchain` depuis le 2026-12-08, renommé de `.cbproc` choisi le 2026-12-02 ; `.cbproc` est refusé par le builder en attendant son nouveau sens, l'étape nommée, §5.2). Il contient la chaîne, la configuration de ses processors **et les `.cb` des channels qu'elle produit** (le contenu des `.cb` peut être inclus dans le paquet).
- Le paquet n'est actif que sur la carte qui a le flag de son thème. C'est ce qui garantit **un seul producteur** pour chaque channel calculé.
- Le builder lit déjà les `channels:` d'un `.cbchain` comme ceux d'un `.cb` : mêmes contrôles, même diffusion dans le nœud, coupleurs et types de machine compris (revue 06, 2026-12-02). Le reste du paquet (`chains:`) n'est pas lu.
- `esc_rpm_bus.cb` annonçait déjà ce paquet : « a package that bundles processor + combus together ».

### 2.3 Redéfinition à plusieurs niveaux

Ordre de résolution : **cœur → type de machine → machine, ou machine et env**. Le niveau le plus précis l'emporte. Deux nuances, décidées par le propriétaire :

1. **Redéfinition de la chaîne complète** : le niveau supérieur remplace tout le paquet.
2. **Redéfinition de la configuration seule** : on garde le traitement (la chaîne et ses processors) et on ne redéfinit que sa configuration. On peut ainsi écrire des comportements **types** de traitement, et les personnaliser par machine ou par machine et env sans rééditer toute la chaîne.

Règles à garder :
- un paquet ou une configuration se remplace **en entier**, jamais par morceaux : sinon ça devient ingérable ;
- le journal du build dit, pour chaque chaîne, quel niveau a gagné, et si c'est la chaîne ou seulement la configuration.

### 2.4 Lien avec le link rework

Le link rework garde une seule règle : **un channel `SYSTEM uplink` est déclaré par le traitement qui le produit, actif sur une seule carte**. En attendant les paquets, c'est fait par `requires: [HAS_<THEME>_PROC]` dans les `.cb` de `core/config/machines/<type>/processors/`.

### 2.5 Sécurité : valeur sûre et deux chaînes failsafe (décidé le 2026-10-26)

Côté channels, la règle est décrite dans `doc/configuration/cb_syntax.md` (champ `value` : valeur sûre = neutre) et `src/core/system/modules/failsafe/README.md` (la perte d'un lien est un fait, la chaîne décide de la sévérité). Côté traitement, elle impose :

- **Toute chaîne fonctionne de façon sûre aux valeurs sûres** : `CbusNeutral` pour un analogique, `false` pour un numérique, `true` pour un numérique du thème `failsafe`. Exemples : frein ≤ neutre → frein nul (`cb_brake` fait aujourd'hui `>> 1`, donc mi-frein au neutre : à changer) ; rapport, sous-rapport, mode au neutre → point mort ou état sûr ; `RUNLEVEL` au neutre → réaction de `HALT`.
- **Deux chaînes failsafe**, défendables toutes les deux : une **dure** (agrégat `FAILSAFE_HARD` → runlevel `HALT` : stop, sommeil, désactivation des moteurs, clé bloquée tant que le défaut dure) et une **douce** (agrégat `FAILSAFE_SOFT` → runlevel `IDLE`). Le nom de l'agrégat dit la **sévérité**, pas la réaction (qui peut évoluer sans renommage). Les **contributeurs** disent un **fait**, sans sévérité (`*_FAIL`) : le branchement vers l'une ou l'autre chaîne se décide dans la chaîne, et se change en déplaçant une ligne.
- **`RunLevel::FAILSAFE` devient `HALT`** : `TURNING_OFF` n'est pas équivalent (transitoire par construction, prévu pour les sons d'extinction, réécrit `IDLE` dans le même cycle, si bien que les autres cartes verraient `IDLE` ; moteurs réveillés et non endormis ; perte de l'information « arrêt sur défaut »). Le mot `FAILSAFE` devient le nom de famille.

Noms (renommage mécanique, étape S1 du link rework) :

| Aujourd'hui | Rôle | Nouveau nom |
|---|---|---|
| `RunLevel::FAILSAFE` | runlevel de la chaîne dure (valeur 6 inchangée) | `RunLevel::HALT` |
| `FAILSAFE` | agrégat dur | `FAILSAFE_HARD` |
| `REMOTE_LINK_LOST` | agrégat doux (→ `IDLE`) | `FAILSAFE_SOFT` |
| `FAILSAFE_VBAT` | contributeur, batterie | `VBAT_FAIL` |
| `FAILSAFE_COM_LINK` | contributeur, lien entre cartes perdu | `BOARD_LINK_FAIL` (S2 : alimenté par portée) |
| `COM_LINK_LOST` | contributeur, lien vers un autre nœud perdu | `NODE_LINK_FAIL` (S2 : alimenté par portée) |
| `PS4_DS4_BT_LINK_LOST` | contributeur, manette perdue | `PS4_DS4_BT_FAIL` |
| `TEST_COUPLED_FAULT` | défaut d'essai partagé | `TEST_COUPLED_FAIL` |

Flags (fait en S1b, 2026-10-26) : `HAS_FAILSAFE` est le module entier (les deux chaînes et leurs agrégats) ; chaque contributeur a son flag `HAS_<CONTRIBUTEUR>_FAILSAFE` ; `PS4_DS4_BT_FAIL` est devenu le contributeur générique `LOCAL_REMOTE_FAIL`.

Décisions complémentaires (2026-10-26) :
- **un contributeur est lu par une seule chaîne** : chaque chaîne le réarme à `true` après lecture (« consume + guard »), donc branché dans deux chaînes, la seconde lirait une fausse faute. « Rebranchable » veut dire **déplaçable, jamais dupliqué** ;
- **sortir de `HALT` demande un redémarrage** : **fait pour la Volvo** (`halt_hold`, première ligne de la chaîne du runlevel, `runlevel_config.h`, tests `test_runlevel` lignes 1 à 4 et 11) ; les anciennes sorties par un front de clé ou par la chaîne douce n'existent plus. Ce verrou est encore une ligne copiée dans la chaîne de la machine : §2.11 le remplace par un verrou du bus.

**Trous du runlevel trouvés le 2026-10-26** (à corriger avec la règle, étape S3) :
1. les feux s'éteignent tous en `FAILSAFE` : `kRunLevelMask` a 7 cases (`RunLevel::COUNT`) mais 6 valeurs écrites (`dumper_truck_lights.h:91-98`), la case `FAILSAFE` vaut `0`, soit « tout éteint de force » ; les warnings de batterie basse (`light_interpreter.cpp:55, 64`) ne peuvent pas clignoter en failsafe ;
2. le tableau de bord affiche `---` pour `FAILSAFE` (pas de `case`, `dashboard.cpp:285-294`) ; **fait** (link rework S3-2) ; le trou n° 1 (feux) est reporté au rework des feux, `doc/WIP - Light rework.md` ;
3. `runlevel_procs.h` est mort (voir §4) et décrit encore « `FAILSAFE` (= `IDLE` alias) » ; **fait** : supprimé (link rework S3-1, `1d371b9`) ;
4. une valeur inconnue de `RUNLEVEL` ne fait rien (`default: break`, `main.cpp:224-225`) : les moteurs gardent leur dernier état. Avec « neutre = sûr », une carte qui perd son lien verrait `RUNLEVEL` = 32767 : le `default` doit appliquer la réaction de `HALT`. **Fait** : le `default` écrit `HALT`, maintenu jusqu'au redémarrage (link rework S3-1, `1d371b9`).

### 2.6 Audit S0 (2026-10-26, lecture seule)

**Démarrage : sûr.**
- `init.cpp:62-68` écrit `RUNLEVEL` = `DEF_RUNLEVEL` (`IDLE`, `config.h:30`), puis arrête, endort et désactive les moteurs.
- À chaque cycle, `sys_manager_update()` calcule l'agrégat failsafe (`sys_manager.cpp:24-42` : réception, entrées, batterie, `failsafe_update`) **avant** la chaîne runlevel et le `switch` de `main.cpp:57-75`. La valeur de démarrage de `FAILSAFE` n'atteint donc jamais la machine à états.

**Polarité `true` du thème `failsafe` : elle est nécessaire, pas seulement conventionnelle.**
- La chaîne remet l'agrégat à 0 en début de cycle, fait le OU des contributeurs, puis **réarme chaque contributeur à `true`** (`failsafe_chain.cpp:44-78`, « consume + guard »).
- Un écrivain qui cesse d'écrire laisse donc son contributeur à `true` : c'est une preuve de vie.
- Même principe pour la manette (`input_update.cpp:35` : « stays at its failsafe default, true = lost »).
- Ça confirme la décision §2.5 : `true` pour le thème `failsafe`.

**`RUNLEVEL` au neutre (32767) : rien de sûr aujourd'hui.**
- `RunLevel` est un `int8_t` (`machines_defs.h:18`). Converti en `RunLevel`, 32767 (0x7FFF) donne -1 = `NOT_YET_SET`.
- Lecteurs :
  - `main.cpp:70` tombe dans `default: break` (`main.cpp:224-225`) : les moteurs gardent leur état ;
  - les feux (`light_interpreter.cpp:59-60`) prennent la case `IDLE` ;
  - le tableau de bord affiche `---`.
- Correctif S3 : `default` → réaction de `HALT`, déjà noté au trou n° 4 de §2.5.
- Seul écrivain : la carte qui a `HAS_RUNLEVEL_MANAGER`. Une carte qui le reçoit (extension, quand elle aura un firmware : `test_node_extboard` n'est jamais compilé, `platformio.ini:253-259`) **ne fait pas tourner la chaîne runlevel** (`HAS_INPUT_PROC` sur la carte mère seulement). À la perte de son lien, elle ne passerait donc jamais en `HALT` par elle-même. **À concevoir** avant le premier firmware d'extension : la réaction locale d'une carte qui perd la carte mère.

**`BRAKE_BUS` : l'entrée et la sortie du traitement sont le même channel.**
- La manette écrit le frein brut (`PS4_dualshock_map.cpp:38`, gâchette L2).
- `b-in` le lit (`throttle_config.h:133-137`), puis `brake` **réécrit** `BRAKE_BUS` avec le frein traité (`throttle_config.h:139-145`, `cb_brake.cpp:110`).
- Au neutre, `cb_brake_fn` donne `raw` = 16383 et `brakeVal` = raw² / neutre ≈ 8191, soit **environ 25 % de frein** (courbe au carré, `cb_brake.cpp:32-34`).
- Avec une source par lien (trames espacées, pas d'écriture à chaque cycle), le frein traité serait relu comme brut au cycle suivant.
- À S3 : frein ≤ neutre → nul, et **séparer l'entrée brute de la sortie traitée** (deux channels).

**`GEAR_BUS` et `SUBGEAR_BUS` sont des états calculés, déclarés comme des commandes.**
- Les deux sont `BASE` (diffusés de la carte mère, sans direction depuis le 2026-12-06), avec `value` `1` et `0`.
- Mais `GEAR_BUS` est la **sortie** de la chaîne de boîte (`sim/proc_config.cpp:79-84`), et `SUBGEAR_BUS` celle du compteur de boutons (`input/proc_config.cpp:61-66`).
- Ce sont des états calculés par la machine, comme `ESC_RPM_BUS` : le recadrage des `BASE none` (2026-10-25) les a manqués. Ils devraient être `SYSTEM uplink` (`requires: HAS_SIM_PROC` / `HAS_INPUT_PROC`), la commande restant les boutons.
- Au neutre (32767), tout lecteur qui teste `!= 0` voit « actif » :
  - régulateur en maintien de vitesse (`cb_cruise.cpp:52`) ;
  - boîte forcée en 1re (`gear_config.h:101-106`) ;
  - vitesse plafonnée (`traction_config.h:39-44`).
- À traiter avec S3 : recadrage `SYSTEM`, puis codage centré (ci-dessous).

**Décision (2026-10-26) : le codage centré, champ `zeroAt`.**
- Un analogique peut déclarer `zeroAt: neutral` (le défaut est `zeroAt: start`, le codage d'aujourd'hui). Valeur sur le bus = valeur logique + `CbusNeutral`.
- La valeur sûre reste toujours `CbusNeutral` sur le bus ; `zeroAt: neutral` dit seulement que le zéro logique s'y trouve. Donc pas d'exception à la règle de §2.5 : au neutre, `SUBGEAR_BUS` vaut logique 0 (pas de sous-rapport), `GEAR_BUS` logique 0 (point mort), et les valeurs négatives deviennent possibles (marche arrière = −1).
- `zeroAt` est haché dans le MD5 : deux bouts en désaccord sur le codage sont refusés au handshake.
- Mise en œuvre :
  - le stockage reste analogique (un vrai troisième type toucherait la trame, le codec, les tables et les buffers) ;
  - le builder génère un bit `centered` par channel ;
  - **le moteur des chaînes convertit** l'entrée et la sortie des processors pour les channels marqués, si bien que les processors ne changent pas ;
  - le code hors chaîne passe par des accesseurs dédiés ; les accès directs au tableau pour ces channels sont à recenser avant de coder.
- Écartés : un jeton de valeur `value: neutralCenter` (un même mot pour la valeur sûre et le codage) et un type de surface `type: index` (fait croire à un nouveau stockage).
- À trancher en S3 : `RUNLEVEL` en `zeroAt: neutral` (au neutre, logique 0 = `IDLE`, déjà sûr ; ou réordonner l'énumération pour que 0 = `HALT`).

### 2.7 Valeur logique dans les chaînes (décidé le 2026-10-29)

Suite du codage centré `zeroAt` (link rework S3-4 : champ `.cb`, drapeau `AnalogComBus::zeroAtNeutral`, accesseurs `combus_get_analog` / `combus_set_analog` en `int32_t` logique, et `combus_*_raw_analog` en brut).

- **Les processors ne voient que des valeurs logiques.** Un processor n'accède jamais au bus (contrat de `CbProcFn`) : c'est le moteur des chaînes (`cbRead` / `cbWrite`, `proc_chain.cpp`) qui convertira à l'entrée et à la sortie. Aujourd'hui il travaille en brut (S3-4), ce qui est juste tant qu'aucun channel réel n'est centré.
- **Le pipeline passe en `int32_t`** (valeur de pipeline, `CbProc::inValue` / `outValue`) : un négatif est une vraie valeur pour un channel `zeroAtNeutral` (marche arrière).
- **Pas de brut dans une chaîne.** Pourquoi : la règle « neutre = sûr » ne tient que si les processors qui testent `!= 0` lisent 0 logique au neutre (le bug d'origine : `SUBGEAR_BUS` au neutre vu actif) ; un mélange brut / logique donnerait deux sens à une même valeur, et se tromperait en silence quand un channel passe en `zeroAt: neutral`. Gain d'optimisation négligeable : environ 3 instructions par entrée ou sortie de chaîne, une soixantaine par tour pour la Volvo, et ~120 octets de RAM pour le pipeline signé. Une exception ne s'envisagerait qu'après une mesure, déclarée par processor.
- **Le brut reste réservé** au transport (codec, RX, perte de lien), aux pilotes d'entrée (sticks) et au moteur lui-même.
- **Travail** (étape SC1 de `doc/WIP - Simulation chain.md`) : signature des `cb_*` en `int32_t&`, relecture des processors qui supposent 0..65535 (bornes, `CbusMaxVal`, `CbAnalog` signe/grandeur sur 16 bits), sans changer de comportement.

### 2.8 Norme des channels communs et bibliothèques de types (repris du link rework, 2026-11-11)

**Les channels communs sont faits (2026-12-07)** : [archive Common channels](<archives/2026-12 - Common channels.md>) (catalogue de modèles `BASE`, choix dans le `.mtype`). Ce paragraphe garde les paquets de processors et leurs bibliothèques.

**À traiter tôt** (décision du propriétaire, 2026-11-11) : les chantiers suivants (simulation, feux, télécommande, transports) reposeront sur les noms posés ici.

- **Bibliothèque de channels communs (« patterns »)** (principe retenu le 2026-10-25) : un channel commun à plusieurs nœuds est **défini une seule fois dans le cœur** (nom, type, valeur sûre, peut-être un sens canonique), réutilisable, prédéfini et sûr par nature ; chaque type de machine déclare seulement qu'il l'utilise et dans quel sens. La concordance entre deux profils (même type, même valeur, aujourd'hui vérifiée après coup par le builder) devient acquise par construction, et la valeur sûre ne se redéfinit pas localement. La télécommande en sera la grande utilisatrice. Reste à fixer : le dossier du cœur, la forme de la référence dans un `.cb`, la migration des profils existants.
- **Bibliothèque de `.cb` standards** (idée du propriétaire, 2026-11-02) : un `.cb` qui en inclut d'autres, réutilisable et source de vérité unique.
- **Dans la foulée** (idée du propriétaire, 2026-11-11) : une bibliothèque de **processors types** (les paquets de traitement du §2.2) et de **coupleurs types**.
  - **Remorque dételée** (link rework, 2026-12-05) : au dételage, chaque côté remet à sa valeur sûre ce qu'il recevait par le lien ; une remorque seule vit donc avec les valeurs sûres déclarées dans le `.cb` du coupler. Pour un frein de rupture (la remorque freine quand elle se sépare), c'est la valeur sûre du frein dans le coupler type qui le décide.
- **Channels critiques** (proposition à valider) : un channel critique (`FAILSAFE_*`, `RUNLEVEL`…) ne peut pas être candidat, pour qu'un retour en mode stable ne coupe jamais la sécurité ; la norme dit lesquels le sont (champ `critical` du `.cb`, ou liste du cœur).
- **Un nom, un type** (proposition à valider) : un même nom de channel n'a qu'un seul type dans le dépôt (acquis par construction avec la bibliothèque de channels communs).
- **Thème `sound`** à ajouter à `VALID_THEMES` quand les modules son reviendront.


### 2.9 Étages d'exécution et chaînes sans état (décidé le 2026-11-23, avec les sources de commandes)

Origine : le recadreur d'une source locale de commandes ([sources de commandes](../src/core/system/input/README.md)) ne doit tourner que quand la source vient d'être lue. Une chaîne ramassée automatiquement ne doit donc pas tourner à chaque tour de boucle.

**Aujourd'hui, une chaîne ne tourne jamais seule** : chaque tableau de chaînes a un seul appelant, qui décide quand il tourne (`main.cpp:57-58` pour `inputChain` et `simChain`, `failsafe.cpp:23`, `failsafe_soft_chain.cpp:93`, `CouplingDev::chain` pour un coupleur).

**Le moment d'exécution devient une propriété déclarée du paquet : son étage.**

```yaml
stage: source        # source | input | sim | failsafe ...
source: ps4          # étage source : la source qui l'appelle
requires: [HAS_REMOTE_PS4]
```

- Le builder range chaque chaîne dans le tableau de son étage ; **chaque étage a un seul appelant** : `source` le module de la source, juste après sa lecture ; `input` et `sim` la boucle ; `failsafe` le module failsafe. Une chaîne `source` ramassée n'entre jamais dans les tableaux de la boucle.
- **Une chaîne `source` n'écrit que les channels de sa source** : le builder le vérifiera. Un recadreur ne peut rien salir d'autre.
- En attendant les paquets : un tableau écrit à la main, désigné par la configuration du module de la source ; il deviendra un tableau généré, `stage: source`.

**Règle : une chaîne de l'étage `source` ne contient que des processors sans état.** Un processor est sans état quand sa sortie ne dépend que de la valeur du pipeline, de sa configuration et de son entrée secondaire (`inValue`) lue à ce passage : il n'utilise pas `state`, ne lit pas l'heure (`millis()`), n'a pas de variable `static`. Un tel processor donne le même résultat quel que soit le rythme de ses appels, ce qui rend son coût proportionnel au rythme de la source et son comportement indépendant de lui. Le builder des chaînes la vérifiera ; d'ici là, relecture.

Inventaire du 2026-11-23 (`src/core/system/combus/processors/`) :

| Dossier | Sans état | Avec état |
|---|---|---|
| `base/` | `cb_bypass`, `cb_io` (`cb_in_fn`, `cb_out_fn`), `cb_reset`, `cb_runlevel_fn`, `cb_runlevel_hold_fn` | `cb_runlevel_once_fn` (`prevValue` : détection de front) |
| `math/` | `cb_abs`, `cb_center`, `cb_scale` | — |
| `logic/` | `cb_or` | `cb_delay` (`state`, `millis()`) |
| `motion/` | `cb_dir` | `cb_brake`, `cb_cruise`, `cb_ramp` |
| `input/` | — | `cb_btn` (`state`, `millis()`) |
| `modules/gear/` | — | `cb_gear` |

`base/` et `math/` sont donc sans état, à une exception près (`cb_runlevel_once_fn`). Sans état ne veut pas dire « à sa place dans un recadreur » :
- `cb_abs` et `cb_dir` écrivent une sortie secondaire (`outCh`) : permise seulement vers un channel de la source ;
- `cb_runlevel*` écrit `RUNLEVEL` : hors de propos dans un recadreur, refusé par la règle des channels de la source ;
- `cb_center` et `cb_abs` raisonnent sur 16 bits signés : à revoir avec le pipeline `int32_t` (§2.7).

### 2.10 Étage système et état privé (décidé le 2026-12-05, revue 08 du link rework)

Origine : le constat 3 de la revue 08 (une source qui revient avec un stick tenu) a montré le même défaut au démarrage par la clé : Triangle pressé avec un stick tenu démarre la machine à fond. Le correctif aurait été une ligne de plus dans la chaîne du runlevel de la machine, à côté de `halt_hold`, `failsafe` et `failsafe_soft`, déjà copiées là (`volvo_A60H_bruder/.../input/runlevel_config.h`). Une machine qui oublie ces lignes n'a pas de failsafe, sans que rien ne le signale.

**Les chaînes de la machine disent des intentions ; un étage système, propre au core, les borne.**
- L'étage système tourne après les chaînes de la machine, avant le `switch` de `main.cpp`. Il n'apparaît dans aucun fichier de la machine, qui ne peut ni l'oublier ni le désordonner. Il est activé par les flags (`HAS_FAILSAFE`, `HAS_REMOTE`, `HAS_RUNLEVEL_MANAGER`).
- Il reçoit : le verrou `HALT`, le failsafe dur, le failsafe doux, le refus de démarrer quand une entrée est tenue, le `HALT` de la carte fille (WIP Master, « Première carte fille »).
- Avant le merge du link rework, il ne contient que le refus de démarrer, qui n'a pas de souvenir. Le reste y est déplacé à ce chantier : un failsafe validé sur la carte ne bouge pas juste avant le merge.
  - **Incertain** (relecture doc du 2026-12-05) : l'étage système n'existe pas dans le code mergé. Le refus de démarrer est la ligne `safe_init` de la chaîne du runlevel de la Volvo (`runlevel_config.h`, `a934928`), soit la solution écartée plus haut. À trancher avec ce chantier : y créer l'étage et y déplacer `safe_init` avec le reste.

**Le bus porte les faits partagés ; ce qui est privé vit dans le `state` de son processeur.**
1. Un canal peut avoir plusieurs écrivains : la mise en commun est le principe du ComBus. Un canal privé ou à propriétaire serait un contrôle d'accès, ce que le link rework supprime.
2. Un front, un souvenir, un verrou vivent dans le `state` du processeur qui en a besoin, jamais sur le bus. Protégés par l'appel du processeur, ils avancent à son rythme, quel que soit celui des autres, et sont remis à zéro au reboot. Exemple écarté : un canal `PREV_RUNLEVEL` pour le verrou `HALT` ; lu par un étage à un autre rythme, « précédent » n'y veut plus rien dire, et la paire `RUNLEVEL` / `PREV_RUNLEVEL` peut être lue à moitié mise à jour.
3. Un `state` appartient à une seule ligne de chaîne (comme `gKeyOnState` et `gKeyOffState`).
4. La sécurité (runlevel, failsafe) reste dans la boucle principale, en séquence.
5. Un étage qui tournerait vraiment en parallèle (second cœur, tâche) travaille sur une copie du bus prise en une fois, pas sur le bus vivant.

### 2.11 Étage système, `HALT` et verrou de canal (décidé le 2026-12-14 avec le propriétaire, à relire)

Reprend le §2.10 et le règle sur trois points : où l'étage système tourne, ce qu'est `HALT`, comment il se verrouille.

**Ce qui tourne aujourd'hui** (`main.cpp:51-77`, `sys_manager.cpp`) : `sys_manager_update` (réception, sources, batterie, failsafe dur, failsafe doux), puis l'instantané, le corps, les chaînes d'entrée de la machine (clé et runlevel, écrites à la main), `processing` et `simulation`, puis le `switch (RUNLEVEL)`. Les chaînes du failsafe sont en C++ à la main (`failsafe_chain.cpp`, `failsafe_soft_chain.cpp`), avec un `#if` par contributeur.

**1. Deux points d'appel autour de la pile de la machine, pas un seul.**
- *Tête* : ce que fait `sys_manager` (réception, sources, batterie, **agrégats** `FAILSAFE_HARD` / `FAILSAFE_SOFT`). Il faut que ce soit tôt, après les contributeurs.
- *Queue* : ce qui **borne** les intentions de la machine, après ses chaînes et avant le `switch` : la traduction des failsafe en `HALT` / `IDLE` (aujourd'hui copiée dans chaque runlevel), le refus de démarrer quand une entrée est tenue (`safe_init`), le `HALT` d'une carte fille.
- Ce qui n'est pas commun à tous les environnements (machine, télécommande…) vit dans `core/` ; ce qui est propre à la machine, sans environnement, dans `machines/system/` (comme `sys_manager`, qui appelle les sources). Idéalement ces étages s'écrivent en `.cbchain` ; il manque un `in:` facultatif (le failsafe n'a pas de graine, `cb_reset_fn` met la valeur à zéro), un dossier d'origine pour le système, et le mot d'étage (tête, queue). Le `requires` par étape est déjà fait (règle 1 bis des règles des chaînes, §5.2).

**2. `HALT` est un état terminal.** Comme l'arrêt d'un PC : plus rien de la machine ne tourne. On n'en sort que par un **reset matériel** (un interrupteur, ou un module autonome) : aucune sortie logicielle, ni par la clé, ni par une chaîne. Pas de sommeil du CPU, trop lourd à tenir avec plusieurs cartes ; en revanche :
- une **boucle minimale** : les sorties à l'état sûr à chaque tour (arrêter, endormir, désactiver les drivers), le watchdog, le journal, et le **lien gardé vivant** pour que les autres cartes reçoivent `HALT` ;
- un **crochet par machine** pour aller plus bas : une machine qui peut couper sa puissance (un relais) le fait là, les autres s'arrêtent au niveau de base ; le comportement du cœur est le même pour tous ;
- `RunLevel::RESET` (5, jamais écrit, `main.cpp` cas `RESET`) est **retiré** de l'énumération : il contredit « seul un reset matériel en sort » ; **fait le 2026-12-18**, `HALT` vaut maintenant 5 ;
- le `default` du `switch` applique déjà la réaction de `HALT` pour une valeur inconnue (`main.cpp:245`, ligne 6 de `test_runlevel`) : fait ;
- une carte fille qui se met en `HALT` lève `FAILSAFE_HARD`, déjà `both_or` : la mère l'agrège et tout le nœud s'arrête, sans mécanisme de plus.

**3. Le verrou est un cliquet dans l'automate de `main.cpp`** (décidé le 2026-12-14, après essai ; **retiré le 2026-12-18** : la chaîne du runlevel est passée dans le cœur avec `halt_hold`, qui suffit ; personne n'écrit `RUNLEVEL` par-dessus `HALT`, et la règle d'accès est écrite dans `src/core/system/modules/runlevel/README.md`). Une première version en propriété du canal (`lockAt:` dans le `.cb`, appliqué dans la porte d'écriture `combus_link_set_raw_analog`) a été écrite puis **abandonnée** : trop de mécanique (parseur, canon, générateur, structure, porte d'écriture) pour un seul cas. Choisi, le plus simple :
- `main.cpp` retient déjà `lastRunLevel`. Avant le `switch`, `runLevelAfterHalt(last, cur)` (`machines_defs.h`, à côté de l'énumération) renvoie `HALT` si la boucle précédente était en `HALT`, quoi qu'une chaîne ait écrit par-dessus ; `main` réécrit alors `HALT` sur le bus, le journalise (`halt_is_final`) et réagit en `HALT`.
- Le verrou n'est donc pas observé en tête de boucle : c'est la mémoire de l'automate (`lastRunLevel`) qui le porte, et la réaction ne dépend d'aucune chaîne de machine.
- **Garantie plus faible que le bus qui refuse** : `RUNLEVEL` vaut brièvement la valeur écrasante entre la chaîne et le `switch`. Je n'ai pas trouvé de lecteur qui agisse dans cet intervalle (`chains_sim_update` y voit un niveau « pas `RUNNING` » et se remet à zéro) ; à garder en tête si un lecteur est ajouté entre les chaînes et le `switch`.
- Seul `src/machines/main.cpp` l'applique pour l'instant ; chaque `main` (la télécommande, plus tard) devra appeler `runLevelAfterHalt()`.
- Principe retenu pour le builder, noté pour ne pas le refaire : une propriété rare d'un canal ne justifie pas un mécanisme du builder ; une propriété que lit du code générique pour chaque canal est un champ de l'emplacement.

**À vérifier avant de coder la suite.** Si quelque chose réactive les drivers pendant `HALT` après la séquence d'arrêt (qui ne se fait qu'une fois, `isNewRunLevel`) ; où part exactement la transmission en fin de boucle (le lien doit continuer en `HALT`).

**Ordre de travail proposé.**
1. **Fait (2026-12-14)** : le cliquet dans `main.cpp` (`runLevelAfterHalt`), avec ses tests (hôte et Unity, ce dernier à jouer sur la carte de test).
2. Retirer `halt_hold` de la chaîne de la Volvo et `RESET` de l'énumération ; `test_runlevel` repasse sur le cliquet.
3. La boucle minimale de `HALT` et le crochet par machine.
4. L'étage système en chaîne : `in:` facultatif, dossier d'origine, tête et queue ; puis les chaînes du failsafe en `.cbchain` avec leurs `requires` par étape.

## 3. Premier pas fait (recadrage du 2026-10-25)

| Flag | Chaîne | Code | Channels produits |
|---|---|---|---|
| `HAS_INPUT_PROC` | `inputChain` (boutons vers états, runlevel) | `core/system/modules/runlevel/proc_config.cpp` (était sous `IS_MAINBOARD`) | `KEY_ACTIVE` (avec `HAS_IGNIT_KEY`), `DIRECT_DRIVE`, `CRUISE_ACTIVE` — `dumper_truck/processors/input.cb`, thème `input` |
| `HAS_SIM_PROC` | `simChain` (régime, traction, état de conduite) | `volvo_A60H_bruder/combus/processors/sim/proc_config.cpp` (était sous `IS_MAINBOARD`) | `ESC_SPEED_BUS`, `DRIVE_STATE_BUS`, `ESC_RPM_BUS` — `dumper_truck/processors/traction.cb`, `throttle.cb`, thème `sim` (nouveau) |

Les deux flags sont posés sur la carte mère de la Volvo et du nœud d'essai. Le lien « remote envoie l'intention, la machine calcule l'état » a été acté en même temps : `KEY_BTN`, `DIRECT_DRIVE_BTN` et `CRUISE_TOGGLE_BTN` sont des commandes `BASE downlink`.

## 4. Questions ouvertes

- **Passage de `millis()` à zéro (49,7 jours) — clos (2026-12-18)** : les deux défauts portaient sur `cb_brake` et `cb_gear`, rangés en `.cbpro.bak` (processeurs à couplages cachés, plus utilisés). Les blocs et processeurs actuels (`traction_update`, `cb_timeout_fn`, `cb_key_update`…) comptent par différence `now - start`, sûre au passage. Texte d'origine : **Passage de `millis()` à zéro (49,7 jours), deux défauts** relevés à l'audit du 2026-11-17, reportés à ce chantier (décision du propriétaire) : une échéance absolue `now + durée` comparée par `<` / `>=`.
  - `cb_brake.cpp:89-96` (`holdUntilMs`, `reverseHoldMs` 400 ms) : si la fenêtre chevauche le passage, le frein reste à fond 49,7 jours.
  - `cb_gear.cpp:285-291` (`dampEndMs`, `upshiftDampMs` 500 ms) : l'accélération reste gelée ; en plus, 0 sert de marqueur « pas de fenêtre ».
  - Correctif proposé : `(int32_t)(now - deadline) >= 0` (la forme de `combus_pairing`), un booléen de fenêtre active dans `cb_gear`, un test Unity à cheval sur le passage. Le protocole, lui, est sain.

- Format du paquet (`.cbchain`) : contenu (YAML qui décrit la chaîne, ou YAML qui pointe vers le C++ des processors), place des `.cb` inclus. Champs déjà décidés : `stage` et, pour l'étage `source`, `source` (§2.9).
- Ce qui est généré à partir du paquet (tableaux `CbProc` / `CbChain`, aujourd'hui écrits à la main dans `proc_config.cpp` et les `*_config.h`), et ce qui reste du C++ écrit à la main (les fonctions des processors).
- Comment se déclare une redéfinition de configuration seule (nom du traitement type, champs remplaçables).
- Liste des thèmes qui ont des chaînes, et nom de leurs flags ; place de la chaîne du runlevel, aujourd'hui dans les chaînes d'entrée (piste : l'étage système, §2.10).
- **Retrait de `layerOk()`** (identité des écritures, `combus_access.cpp`), décidé au link rework (2026-12-05) : gardée pour le merge, elle ne refuse rien dans une configuration valide (le code de la carte écrit en `BOARD`, les liens n'écrivent que leur vue ou leur table). Deux préalables à son retrait : un contrôle du builder (une table de lien qui n'est pas une source ne vise jamais un `BOARD`) ; et la portée du lien à la place de l'identité pour savoir si un lien va vers un autre nœud, **réglé** par le chantier ComBus directions (2026-12-06) : l'indicateur `interNode` de `combus_frame.cpp` est retiré avec le chemin sans table entre nœuds.
- **Restes du chemin sans table entre nœuds** (ComBus directions, 2026-12-06) : depuis que tout lien entre nœuds a sa table, ces morceaux ne servent plus : la taille de trame de la vue `BASE` (`combus_tx.cpp`, `case ChanLayer::BASE`), le comptage `INTER_NODE` de `wireCounts()` (`combus_link_setup.cpp`), l'attente du MD5 `BASE` dans `combus_link_start()`, la génération de `combus_base_md5.h` et des constantes `kCombusBaseStable*`. À retirer avec les protocoles, preuve à part.
- **Le verrou `HALT` dans l'étage système** (§2.10) — **réglé par le verrou de canal, §2.11** ; texte d'origine : un processeur avec un état `{ latched }`, mais il doit voir `HALT` avant qu'on puisse l'écraser. Le `HALT` écrit par le `default` de `main.cpp` arrive dans `RUNLEVEL` au cycle suivant ; placé après les chaînes de la machine, le verrou arrive trop tard (sur un front de `KEY_ACTIVE`, `runlevel` a déjà écrit `STARTING` par-dessus). Deux pistes : le processeur a deux points d'appel (il observe en tête de boucle, il impose après les chaînes) ; ou l'automate de `main.cpp` garde le verrou avec son `lastRunLevel`, vérifié avant le `switch` (sinon `STARTING` réveille les moteurs un cycle).
- ~~Fichier mort `runlevel_procs.h`~~ : déjà retiré (constaté le 2026-12-18) ; `runlevel_config.h` a lui aussi disparu, la chaîne du runlevel est une `.cbchain`.
- Les autres boutons bruts de `inputs/input.cb` (`SUBGEAR_SET_BTN`, `GEAR_UP_BTN`, `GEAR_DOWN_BTN`, `CRUISE_UPDATE_BTN`, `HORN_BTN`) : commandes qu'une télécommande pourra envoyer, donc `BASE downlink` comme `KEY_BTN` ? Les sticks bruts restent `SYSTEM` (périphérique local, avant conditionnement). **Tranché le 2026-11-24** ([sources de commandes](../src/core/system/input/README.md)) : tous les boutons et sticks, `KEY_BTN`, `DIRECT_DRIVE_BTN` et `CRUISE_TOGGLE_BTN` compris, deviennent les entrées `BOARD` du type, sous `requires: [HAS_REMOTE]`, sur la carte d'acquisition.


## 5. Prototype de la configuration des processors (2026-12-08, branche `processors-rework`)

Intention validée par le propriétaire : **la struct C++ reste la source de vérité, le YAML ne porte que des valeurs.** Pas de lexique YAML contre variable C : la clé YAML est le nom du champ. Un hybride, avec une échappatoire en C++ pour ce qui ne rentre pas.

Le prototype (jetable, hors du dépôt) lit un header annoté et un `.cbchain`, et génère ce que `key_runlevel_config.h` de la Volvo écrit aujourd'hui à la main.

**1. Le processor déclare sa fiche, dans son header** (deux annotations seulement) :

```cpp
/// @cbproc cb_btn_push_fn  cfg=CbBtnCfg  state=CbBtnState

struct CbBtnCfg {
    uint16_t     bound;    ///< Target or boundary value.   @range 0..65535
    uint16_t     holdMs;   ///< Hold threshold (ms).        @range 0..60000
    CbBtnTrigger trigger = CbBtnTrigger::ON_PRESS;
};
```

**2. Le paquet `.cbchain` dit l'assemblage et les valeurs** :

```yaml
chain: key_runlevel
requires: [HAS_INPUT_PROC, HAS_IGNIT_KEY]
in:  KEY_BTN
out: KEY_ACTIVE
procs:
  - name: key_on
    fn: cb_btn_push_fn
    cfg: { bound: 1, holdMs: 0 }
  - name: key_off
    fn: cb_btn_push_fn
    cfg: { bound: 0, holdMs: 3000, trigger: ON_PRESS }
```

**3. Le builder génère** les `constexpr CbBtnCfg k_key_on_cfg { .bound = 1u, .holdMs = 0u, };`, les `static CbBtnState g_key_on_state {};` et le tableau `CbProc kKeyRunlevelProcs[]`, comme aujourd'hui à la main.

**Refus vérifiés** : `holdMs: 90000` (hors `@range`, message avec la borne), `holdms` (champ inconnu, nom du champ voulu), `trigger: ON_HOLD` (absent de l'enum, valeurs permises listées).

**Ce que le prototype ne couvre pas encore** : `std::optional<RunLevel>` (`null` = pas d'écriture) et un champ sans valeur par défaut comme `claim` de `CbRunlevelCfg` ; l'état partagé entre deux procs ; les `cfg` imbriquées. Une struct qui sort du sous-ensemble reste en C++ (`cfg: cpp:<symbole>`).

**Faisabilité des autres points du chantier** (à instruire) :

| Point | Lecture |
|---|---|
| Catalogue des processors | même idée que le catalogue `BASE` : un registre des `@cbproc` du cœur, choisis par nom dans les paquets. Réutilise le principe (lecture à part, nom inconnu refusé) |
| Dépendances (`requireComBus`) | les `in:` et `out:` du paquet et les channels que les procs lisent sont vérifiables contre le catalogue `BASE` et les `.cb`. **Trou** : un processor qui lit un channel en interne (par exemple `FAILSAFE_HARD` dans la chaîne du runlevel) ne le montre pas dans sa config : il faudra le déclarer dans la fiche (`reads=`, `writes=`) |
| Étages et sans état (§2.9) | `stage:` dans le paquet, et un `stateless` dans la fiche du processor : le builder refuse un état dans une chaîne `source`. Faisable |
| Redéfinition cœur → type → machine (§2.3) | même ordre de résolution que la découverte ; « remplacer en entier » est simple à vérifier. Le journal du build dit quel niveau a gagné |
| Un seul producteur par channel | déjà garanti par `requires: [HAS_<THEME>_PROC]` ; le paquet le porte |

### 5.1 Décisions de rangement (2026-12-08, propriétaire)

- Ce qui **décrit le code** (la fiche : `@cbproc`, `@range`, `reads=`, `writes=`, `stateless`) vit avec le code, dans `src/core/system/combus/processors/<thème>/`. Ce qui **nomme ou choisit une valeur** (configs nommées, procs nommés, chaînes) vit dans la config.
- `src/core/config/combus/` est le **miroir** de `src/core/system/combus/`. Les catalogues y sont côte à côte : `channels/` (déplacé de `src/core/config/channels/` le 2026-12-08), `processors/` (mêmes sous-dossiers de thème que `system`), `chains/` (au même niveau que `processors/`).
- Les sortes de contenu se distinguent par l'extension (noms définitifs au §5.2 : `.cbcfg`, `.cbproc` pour l'étape, `.cbchain` pour la chaîne), dans le dossier du thème ou dans `chains/`.

### 5.2 Formats et règles décidés (2026-12-08, propriétaire)

**Extensions** (singulier, comme `.cb` et `.mtype` ; le pluriel est dans le fichier : `configs:`, `steps:`, `channels:`) :

| Extension | Contenu |
|---|---|
| `.cbcfg` | configs nommées d'**une struct** de config (`cb_btn.cbcfg` : `key_on`, `key_off`), sans channel, sans fonction, sans état |
| `.cbproc` | un processor et sa config, réutilisable (une étape nommée, `halt_hold`) ; sans câblage de channel |
| `.cbchain` | une chaîne complète : étage, `requires`, entrée, sortie, étapes ; les channels que la chaîne crée, s'il y en a |

Ordre du renommage : d'abord l'actuel `.cbproc` (le paquet) devient `.cbchain` (code, tests, doc vivante ; les archives restent figées), puis `.cbproc` reçoit son nouveau sens. Entre les deux, le builder refuse `.cbproc` avec un message qui renvoie vers `.cbchain`. Aucun fichier `.cbproc` n'existe encore dans le dépôt.

**Règles des chaînes** :
1. Un `requires` au niveau de la chaîne conditionne la chaîne **et** ses channels ; une condition plus étroite sur un channel seul est refusée (channel sans producteur).
0. **Qui instancie quoi** (propriétaire, 2026-12-14) : un `BASE` est instancié par l'environnement du type de machine (le catalogue, choisi par le `.mtype`), un `SYSTEM` par un module (un `.cb`), un `BOARD` peut l'être par une chaîne. **Fait** : une `.cbchain` ne déclare que des `BOARD` (un `BASE` ou un `SYSTEM` y est refusé, `canon/channels.py: _chain_channels`), sans `requires` propre : ils prennent celui de leur chaîne. Elle peut **référencer** un `BASE`, un `SYSTEM` ou un `BOARD`. Un id déjà défini ailleurs reste une erreur au build (`ChannelConflictError`), quel que soit le scope.
0 bis. **Un canal qui a un `requires` n'est nommé que par une section qui l'a aussi** : le builder vérifie l'existence au build (`chain_layers._check_channels_exist`) et dit quels drapeaux ajouter à la chaîne, à l'étage ou à l'étape, au lieu d'une erreur C++ sur un identifiant absent. Tests : `test_chain_channels.py`.
1 bis. **Un `requires` par étape** (un contributeur), fait le 2026-12-14 : une étape peut ajouter ses propres drapeaux ; le `requires` le plus haut est toujours le plus fort. Une chaîne sans tous ses drapeaux n'a ni étage ni étape ; un étage sans tous ses drapeaux n'a pas d'étape ; une étape sans tous ses drapeaux est laissée de côté (`chain_layers._with_active_steps`, tests L9). Les chaînes du failsafe, écrites à la main avec des `#if` (`failsafe_chain.cpp:34, 44`, `failsafe_soft_chain.cpp:19, 38`), pourront passer en `.cbchain` avec ce `requires` par étape.
2. **Une chaîne de machine** (dans `config/combus/chains/`, niveau cœur, type ou machine) **écrit des `BASE` du catalogue et ne crée aucun channel.** Un `.cbchain` placé dans le dossier d'un **module** peut déclarer ses channels **privés** (`BOARD`), sous le `requires` de sa chaîne ; ses résultats partagés sont des `BASE` promus par le module (voir l'hypothèse du link virtuel). La séparation est l'emplacement.
3. Un channel qu'une chaîne crée n'est déclaré que dans cette chaîne ; pas d'`include:` de `.cb` ; deux chaînes qui produisent le même channel : refusé.
4. `in:`, `out:` et les channels lus par les étapes sont des références vérifiées (existent, type concordant). Remplacer une chaîne la remplace en entier, channels compris ; le builder refuse si un lecteur perd sa source.
5. Une chaîne qui écrit un `BASE` tourne sur la carte mère.

**Routage de couches** (remplace le `cb_bypass` posé au début de chaque chaîne de simulation, par exemple `dump_config.h:54` et `gear_config.h:79`) :
- une chaîne a une ou plusieurs couches, **toutes compilées** ; le choix se fait **à l'exécution**, par un channel numérique sélecteur (`DIRECT_DRIVE`) ;
- l'ordre déclaré est la priorité : la première couche dont le sélecteur est vrai s'exécute, la dernière est le défaut ; même entrée et même sortie pour toutes ; un seul sélecteur par couche ; pas d'état partagé entre couches ;
- au changement de couche, les états de la couche qui devient active sont remis à zéro, et ce qui cesse d'être produit retombe à sa valeur sûre (règle du gestionnaire, la même que pour la perte d'un link) ;
- le builder génère l'aiguillage et vérifie : une couche par défaut, un sélecteur qui existe.

**États de mode** : `DIRECT_DRIVE` et `CRUISE_ACTIVE` deviennent des modèles `BASE` du catalogue (comme `GEAR_BUS` et `SUBGEAR_BUS`). **`KEY_ACTIVE`** devient privé à un module clé + runlevel (état du processeur, §2.10) ; à vérifier à l'audit : aucun autre lecteur que la chaîne du runlevel (la télécommande, le tableau de bord). **`ESC_SPEED_BUS` et `ESC_RPM_BUS`** passent à un module moteur (moteur, boîte et rapports, régime), avec des leviers facultatifs d'entrée et de sortie ; un levier non branché ne crée pas son channel. Gros morceau : chaîne de simulation (ordre 3).

**Hypothèse ouverte, précisée le 2026-12-08 : un module est un link virtuel.** Les modules de source locale (PS4) le sont déjà : leurs propres channels `BOARD` (thème `source`, sous le flag du module), un mappeur (la table d'un link), vivant ou non selon l'âge du dernier échantillon, valeur sûre par le gestionnaire, **ni poignée de main, ni MD5, ni transport** ([sources de commandes](../src/core/system/input/README.md)). Le README écarte déjà le port virtuel à vraies trames (un détour) et note que le retour d'une manette serait des channels de sortie avec leur propre mappeur.
- **Réutilisé** : le contrat de channels avec une direction vue du module, les entrées facultatives sous `requires`, la valeur sûre à la perte (la même règle pour un link, une couche quittée, un module coupé), le mappeur, les contrôles (un seul producteur, types, noms).
- **Pas réutilisé** : poignée de main, MD5, transport (même firmware, appel synchrone).
- **Promotion en `BASE` par le module** (propriétaire, 2026-12-08) : le module choisit ses sorties dans le catalogue, comme un coupler (`uplink` : il produit ; `downlink` : il reçoit). Le `BASE` d'un nœud devient : **le `.mtype` + les couplers instanciés + les modules actifs**, fusionnés par nom (extension de C6, à écrire dans le builder quand le chantier s'ouvre). `ESC_SPEED_BUS` et `ESC_RPM_BUS` entreraient au catalogue, produits par le module moteur ; un module son sur une extension lit le régime par la diffusion du `BASE`. Un module ne crée que des channels `BOARD` privés ; ses résultats partagés sont des `BASE` promus. **Le sens impose le placement** : un `BASE` est produit sur la carte mère, donc le module qui le produit aussi.
- **Limite** : un producteur de `BASE` hors carte mère (capteur sur l'extension, `boardDirection: downlink`) reste ouvert (WIP Master §4) ; cette idée ne le règle pas.
- À tester sur le module moteur (chaîne de simulation, ordre 3) ; le PS4 est déjà conforme. Aucun nom pour le contrat commun (link, source, module moteur, module son) : à décider.

### 5.3 Inventaire des structs de config et règles du lecteur (2026-12-08, étape 2)

Inventaire des 11 structs de config des processors (aucune écrite hors de `processors/` et de `include/struct/combus/processors/`, ce dernier dossier étant déprécié : les structures iront en tête du header du processeur) :

| Struct | Champs | Cas |
|---|---|---|
| `CbBtnCfg` | `uint16_t` ×2, enum | simple |
| `CbDelayCfg` | `uint16_t`, `bool` | simple |
| `CbCenterCfg`, `CbDirCfg` | `uint16_t neutral = CbusNeutral` | défaut par constante |
| `CbScaleCfg` | `uint16_t` ×3, dont `outMin = 0` | défaut |
| `CbRunlevelCfg` | `optional<RunLevel>` ×3, `bool claim` | `optional`, enum d'un autre header, champ sans défaut |
| `CbRunlevelHoldCfg` | `RunLevel hold` | enum d'un autre header |
| `CbBypassCfg` | `optional<uint16_t>` | `optional` |
| `CbRampCfg` | `uint16_t`, `int16_t`, `bool` | **champs écrits à l'exécution** (`extAccelSteps`, `extBrakeSteps`, `resetRamp` : « written each cycle by a preceding proc ») |
| `CbBrakeCfg` | `uint8_t`, `uint16_t`, **`CbRampCfg*`** | **pointeur vers la config d'un autre processor** |
| `CbCruiseCfg` | `bool`, **`const CbRampCfg*`**, **`CbRampState*`** | **pointeurs** vers la config et l'état d'un autre processor |

**Règles proposées pour le lecteur** :
1. **Types permis dans le YAML** : entiers (`uint8_t`, `uint16_t`, `uint32_t`, `int8_t`, `int16_t`, `int32_t`), `bool`, une enum (par son nom de valeur, lue dans le header qui la définit), `std::optional<T>` de ceux-là (`null` = vide). Tout autre type est refusé, avec le nom du champ.
2. **Un défaut est opaque** : un champ qui a un défaut (`= CbusNeutral`, `= std::nullopt`, `= 0u`) et que le YAML n'écrit pas n'est pas émis ; c'est le défaut du C++ qui joue. Le lecteur n'évalue jamais une expression C++. Un champ sans défaut doit être écrit.
3. ~~**`@runtime`** : un champ qu'un autre processor écrit pendant l'exécution se marque `@runtime` dans le commentaire de son champ. Le YAML ne peut pas l'écrire (refusé) ; la config générée n'est pas `constexpr` quand sa struct a un champ `@runtime`.~~ **Abandonnée le 2026-12-09** (voir le lecteur de fiches, plus bas). C'est un défaut de conception à terme (un état dans une config), noté pour le chantier de la chaîne de simulation, pas à régler ici.
4. **Un pointeur vers un autre processor s'écrit par référence** : `dynRampCfg: { ref: traction_ramp, cfg }` ou `{ ref: traction_ramp, state }`. Le builder vérifie que l'étape visée existe **dans la même chaîne**, qu'elle porte bien une `CbRampCfg` (ou un `CbRampState`), et génère `&k_traction_ramp_cfg`. Un pointeur vers autre chose est refusé (`cpp:`).
5. **Enum d'un autre header** : la fiche (`@cbproc`) liste les headers à lire ; une valeur inconnue est refusée avec les valeurs permises.
6. **`@range`** : seulement sur les entiers ; la borne par défaut est celle du type. Une borne hors du type est refusée à la lecture du header.
7. **Une struct qui sort de ces règles** reste en C++ et s'appelle par `cfg: cpp:<symbole>`.

Preuves prévues : un test par règle, qui échoue d'abord ; le lecteur essayé sur les 11 structs réelles du dépôt (aucune ne doit être lue de travers) ; mutants.

### 5.4 Audit des processors et décisions à prendre (2026-12-09, lecture seule)

**Décision du propriétaire (2026-12-09)** : avant de figer les formats, une passe d'uniformisation des processors, puis des règles publiées. Plan en cinq étapes validé : (1) audit ; (2) règles publiées dans le README des processors (en anglais) ; (3) filet de caractérisation sur la carte ; (4) uniformisation, processor par processor, filet identique ; (5) lecteur de fiches et formats YAML.

**Config pure et « lived config »** (propriétaire) : la config est `constexpr` (flash, issue du YAML). On garde un pointeur **optionnel vers LA MÊME config, en RAM**, pour les configs modifiables à la volée. Aujourd'hui `CbProc::dynCfg` mélange **deux usages** :
- (a) un remplacement de sa propre config par une copie RAM (`combus_proc_struct.h:85-91`) : c'est la « lived config » voulue ;
- (b) un **lien vers la config d'un autre processor** : `cb_gear` reçoit `dynCfg = CbRampCfg*` (la rampe de traction) et y écrit (`cb_gear.cpp:220`, `:275`) ; `CbBrakeCfg::dynRampCfg` et `CbCruiseCfg::dynRampCfg` pointent aussi sur elle. Ce second usage est la cause de la confusion.

**Audit : écarts relevés**

| # | Écart | Où |
|---|---|---|
| 1 | Des processors écrivent dans la config d'un autre (`extBrakeSteps`, `extAccelSteps`, `resetRamp`, `rampTimeMs`) : un état dans une config, par pointeur, sans déclaration | `cb_brake.cpp:119`, `cb_gear.cpp:234`, `:293`, `cb_ramp.cpp:56`, `:135` |
| 2 | Un processor lit l'effet d'un autre : l'ordre de la chaîne porte un sens caché | `cb_cruise.cpp:76` (« must come after brake », `cb_cruise.h:31`) |
| 3 | Un pointeur sur l'**état** d'un autre processor (`CbRampState*`) : un `state` n'appartient plus à une seule ligne de chaîne (§2.10) | `cb_cruise_struct.h:45`, `cb_cruise.cpp:34` |
| 4 | **Passage de `millis()` à zéro : cassé** (une comparaison `now < échéance`, et `0` utilisé comme marqueur « pas de fenêtre ») | `cb_brake.cpp:97` (`holdBrake`), `cb_gear.cpp:284-296` (`dampEndMs`) |
| 5 | Passage de `millis()` à zéro : **correct** (soustraction non signée) | `cb_btn.cpp:42`, `cb_delay.cpp:36`, `cb_ramp.cpp:65`, `:143`, `gear_fsm.cpp:38`, `cb_gear.cpp:347` |
| 6 | 7 structs de config dans `include/struct/combus/processors/` (dossier déprécié), 4 dans le header du processor | `cb_bypass`, `cb_center`, `cb_scale`, `cb_brake`, `cb_cruise`, `cb_dir`, `cb_ramp` (+ leurs `State`) |
| 7 | Un seul canal secondaire d'entrée (`inCh` / `inValue`) et un de sortie (`outCh`) par processor : c'est ce qui pousse aux liaisons par pointeur | `combus_proc_struct.h:97-116` |
| 8 | Aucun test des processors de simulation (`cb_ramp`, `cb_brake`, `cb_gear`, `cb_cruise`, `cb_scale`, `cb_center`) | `test/` : seuls `test_runlevel` et `test_remote_source` |
| 9 | Nommage : `cb_<nom>_fn` partout, sauf `cb_in_fn` / `cb_out_fn` (`cb_io`), `cb_sym_ramp_fn` / `cb_uni_ramp_fn` | à régler avec les fiches |

**Les processors se classent en deux familles** (c'est l'enseignement de l'audit) :
- **indépendants** (aucun lien à un autre) : `cb_bypass`, `cb_io`, `cb_reset`, `cb_runlevel*`, `cb_btn`, `cb_delay`, `cb_or`, `cb_abs`, `cb_center`, `cb_scale`, `cb_dir` ;
- **couplés** (écrivent ou lisent l'effet d'un autre) : `cb_brake`, `cb_ramp`, `cb_cruise`, `cb_gear` (et `gear_fsm`) : tout le groupe de la **traction**.

**Point 2 : les liens entre processors. Trois voies**

| Voie | Principe | Pour | Contre |
|---|---|---|---|
| **A. Pas de lien dans une chaîne ; les processors couplés forment un module** | une chaîne n'a que des étapes indépendantes. Les étapes qui doivent partager un état vivent dans **un seul module** (une unité C++ avec son état commun) dont le contrat est ses channels | simple, cohérent avec le module moteur déjà décidé (`ESC_*`, boîte, rapports) ; aucune priorité à inventer | la traction devient un gros module à écrire ; ce n'est pas une simple réorganisation |
| **B. Signaux de chaîne** | un signal nommé et typé, **privé à la chaîne**, déclaré dans la fiche (`provides` / `uses`), stocké par le builder ; vérifié au build | liens explicites, vérifiables, ordre vérifié (le lecteur après le producteur) | un nouveau concept ; quatre processors à refaire |
| **C. Référence à l'état d'un autre** (`ref: {...}`) | le lien est déclaré dans le YAML et vérifié | peu de code à toucher | le couplage reste ; viole la règle « un `state` par ligne » |

**Priorisation : pas nécessaire si la règle suivante est tenue.** Dans le code actuel chaque donnée partagée n'a **qu'un seul écrivain** (`extBrakeSteps` par `cb_brake`, `extAccelSteps` et `resetRamp` par `cb_gear`). Règle proposée : **un signal n'a qu'un producteur** (comme un channel `SYSTEM uplink`) ; le builder refuse le second. Une priorité entre écrivains ne sert que s'il y en a plusieurs, ce qu'on interdit.

**Recommandation** : A pour le groupe de la traction (il devient le module moteur, avec ses channels `BASE` promus), B seulement si un cas couplé reste hors module après la passe, jamais C. La chaîne de simulation (ordre 3) s'écrit alors sur cette base.

**Point 3 : « lived config »**. Proposition : `cfg` (flash, `constexpr`) et un pointeur optionnel `live` vers une copie RAM **de la même struct**, initialisée depuis `cfg` au démarrage, qui remplace `dynCfg` ; le processor lit `live` si non nul, sinon `cfg`. **Seul un éditeur** (console, tableau de bord, télécommande) ou le module propriétaire peut l'écrire ; **aucun autre processor de la chaîne**. Le lien vers la config d'un autre processor (usage (b)) disparaît de `CbProc`.

**À trancher** : la voie A, B ou C ; la règle « un signal, un producteur » ; le nom et les droits d'écriture de `live`.

### 5.5 Décisions du 2026-12-09 et règles proposées

**Décidé (propriétaire)** :
1. **`dynCfg` garde son nom.** Rôle recadré : la copie RAM modifiable **de la même config** (« lived config »), jamais le lien vers la config d'un autre processor. La config reste `constexpr` ; `cfg` en flash, `dynCfg` optionnel en RAM.
2. **La traction est un module** : `cb_brake`, `cb_ramp`, `cb_cruise`, `cb_gear` et `gear_fsm`. Y entrent des `BASE` comme entrées, en sortent les `BASE` qu'il génère ; **rien n'est exposé dans la chaîne**. Ses liens internes sont privés (une unité C++, un état commun).
3. **Un seul producteur par donnée partagée** ; pas de priorisation des processors. On essaie sans.
4. **Tous les écarts de §5.4 sont à corriger dans la passe d'uniformisation**, avec le filet de caractérisation (étape 3) en place avant.

**Le défaut `millis()` de `cb_brake`, précisé** (`cb_brake.cpp:85-97`, `CbBrakeState::holdUntilMs`) :
- `holdUntilMs = now + reverseHoldMs` (une échéance absolue), puis `holdBrake = (now < holdUntilMs) ? maxBrake : 0`.
- **Cas 1, l'échéance enjambe le zéro** : le hold démarre à `2^32 − 100` ms, l'échéance vaut `300` ; `now < 300` est faux, donc **aucun maintien** pendant 100 ms ; après le passage, `now` vaut `0..300` et le **frein est tenu à fond** pendant 300 ms alors qu'on ne le demande pas.
- **Cas 2, l'échéance périmée** : `holdUntilMs` n'est jamais remis à zéro. Un maintien a eu lieu tard dans le cycle (valeur proche de `2^32`) ; il expire normalement ; **au passage de `millis()` à zéro**, `now` est petit et `now < holdUntilMs` redevient vrai : **frein à fond jusqu'à ce que `now` rattrape l'échéance, soit jusqu'à 49,7 jours**. Il suffit d'un seul maintien dans les dernières secondes avant le passage pour déclencher ce cas.
- **`cb_gear.cpp:284-296` a la même structure** (`dampEndMs`, avec en plus `0` comme marqueur « pas de fenêtre ») : l'accélération se gèle.
- La différence signée `(int32_t)(échéance - now) > 0` règle le cas 1, mais **pas le cas 2** au-delà de 24,8 jours après l'expiration. Il faut donc aussi un **drapeau d'activité** remis à faux à l'expiration.

**Règles proposées (« voir plus loin »), à valider avant de les publier** :
- **T1. Le temps est injecté par le runner.** Aucun processor n'appelle `millis()` ; le runner le lit **une fois par tour** et l'écrit dans `CbProc` (comme il écrit `inValue`). Une seule heure par tour pour toute la chaîne, et les tests peuvent **simuler le passage à zéro** sans attendre 49,7 jours.
- **T2. Une fenêtre de temps = un drapeau d'activité et un départ**, comparés par `now - start < durée` (soustraction non signée). On ne stocke jamais d'échéance absolue, et `0` n'est jamais un marqueur. Le drapeau est remis à faux à l'expiration.
- **P1. Un processor est une étape pure** : il lit `inValue`, sa `cfg` (ou `dynCfg`), son `state`, l'heure injectée ; il n'écrit que `value`, `claimed`, `outValue` et son propre `state`. Tout le reste est un module.
- **P2. `Cfg` et `State` en tête du header du processor** ; plus rien dans `include/struct/combus/processors/` (dossier déprécié).
- **P3. Un `State` à zéro est un état initial valide**, et un test le vérifie pour chaque processor.
- **P4. Chaque processor a sa fiche (`@cbproc`) et son test de caractérisation**, sans quoi il n'entre pas dans le catalogue.
- **P5. Le pipeline calcule en `int32_t` et borne à la sortie** (§2.7), sans débordement non signé caché (`cb_center` et `cb_abs`, déjà notés).

**À valider** : T1 (changer `CbProc` pour injecter l'heure) et T2, qui conditionnent la correction du défaut ; P1 à P5 en bloc ou une par une.

**Tranché (propriétaire, 2026-12-09)** : **T1-léger** et **T2** retenues. Un processor n'appelle plus `millis()` : il appelle `cb_now_ms()` (`processors/cb_time.h`, en-tête seul), qui vaut `millis()` en production et qu'un test remplace par `cb_time_set_source()` pour jouer n'importe quelle heure, le passage à zéro compris. **Fait** (sans changement de comportement) : le crochet et les 6 processors qui lisaient `millis()` (`cb_btn`, `cb_delay`, `cb_ramp`, `cb_brake`, `cb_gear`, `gear_fsm`) ; 10 compilations, `test_runlevel` 20/20. Le défaut de `cb_brake` et de `cb_gear` reste **à corriger**, après le filet de caractérisation (étape 3), qui doit d'abord le faire échouer.

**Avancement du filet (2026-12-09)** : suite `test_processors` (env du même nom, `pio test -e test_processors`), 51 tests sur la carte. **Partie 1** : les processors indépendants (`cb_btn`, `cb_delay`, `cb_or`, `cb_abs`, `cb_center`, `cb_scale`, `cb_dir`, `cb_bypass`, `cb_reset`, `cb_io`, `cb_runlevel*`) ; 5 mutants tués. **Partie 2** : la traction (`cb_ramp`, `cb_brake`, `cb_cruise`) ; les attentes écrites à la main d'après la lecture du code passent au premier essai, sauf les trois tests d'enjambement du passage à zéro, qui ont **échoué d'abord** et ont fait trouver un **troisième défaut** :
- `cb_brake` : le maintien enjambant le zéro, et le maintien périmé qui revient. **Corrigé** : une fenêtre = un drapeau `holdActive` et un départ `holdStartMs` (règle T2), plus d'échéance absolue.
- `cb_ramp` (**nouveau**) : le marqueur « première fois » était `lastUpdateMs == 0`. Un tic qui tombe pile sur `millis() == 0` remet la position au neutre (saut). **Corrigé** : un champ `started` dans `CbRampState`, et un temps de 0 redevient une heure valide.
- `cb_gear` : même défaut que `cb_brake` (`dampEndMs`, avec `0` comme marqueur « pas de fenêtre »). **Corrigé avec sa partie 3** : `dampActive` et `dampStartMs`, plus d'échéance absolue. Les 3 tests (fenêtre qui enjambe le zéro, fenêtre qui finit pile sur zéro, fondu du régime) ont échoué d'abord ; les 18 autres tests de la partie 3 (`gear_fsm`, rapports, sous-vitesses, sens, pont vers la rampe, gel de l'accélération, fondu) passent au premier essai.

**Le filet est complet (72 tests, `test_processors`)**. Reste à écrire : rien pour les processors existants. Prochaine étape du plan : l'uniformisation, processor par processor (règles P1 à P5), puis le lecteur de fiches.

**Lecteur de fiches : fait (2026-12-09)** (`scripts/combus_builder/proc_sheet.py`, 30 tests dans `test_proc_sheet.py`, 10 mutants tués, essayé sur les structures réelles). Règles retenues, qui **remplacent celles du §5.3** là où elles diffèrent :
- **La fiche est dans le Doxygen de la fonction** : ` * @cbproc cb_btn_push_fn  cfg=CbBtnCfg  state=CbBtnState  [stateless]` (ou `/// @cbproc ...`). Les 14 headers de processors sont annotés (31 fonctions).
- **Types écrits en YAML** : entiers, `bool`, enum (lue dans le header qui la définit), `std::optional` de ceux-là (`null` = vide). Un **pointeur ou un autre type est `unsupported`** : le YAML ne peut pas l'écrire, la config reste en C++. Les `ref` entre processors du §5.3 **disparaissent** : les processors couplés de la traction forment un module (§5.5), pas une chaîne.
- **Un champ sans défaut doit être écrit, un `optional` compris** (`null` pour vide) ; un champ avec défaut non écrit garde le défaut du C++ (le lecteur n'évalue jamais de C++). Un champ `unsupported` non écrit reste à zéro (le C++ le value-initialise).
- **`@range lo..hi`** dans le commentaire du champ, validé à la lecture contre le type. **Pas de `@runtime`** (propriétaire, 2026-12-09) : la config `cfg` reste constante ; ce qu'un autre processor modifie pendant l'exécution (`extAccelSteps`, `extBrakeSteps`, `resetRamp` de `CbRampCfg`) s'écrit dans la **copie RAM `dynCfg`**, le « lived config », jamais dans `cfg`. Quand la traction sera un module, ces champs en sortent.
- L'initialiseur suit l'ordre de déclaration des champs. Message d'un champ inconnu : le nom le plus proche.
Pas encore branché sur la génération : il reste la lecture des `.cbcfg`, `.cbproc` et `.cbchain` qui s'en servent.

**Première chaîne générée : l'entrée de frein (2026-12-09)** : `core/config/machines/dumper_truck/chains/brake_input.cbchain` (niveau « type »). Décisions du propriétaire : un `.cbchain` par chaîne, **un header généré par chaîne** (`combus_chain_<nom>.h`), le descripteur `CbChain` généré avec le tableau de procs (`in:` et `out:` écrits une seule fois), config **en ligne** d'abord (`.cbcfg` à la première redéfinition réelle) ; les finesses à l'usage. Le builder (`chains.py`, 29 tests, 16 mutants, branché dans le hook, étape 7c) lit les `.cbchain` du type de machine, les vérifie contre les fiches et les channels, et écrit le header ; les flags de `requires` le gardent. Le `proc_config.cpp` de la Volvo inclut `<combus_chain_brake_input.h>` et range `kBrakeInputChain` dans `kInputChains[]` (tableau et enum `INPUT_*` restent écrits à la main). Le header généré reproduit le fichier écrit à la main (`brake_input_config.h`, supprimé) ; vérifié : 10 compilations, `test_runlevel` 20/20 dont les 4 cas du frein, 1672 tests Python.
**À traiter ensuite** : un fichier `.cbcfg` (config nommée) et la redéfinition par niveau ; `cfg-optional` pour `cb_bypass` (config omise = `nullptr`) ; les autres chaînes d'entrée (sous-vitesse, conduite directe, clé, croisière) ; les tableaux de chaînes par étage générés, avec l'énumération `INPUT_*`.

**Entrées analogiques, `zeroAt` et `center` (2026-12-09, vérifié dans `ps4_backend.cpp:80-106`)** :
- Toutes les entrées analogiques partagent un **domaine brut centré sur le neutre** : un stick est écrit dans [0..65535], une gâchette dans [neutre..65535], soit la moitié positive d'un stick. Les deux ont la même course positive, **32768 unités**, qui est l'`inMax` de `scale`. Un stick et une gâchette sont donc échangeables par construction ; la moitié négative d'un stick freine comme l'autre côté (`abs`).
- La gâchette unipolaire dès le backend (`zeroAt: start`, valeur sûre 0) est **écartée** : elle casserait cette interchangeabilité (un stick à fond en avant donnerait la moitié de la plage), sauf conversion explicite dans le mappeur.
- `center` est un **pont** : le moteur de chaînes lit en brut. Quand il sera logique (SC1, §2.7) et `BRAKE_STICK` déclaré `zeroAt: neutral`, `center` disparaît ; restent `abs` et `scale`.
- L'avertissement du builder sur la valeur sûre analogique (`BRAKE_BUS`, `GEAR_BUS`, `SUBGEAR_BUS`, `ESC_RPM_BUS`, `RUNLEVEL`) **n'est pas un défaut** : c'est la liste vivante décidée le 2026-10-27 des chaînes pas encore sûres au neutre (`test_neutral_value.py`). On la vide par le travail (`zeroAt: neutral` et chaînes logiques), pas en changeant la règle. Redéfinir la règle en « sûr = zéro logique » serait une décision du propriétaire.
- **À auditer en SC1** : le passage en logique agit sur les lecteurs des sorties (pilotes ESC et servos, `ESC_SPEED_BUS` est centré) : déclarer `zeroAt: neutral` change ce que renvoient les accesseurs logiques.

**`brake_input` adaptée à la norme (2026-12-10)** : `BRAKE_STICK` est déclaré `zeroAt: neutral`, l'étape `center` est retirée (`abs`, `scale`). Pour cela le runner (`proc_chain.cpp`, `cbRead` / `cbWrite`) lit un channel centré en **valeur logique**, signée sur 16 bits (0 au neutre), et la réécrit en brut ; les autres channels ne changent pas. C'est un **premier pas** vers SC1 (§2.7), limité aux channels `zeroAt: neutral` (aujourd'hui `BRAKE_STICK`, et `TEST_GEAR_BUS` qu'aucune chaîne ne lit). Limite : `+CbusSide` ne tient pas sur 16 bits signés et se lit `-CbusSide` ; sans effet ici (`abs`), mais un processor qui a besoin du signe à fond de course attend le pipeline `int32_t`. Vérifié sur la carte : sans le runner logique, frein relâché donnait 65533 ; avec, `test_runlevel`, `test_remote_source` (35) et `test_processors` (72) passent.

**Pipeline en 32 bits, premier temps fait (2026-12-10)** : `CbProcFn` prend `int32_t& value`, `CbProc::inValue` / `outValue` sont des `int32_t`, le runner convertit vers les 16 bits du bus à l'écriture. **Sans changement de comportement** : chaque processor calcule comme avant, et un channel centré est encore lu tassé sur 16 bits. Vérifié sur la carte : `test_processors` 73 (dont le passage d'un négatif et d'une valeur au-delà de 65535), `test_runlevel` 21, `test_remote_source` 35, `test_peer_link` 102 ; 10 compilations. **Second temps** : le runner lit un channel centré en vraie valeur signée (fin du piège `+CbusSide`), `cb_center` et `cb_abs` passent en signé ensemble, puis les autres processors qui comptent autour du neutre (rampe, frein, régulateur, boîte), channel par channel.

### 5.6 Revue d'ensemble pour le pipeline signé (2026-12-10, lecture seule)

Demande du propriétaire : reprendre **tous** les modules d'un coup, pas au fil de l'eau.

**Principe qui cadre tout** : le contenu **brut du bus ne change pas** (un channel centré reste centré sur 32767). Seul change ce que les chaînes voient. Donc les lecteurs du brut ne sont pas touchés (pilotes dans `main.cpp:145,163`, feux `light_interpreter.cpp:51`, mappeur, valeurs sûres, liens), et **les sorties sur le bus doivent être identiques avant et après**. Les seuls accès logiques hors chaînes écrivent `RUNLEVEL`, non centré.

**Channels** :
- à centrer (`zeroAt: neutral`), ensemble : `THROTTLE_STICK`, `STEERING_STICK`, `DUMP_STICK`, `THROTTLE_BUS`, `STEERING_BUS`, `DUMP_BUS`, `ESC_SPEED_BUS` (`BRAKE_STICK` est fait). Ensemble parce qu'une chaîne sans processor recopie un stick vers son bus : l'un centré sans l'autre écrirait une valeur fausse ;
- restent non centrés : `BRAKE_BUS`, `ESC_RPM_BUS`, `GEAR_BUS`, `SUBGEAR_BUS`, `DRIVE_STATE_BUS`, `RUNLEVEL`.

**Processors** :

| Groupe | Fonctions | Travail |
|---|---|---|
| Compatibles tels quels (booléens, bornes, niveaux) | `cb_bypass`, `cb_in`, `cb_out`, `cb_reset`, `cb_runlevel*` (3), `cb_btn*` (4), `cb_delay`, `cb_or` | aucun |
| Calcul signé | `cb_abs` (relit en `int16_t`), `cb_center` (sort un signé tassé), `cb_scale` (déjà en 32 bits, à relire pour un négatif) | à réécrire en `int32_t` |
| Raisonnent autour de 32767 | `cb_dir`, `cb_sym_ramp`, `cb_rev_brake`, `cb_cruise*`, `gear_dir` | raisonner autour de 0 ; états `currentPos` et `heldValue` en signé ; `CbDirCfg::neutral`, `CbCenterCfg::neutral` deviennent 0 |
| Grandeurs positives, à garder contre un négatif | `cb_uni_ramp`, `cb_brake`, `gear_fsm`, `gear_ratio_inv`, `gear_ratio` (transtypent en `uint32_t` : un négatif devient énorme), `gear_subgear_cap`, `gear_dyn_ramp`, `gear_upshift_damp`, `gear_upshift_rpm_fade` | vérifier l'entrée, borner |

**Moteur** : `cbRead` rend la vraie valeur signée d'un channel centré ; `cbWrite` **écrête** à 0..65535 au lieu de tronquer.

**Preuve** : avant toute modification, un **filet de bout en bout** : les vraies chaînes de la Volvo, du bus au bus, sur des balayages d'entrées avec l'heure truquée, sorties enregistrées avec le code actuel. Après la migration elles doivent être identiques (à 1 unité près sur les arrondis). C'est lui qui permet de tout changer d'un coup.

**Ordre** : (1) filet de bout en bout ; (2) moteur, math, traction et déclaration des channels, ensemble ; (3) doc « Values in a chain » ; (4) essai sur la Volvo par le propriétaire. À vérifier : `zeroAt` entre probablement dans l'empreinte des liens (reflasher télécommande et machine ensemble).

**Filet de bout en bout : fait (2026-12-10)** : suite `test_chains_volvo`. Les vraies chaînes d'entrée et de simulation de la Volvo, dans l'ordre de la boucle, heure truquée (20 ms par tour), sur un scénario de conduite (direction, benne, petites vitesses, marche arrière, frein, conduite directe, marche avant avec montées de rapport, régulateur, inversion) ; 9 channels relevés tous les 10 tours, 396 relevés (`golden.h`), comparés à 1 unité près. Régénérer : compiler avec `-D E2E_RECORD`. Vérifié : passe sur le code actuel ; un pas de rampe modifié le fait échouer.

**Défaut existant trouvé par le filet, non corrigé** : en marche avant normale, la boîte oscille entre deux rapports à chaque tour (`shiftGuardMs = 0` dans le réglage Volvo) ; `gear_dyn_ramp_fn` demande alors à la rampe de redémarrer son chronomètre à chaque tour (`resetRamp`), et la vitesse **reste figée** ; `extAccelSteps` reste aussi à `INT16_MIN`. Invisible sur le camion, qui démarre en conduite directe (`DIRECT_DRIVE_AT_BOOT`). À traiter avec la traction simulée ; le filet fige ce comportement tel quel.

**Processors hors Volvo** (tous ont des tests dans `test_processors`) : `cb_or`, `cb_reset` (chaînes failsafe), `cb_delay`, `cb_btn_toggle` (coupleur d'essai) ; **sans aucun utilisateur** : `cb_in`, `cb_out`, `cb_uni_ramp`, `gear_ratio`. Les deux derniers transtypent leur entrée en non signé : à protéger contre un négatif dans la migration.

**Migration du pipeline signé : faite (2026-12-10)**, d'un bloc :
- runner : un channel centré est lu signé (`brut - CbusNeutral`), réécrit avec le neutre ; toute sortie analogique est **écrêtée** à 0..65535 au lieu d'être tronquée ;
- processors : `cb_abs`, `cb_center` en signé ; `cb_dir` (`neutral` = 0), `cb_sym_ramp`, `cb_rev_brake`, `cb_cruise`, `gear_dir` raisonnent autour de 0 ; `cb_uni_ramp`, `cb_brake`, `gear_ratio`, `gear_ratio_inv` comptent un négatif pour 0 ; `cb_bypass` gagne `offsetOnClaim` ;
- channels centrés : `THROTTLE_STICK`, `STEERING_STICK`, `DUMP_STICK`, `THROTTLE_BUS`, `STEERING_BUS`, `DUMP_BUS`, `ESC_SPEED_BUS` (et `BRAKE_STICK`) ; la chaîne des gaz perd son étape `center` ;
- conduite directe : `ESC_RPM_BUS` (non centré) y transporte la position brute du stick ; les deux `bypass` qui le traversent ajoutent ou retirent le neutre. Ce double sens disparaîtra avec la traction simulée (routage de couches) ;
- tableau de bord : la position de la rampe s'affiche toujours en brut ;
- doc : section « Values in a Chain » du README des processors.
**Preuve** : `test_chains_volvo`, dont la référence a été enregistrée avec l'ancien code, passe à l'identique ; `test_processors` 75 (attentes converties en signé, cas négatifs ajoutés), `test_runlevel` 22, `test_remote_source` 35, `test_remote_link` 3, `test_peer_link` 102. **Reste** : essai sur la Volvo avec la manette (les empreintes des liens changent probablement : reflasher télécommande et machine ensemble).

### 5.7 Le contrat des chaînes : deux niveaux sur le `BASE` (2026-12-11, propriétaire)

> **Affiné par le §5.9 (2026-12-12)** : le niveau `minimal` est le traitement seul, le `sim` y ajoute la simulation.

- **Les commandes brutes restent dans les entrées** (`*_STICK`, `*_BTN`). **Le `BASE` porte les ordres de mouvement et les grandeurs associées** (un frein peut être un organe réel ou une grandeur virtuelle qui sert à calculer et mutualiser le freinage).
- **Deux niveaux**, qui produisent les mêmes `BASE` ; un sélecteur choisit à l'exécution (la conduite directe d'aujourd'hui) :
  - **minimal** (type) : recopie les entrées sur les `BASE`. Les entrées qu'il lit sont la manette minimale du type, que le builder peut déduire et vérifier ;
  - **simulation** (type, par défaut : rampes, inertie, frein au stick inversé), **réécrite en entier par la machine** (boîte, régulateur…), qui peut alors s'appuyer sur ses modules et leurs channels.
- La version du type ne lit que les entrées et les `BASE` : vérifiable au build.
- Proposé (à confirmer à l'écriture) : les sorties reviennent à leur valeur sûre au début de chaque tour, puis les chaînes actives les écrivent ; un channel que personne n'écrit reste sûr.
- **Sécurité du régulateur, à reprendre dans son module** : aujourd'hui le frein ne le coupe pas (mode `holdSpeed` : il abaisse la vitesse mémorisée), et rien ne remet `CRUISE_ACTIVE` à zéro à l'arrêt, donc il peut repartir au redémarrage (lu dans le code, pas essayé ; invisible en conduite directe). Il doit tomber au frein (`BRAKE_BUS` réunit pédale et stick inversé) et dès que la machine n'est plus en `RUNNING`.

### 5.8 Trois étages de channels et ordre d'exécution (2026-12-11) — affine le §5.7

> **Remplacé par le §5.9 (2026-12-12)** : les channels `*_CTRL` du poste de conduite et la règle « aucune lecture d'une voisine » ne sont plus la norme. Ce qui suit reste pour l'historique ; l'état du code est décrit en fin de section.

Proposé par le propriétaire, qui y trouve l'articulation qu'il cherchait :

| Étage | Channels | Contenu |
|---|---|---|
| 1. télécommande | `*_STICK`, `*_BTN` | ce que la manette envoie |
| 2. poste de conduite (les demandes) | à nommer | ce qu'un humain à bord actionnerait : accélérateur, frein, inverseur, volant, leviers, interrupteurs |
| 3. actionneurs | `*_BUS` | ce que la machine fait : mécanique, son, lumière |

- **Traitement A** (1 → 2) : propre à la télécommande (un stick donne accélérateur, frein et inverseur ; un bouton bascule un interrupteur). Peut lire l'étage 3 du tour précédent (vitesse).
- **Traitement B** (2 → 3) : la machine, **minimale** (recopie, niveau du §5.7) ou **simulée**.
- Chaque channel a **un seul auteur** : A n'écrit que l'étage 2, B que l'étage 3.
- **Ordre** : séquentiel entre étages (A puis B, puis la sécurité en ordre fixe, qui a le dernier mot) ; **aucun ordre garanti entre les chaînes d'un étage**. Règle : **une chaîne doit rester juste et sûre si ce qu'elle lit chez une voisine a un tour de retard** ; sinon c'est un module (il lui faut un ordre) ou une règle de sécurité (elle ne peut pas attendre). Le builder peut lister les lectures entre chaînes d'un même étage.
- **À affiner** : l'inverseur comme channel de l'étage 2 ; la portée (proposé : étages 2 et 3 = contrat du type, `BASE` ; étage 1 = la carte qui reçoit la télécommande) ; le suffixe de l'étage 2 (`*_CTRL` ?).

**Deux règles du propriétaire, validées (2026-12-11)** — la première remplace le « retard d'un tour entre voisines » ci-dessus :
1. **Une chaîne ne lit jamais la sortie d'une voisine du même étage.** Elle lit les étages d'avant (ce tour), les étages d'après (tour précédent) et **sa propre sortie** (sa mémoire). Le builder le refuse. Cas à reprendre : le régulateur lit la petite vitesse ; le régler à l'étage d'après (la machine ignore le régulateur en petite vitesse), sinon un module.
2. **Un module de même nom remplace une chaîne**, à **contrat égal** (au moins les mêmes sorties ; il peut lire davantage et avoir ses propres channels). C'est la réécriture type → machine, étendue.

**Inverseur (tranché)** : channel de l'étage 2 ; le comportement d'aujourd'hui est gardé par les deux niveaux, par la règle 2 :

| Nom | Minimal | Simulation |
|---|---|---|
| `traction_input` (A) | chaîne : accélérateur = grandeur du stick, inverseur = son signe (`cb_abs` donne les deux) ; inversion immédiate | module : frein d'abord, l'inverseur bascule 400 ms après l'arrêt |
| `traction` (B) | chaîne : roues = accélérateur dans le sens de l'inverseur | module : inertie, boîte, frein moteur |

Deux choix indépendants : **quel niveau tourne** (à l'exécution, conduite directe) et **qui le fournit** (le type, ou la machine qui le réécrit, au build).

**Portée (validée par le propriétaire, 2026-12-11)** : étage 1 = `BOARD` (la carte qui reçoit la télécommande, comme aujourd'hui) ; étages 2 et 3 = `BASE`, dans le contrat du type (toutes les cartes du nœud, une remorque par son coupler). Les channels propres à une machine (ceux d'un module) n'y entrent pas. Reste à trancher : les **noms** (suffixe de l'étage 2, liste des channels du dumper).

**Noms validés (2026-12-11)** : étage 2 = suffixe `_CTRL`, étage 3 = `_BUS`.

| Étage 2, poste de conduite | Étage 3, actionneurs | Remplace |
|---|---|---|
| `ACCEL_CTRL` | `TRACTION_BUS` | `THROTTLE_BUS` et `ESC_SPEED_BUS` |
| `DIRECTION_CTRL` (inverseur) | | nouveau |
| `BRAKE_CTRL` | `BRAKE_BUS` | `BRAKE_BUS` faisait les deux |
| `STEERING_CTRL` | `STEERING_BUS` | `STEERING_BUS` faisait les deux |
| `DUMP_CTRL` | `DUMP_BUS` | `DUMP_BUS` faisait les deux |
| `GEAR_CTRL` (rapport demandé, 0 = automatique) | `GEAR_BUS` (rapport engagé) | `GEAR_CTRL` nouveau (demande du propriétaire) |
| `GEAR_SUB_CTRL` | | `SUBGEAR_BUS` |
| `CRUISE_CTRL` | | `CRUISE_ACTIVE` |
| `LIGHTS_CTRL`, `HAZARDS_CTRL`, `INDICATOR_LEFT_CTRL`, `INDICATOR_RIGHT_CTRL` | (le module feux allume les lampes) | `LIGHTS`, `HAZARDS`, `INDICATOR_*` |
| `HORN_CTRL` | | nouveau |
| `SIM_ENABLE_CTRL` (sélecteur de niveau) | | `DIRECT_DRIVE` (sens inversé) |
| | `ENGINE_RPM_BUS` | `ESC_RPM_BUS` |

La clé reste au module clé + runlevel.

**Layering dans le builder : fait (2026-12-11)** (`chain_layers.py`, 22 tests) : clés `stage` (`input` = traitement A, `machine` = traitement B) et `level` (`minimal` par défaut, ou `sim`) d'un `.cbchain` ; une chaîne sans étape est une recopie. Réécriture par nom : cœur (`core/config/combus/chains/`), type, machine (`machines/`), la plus proche gagne et doit écrire au moins les mêmes channels ; un auteur par channel et par étage ; aucune lecture d'une voisine. Génère `combus_chains.h` : `kInput{Minimal,Sim}Chains`, `kMachine{Minimal,Sim}Chains`, leurs comptes, et `combus_chains_reset(sim)`. **Pas encore utilisé par la boucle principale.** Reste : les channels des trois étages, les chaînes du niveau minimal, le sélecteur `SIM_ENABLE_CTRL` dans `main.cpp`, le retrait de l'ancienne simulation de traction.

**La structure à trois étages tourne (2026-12-11)**, premier temps :
- channels du poste de conduite au catalogue (`channels/cockpit.cb`) : `ACCEL_CTRL`, `DIRECTION_CTRL`, `BRAKE_CTRL`, `STEERING_CTRL`, `DUMP_CTRL`, `SIM_ENABLE_CTRL` ;
- chaînes du dumper : étage `input` (`traction_input`, `brake_input`, `steering_input`, `dump_input`, `sim_switch`), étage `machine` minimal (`traction`, `brake`, `steering`, `dump`) et `sim` (`steering`, `dump` : les rampes des vérins reprises telles quelles) ; processors `cb_sign` / `cb_apply_sign` ;
- `machines/system/chain_runner.cpp` : les deux étages au niveau choisi par `SIM_ENABLE_CTRL` (bouton de l'ancienne conduite directe) ; au démarrage : minimal ;
- **retirées** : la simulation de traction (gaz, traction, boîte), les chaînes sous-vitesse, conduite directe, régulateur ; elles reviendront avec la traction simulée (git). La clé et le runlevel restent en C++ ;
- **sorties renommées (2026-12-11)** : `TRACTION_BUS` (catalogue `channels/traction_bus.cb`) remplace `THROTTLE_BUS` et `ESC_SPEED_BUS`, `ENGINE_RPM_BUS` (`channels/engine_rpm_bus.cb`) remplace `ESC_RPM_BUS`. Les deux sont du `BASE` du type ; `ENGINE_RPM_BUS` n'a pas d'auteur tant que la traction simulée n'existe pas. `DRIVE_STATE_BUS` reste (SYSTEM) : il disparaît avec les processors de boîte ;
- **commandes renommées (2026-12-11)** : tout le poste de conduite est au catalogue, `BASE` du type : `GEAR_CTRL` (nouveau, 0 = automatique), `GEAR_SUB_CTRL` (ex `SUBGEAR_BUS`), `CRUISE_CTRL` (ex `CRUISE_ACTIVE`), `HORN_CTRL` (nouveau, chaîne `horn_input`, lue par l'appareil klaxon), `LIGHTS_CTRL`, `HAZARDS_CTRL`, `INDICATOR_LEFT_CTRL`, `INDICATOR_RIGHT_CTRL`. `DIRECT_DRIVE` et son démarrage forcé (`DIRECT_DRIVE_AT_BOOT`) sont retirés : le minimal est le niveau de départ. Aucune chaîne n'écrit encore les feux, `GEAR_CTRL`, `GEAR_SUB_CTRL` ni `CRUISE_CTRL` ;
- **vue 6 du tableau de bord** (2026-12-11) : elle montre les chaînes qui tournent (`chains_active()`), mais devient chargée. **À reprendre en fin de rework** : l'organiser par étage, niveau (minimal / sim) et thème, avec la norme des layers ;
- **abandonné (2026-12-11)** : le retour des sorties à leur valeur sûre à chaque tour. Chaque chaîne de la machine écrit sa sortie à chaque tour, la perte de la manette remet déjà les entrées au repos, et un reset effacerait la mémoire qu'une chaîne a le droit de lire sur sa propre sortie ;
- **encore à faire** : voir le §5.9 (ordre de mise en production) ; la traction simulée : [WIP Traction](<WIP - Traction.md>).

### 5.9 La pile d'exécution : norme figée (2026-12-12, propriétaire)

**Remplace le modèle des trois étages de channels du §5.8** (étage `*_CTRL`, règle « une chaîne ne lit jamais la sortie d'une voisine ») et affine le §5.7. Décidée au fil d'une discussion du 2026-12-11 au 2026-12-12 ; elle pose le format des `.cbchain` et les règles du builder avant toute nouvelle écriture.

**Vocabulaire**
- **Sous-système** (« organe » dans le texte français) : une fonction de la machine (direction, benne, frein, traction, klaxon, feux). Un fichier `.cbchain` = un sous-système = **une chaîne** avec **un `in` et un `out`**.
- **Pile** : l'ordre d'exécution à chaque boucle, ses éléments sont les **étages**. **Section** : la partie d'une chaîne qui tourne à un étage. **Bloc** : du code C++ qui tient une section à la place d'étapes de processors. **Corps** : l'étage d'une chaîne qui tourne à tous les niveaux (c'est la chaîne `minimal`) ; il s'écrit en tête du fichier, sans clé.
- **Niveau** : `minimal` ou `sim`, choisi par l'interrupteur (`SIM_ENABLE_CTRL`). Le `sim` est celui de la machine si elle en définit un, sinon celui du type.

**La pile, à chaque boucle**

| Étage | Contenu | Niveau |
|---|---|---|
| 0. lecture | photo du « tour d'avant » (voir plus bas) | tous |
| 1. acquisition | la source de commandes et son recadrage par instance, hors chaînes ; écrit `*_STICK` et `*_BTN` | tous |
| 2. corps des chaînes | `steps:` en tête de fichier : recopie, recadrages (`abs`, `scale` du frein) ; les chaînes, puis les blocs | tous |
| 3. traitement | sections `processing` : le traitement avancé des commandes, l'éclatement d'un stick en gaz, frein et sens ; les chaînes, puis les blocs | **`sim` seulement** |
| 4. simulation | sections `simulation` : inertie, boîte, régulateur… ; les chaînes, puis les blocs | **`sim` seulement** |
| après la pile | moteurs, feux, son, lien, tableau de bord : ils lisent le résultat | |

- **`minimal` = le corps seul** : le bus `out` porte déjà la valeur finale (le stick signé est la demande de traction). **`sim` = le corps, puis `processing`, puis `simulation`**, qui relisent le bus `out` et le réécrivent. Plus de chaînes de recopie ni de variantes `minimal` / `sim` d'un même fichier. Un sous-système qui n'a de sens qu'en simulation (boîte automatique) s'écrit `body: none` : ses bus restent à leur valeur sûre en `minimal`.
- **Le sens d'un bus suit le point de lecture** : `TRACTION_BUS` est la copie du stick (corps), puis la demande avec le sens tenu (`processing`), puis la vitesse appliquée aux roues (`simulation`) ; `DIRECTION_BUS` est le signe du stick, puis le sens tenu ; `BRAKE_BUS` est la pédale, puis le plus grand de la pédale et du frein d'inversion.
- La clé et le runlevel restent en C++, avant la pile.

**Format d'un `.cbchain`**

```yaml
chain: traction
in:  THROTTLE_STICK
out: TRACTION_BUS            # signé : le signe est le sens, l'amplitude la demande

requires: [HAS_INPUT_PROC, HAS_REMOTE]   # le corps et, en plus, les `requires` de chaque étage

steps:                       # le corps : le signe du stick sur DIRECTION_BUS ; sans `steps`, une recopie
  - { name: sign, fn: cb_sign_fn, out: DIRECTION_BUS }

processing:                  # `sim` seulement (les clés sont en anglais dans le fichier)
  requires: [HAS_SIM_PROC]
  steps: [...]

simulation:                  # `sim` seulement
  requires: [HAS_SIM_PROC]
  block: traction_update    # ou steps: [...]
```

- Les bus **secondaires** d'une étape (`in:` / `out:` d'une étape) restent permis. Un bloc dit dans sa fiche `@cbblock` les **champs** qu'il lit et écrit ; c'est la chaîne qui lie chaque champ à un bus (`reads: { champ: BUS, autre: BUS }`, `writes: { résultat: BUS }`), ce qui montre dans le fichier ce que le bloc traite et le laisse travailler sur n'importe quel bus. Le builder vérifie que chaque champ est lié une fois, qu'aucun autre ne l'est, et que le `out` de la chaîne est un bus écrit.
- **Surcharge par origine** (cœur < type < machine, la plus proche gagne) : l'identité d'une pièce est **(nom, étage)**. Un fichier de la machine peut ne contenir que sa section `simulation` : elle remplace celle du type. Une section que le type n'a pas est ajoutée. La remplaçante garde le même `out` et écrit au moins les mêmes bus secondaires.

**Règles de lecture, vérifiées par le builder**
1. **Le fil de la chaîne est lu en direct** : son `in`, son `out` et les bus secondaires qu'elle écrit (étape, bloc), à tous ses étages, au point de la pile où l'unité tourne. Le sens d'un bus dépend donc du point de lecture : la demande après le traitement, la valeur appliquée après la simulation.
2. **Tout autre bus** (écrit par une autre chaîne, ou entrée) est lu dans **l'instantané** : sa valeur finale du tour précédent, livrée par l'étage 0 (le runner copie **toutes** les valeurs en tête de boucle, avant que rien ne tourne). Une relecture faite par chaque unité au début de sa propre exécution ne convient pas : l'ordre entre unités d'un même étage n'est pas défini, elle verrait tantôt la valeur d'avant, tantôt la valeur déjà réécrite. Les entrées écrites par du code C++ avant l'instantané ne prennent aucun retard. Les chaînes se parlent donc avec **une boucle de retard par maillon** et l'ordre dans lequel elles tournent ne compte pas. Les mêmes règles valent pour un bloc.
3. **Un bus a un seul auteur** : la chaîne dont il est le `out`, ou un bus secondaire de cette chaîne (étape, bloc). Elle l'écrit à plusieurs étages, dans l'ordre défini de ses sections. Deux chaînes ne peuvent pas écrire le même bus ; deux sources qui pèsent sur un bus passent par une chaîne qui les combine (comme les contributeurs du failsafe). L'`in` d'une chaîne est une entrée ou son propre bus.
4. **Ce qui lit hors de la pile passe après elle** : l'envoi sur le lien part en tête de boucle ; le tableau de bord lit la photo, pas le bus en cours.
5. **Reset** : tant que la machine n'est pas en `RUNNING`, les états de `processing` et de `simulation` (et des blocs) sont remis à zéro à chaque tour (`combus_simulation_reset()`), et à l'entrée du niveau `sim`. Un régulateur, un sens tenu ou un rapport engagé ne survit pas à une coupure. Le corps n'y est pas : ses états sont des détecteurs de front (bouton de bascule), qu'un reset à chaque tour casserait. Hors `RUNNING`, une rampe de simulation reste donc au neutre, alors qu'en `minimal` le bus suit le stick (les pilotes sont coupés).
6. **Échange entre deux blocs d'un même étage** : un bus ordinaire, lu dans l'instantané par le lecteur ; rien de plus à construire.

**Conséquences sur les channels**
- **Fait (2026-12-12)** : disparus `ACCEL_CTRL` et `DIRECTION_CTRL` (fusionnés dans `TRACTION_BUS`, signé), `BRAKE_CTRL`, `STEERING_CTRL`, `DUMP_CTRL`. Les bus finaux prennent le suffixe `_BUS` : `HORN_BUS` (ex `HORN_CTRL`), `LIGHTS_BUS`, `HAZARDS_BUS`, `INDICATOR_LEFT_BUS`, `INDICATOR_RIGHT_BUS`.
- Restent, parce qu'ils relient deux sous-systèmes (`channels/cockpit.cb`) : la vitesse tenue du régulateur (`CRUISE_CTRL`, analogique centré : 0 = coupé), le rapport choisi (`GEAR_CTRL`), la sous-vitesse (`GEAR_SUB_CTRL`), l'interrupteur (`SIM_ENABLE_CTRL`) ; et le régime (`ENGINE_RPM_BUS`), le rapport engagé (`GEAR_BUS`), écrits par le bloc de traction.
- **À fixer** : la portée des demandes entre sous-systèmes. Elles sont `BASE` pour l'instant (comme avant) ; elles n'ont pas à partir sur le fil.

**Ordre de mise en production, état au 2026-12-12**
1. Fait : parseur du nouveau `.cbchain` (le corps en tête de fichier, `body: none`, les étages `processing` et `simulation`, `in` / `out` uniques).
2. Fait : layering par (nom, étage), génération par étage, un seul auteur par bus, règles de lecture 1 à 3 ; faites avec la fiche `@cbblock` pour les blocs (2026-12-12).
3. Fait : étage 0 (photo de **toutes** les valeurs, prise en tête de boucle), reset de `processing` et `simulation` hors `RUNNING`, `minimal` = le corps seul (`chain_runner`).
4. Fait : migration du dumper (onze fichiers deviennent six : `steering`, `dump`, `brake`, `traction`, `horn`, `sim_switch`) et nettoyage des channels. **À faire** : essai sur le camion.
5. Fait (2026-12-12) : la fiche `@cbblock` (`/// @cbblock fn cfg= state= io=`, puis `@reads` et `@writes` : les **champs** de la struct `io` du bloc, chacun un `int32_t`, sans bus), la section `block: fn` (+ `cfg:`) d'un `.cbchain`, `CbBlock` et `proc_block_step()` dans le runner (les chaînes d'un étage tournent avant ses blocs), les blocs lus dans `blocks/` du type ou de la machine. Le premier est le squelette de traction (`dumper_truck/blocks/traction.{h,cpp}`, une recopie).
6. À faire : le bloc de traction lui-même : [WIP Traction bloc](<WIP - Traction bloc.md>) ; les blocs ne figurent pas encore dans la vue 6 du tableau de bord (seul leur nombre est exposé).

**À reprendre en fin de rework : les drapeaux `HAS_INPUT_PROC` et `HAS_SIM_PROC`** (relevé du 2026-12-12, décidé avec le propriétaire). Ils servent : 6 sections du dumper les demandent, `KEY_ACTIVE` et `DRIVE_STATE_BUS` aussi, plus une garde C++ chacun (`proc_config.cpp:19`, `chain_runner.cpp:49`). Mais ils ne changent rien aujourd'hui : partout où le dumper tourne, les deux sont définis avec `HAS_REMOTE`, sur la carte principale.
- **`HAS_INPUT_PROC` disparaît** : si les processors d'entrée sont définis, c'est que la machine en a besoin, il n'y a rien à borner.
- **`HAS_SIM_PROC` devient un interrupteur du builder**, pas un `requires:` écrit à chaque section : défini, le builder génère les sections `simulation` ; absent, il ne génère que le traitement (un petit matériel qui ne compile que les processors de base).
- Une section tourne là où son bus `out` est produit (la carte principale) et là où les channels qu'elle lit existent (le builder déduit `HAS_REMOTE` des entrées) ; `DRIVE_STATE_BUS` (personne ne l'écrit) part avec les processors de boîte.
- On garde `HAS_REMOTE`, `HAS_REMOTE_PS4`, `HAS_IGNIT_KEY` et la famille failsafe : ils décrivent du matériel ou un bloc réel.

**Le dumper en trois étages (2026-12-13), état final**
- `traction` : le corps recopie le stick signé sur `TRACTION_BUS` et `cb_sign_fn` écrit le sens du stick sur `DIRECTION_BUS` ; en `simulation`, le bloc `traction_update` (`dumper_truck/blocks/`) coupe la demande par le frein (`demande × (max − frein) / max`) et écrit **la direction que prennent les roues** sur `DIRECTION_BUS` (les bus sont liés dans `brake.cbchain` et `traction.cbchain`, non dans les fiches des blocs) (bande d'arrêt `stopBand`). Plus d'étage `processing`, et aucune logique de sens dans `traction`.
- `brake` : le corps est la pédale (`abs`, `scale`) ; en `processing`, le bloc **`cb_rev_stick_brake_update`** (cœur, `processors/blocks/`) prend le plus grand de la pédale et du frein d'inversion : le stick de gaz tiré contre `DIRECTION_BUS`, tenu en plein une fois la machine arrêtée, jusqu'au retour du stick au neutre (plus de délai). Le sens d'où elle vient est la mémoire du bloc (le bus dit 0 à l'arrêt). Un stick tiré à l'extrême (`emergencyAt`, 90 % par défaut) est un frein d'urgence : frein plein même si on relâche un peu. Le bloc ne touche jamais la demande, seulement le frein.
- **`DIRECTION_BUS` est honnête** : la direction réelle, −1 / 0 / +1, écrite à la fin de la chaîne `traction` (le corps sans simulation, `traction_update` avec). Les autres valeurs sont réservées ; les lecteurs lisent le **signe**. Une autre commande pourra s'y greffer plus tard, mais un bus de demande à part (comme `GEAR_CTRL`) garde le bus plus honnête.
- Processors : `cb_max_of_two_fn` est créé (primitive math, sans emploi encore : le régulateur le prendra), `cb_apply_sign_fn` retiré. Les deux processors essayés pour le sens tenu (`cb_reverse_after_stop_fn`, `cb_opposed_to_in_fn`) n'ont pas été gardés : une logique à usage unique est un **bloc**, pas un processor.
- **Règle** (README des processors, « Processor, Block or Module ») : processor = primitive générique ; bloc = logique d'un étage de chaîne faite pour un usage, avec son état et ses bus déclarés (`@cbblock`) ; module = service de l'environnement (son, feux, source de commandes). Un nom dit ce que fait la chose à sa lecture.

### 5.10 La lecture entre chaînes : l'instantané (décidé le 2026-12-15, propriétaire)

**Règle.** Elle est écrite aux règles de lecture du §5.9 : le **fil** d'une chaîne (son `in`, son `out`, ses bus secondaires) est lu en direct, tout autre bus dans l'instantané du début de boucle. Cette section en garde les raisons et les conséquences.

**Pourquoi.** Une règle d'ordre entre unités d'un même étage serait très contraignante, et l'ordre d'exécution des chaînes d'un étage (trié par nom) est arbitraire : il ne doit pas changer les valeurs lues. Les lectures qui remontent la pile (un résultat d'un étage tardif lu par un étage plus tôt, comme la direction lue par le frein) exigent de toute façon une boucle de retard, comme tout asservissement.

**Dans le code.**
- Le builder déduit, pour chaque chaîne, son fil (`chains.own_buses`) ; tout autre bus lu par une étape ou un bloc est marqué lu dans l'instantané (`.inPrev = true` dans le code généré). Il vérifie « un bus, un auteur » et que l'`in` d'une chaîne est une entrée ou son propre bus (`chain_layers._check_authors`). Le lanceur et l'instantané n'ont pas de changement. Les chaînes écrites à la main (failsafe, chaînes d'entrée) tournent sans instantané et lisent en direct.
- Dans la dumper, `gear.cbchain` a `in: GEAR_BUS`, et `traction` lit `BRAKE_BUS` (écrit par `brake`) dans l'instantané : une boucle de plus de la pédale aux roues.
- **Le prix, assumé** : n boucles (le propriétaire compte 20 ms) × le nombre de maillons en série. C'est la contrepartie d'un système non ordonné.

**Revue des processeurs sous cette règle (2026-12-15, lecture du code).**
- *Sans effet* : `cb_abs`, `cb_center`, `cb_scale`, `cb_sign`, `cb_reset`, `cb_out`, `cb_runlevel_hold`, `cb_dir`, `cb_sym_ramp` (ils ne lisent que le fil).
- *Lecteurs d'un bouton ou d'un drapeau avec état local* (`cb_btn_*`, `cb_runlevel_fn` et `_once_fn`, `cb_bypass`, `cb_delay`, `cb_or`) : aucun retard si la source est une entrée C++ ; une boucle de plus si c'est une chaîne. Leurs temps sont des fenêtres (`now - début`), donc indépendants de la cadence.
- *Rangés en `.cbpro.bak`* (2026-12-15, propriétaire) : `cb_brake`, `cb_cruise` et, dans `modules/gear/`, `cb_gear` et `gear_fsm` (fichiers `.h` et `.cpp` renommés `*.cbpro.bak`, retirés du build, leurs tests retirés de `test_processors`). Ils se parlent par pointeurs partagés (`dynCfg`, `dynRampCfg->extBrakeSteps`, `rampState->currentPos`), la dépendance d'ordre que la règle supprime ; aucun n'avait d'usage. Ils ne sont plus disponibles pour une chaîne, et restent comme exemples à réécrire en blocs le jour où on en a besoin (régulateur, régime). `gear_struct.h` (structures et préréglages de boîte, utilisés par le son) reste en place.
- *Restent disponibles* : `cb_uni_ramp` et `cb_sym_ramp` (elles ne lisent que le fil tant que personne n'écrit leur `dynCfg`), `cb_dir` (observateur, sans usage depuis la disparition de l'ancien canal d'état de conduite).
- `cb_or` (« consommer et garder » : il lit le bus d'un contributeur puis le réécrit) **n'a pas de problème de principe** : le bus de son `in` et `out` est un bus secondaire de la chaîne, donc son fil, lu en direct. Ce bus a deux écrivains, la source en C++ (avant la chaîne : le système tourne en tête de boucle) et la chaîne, mais la règle « un bus, un auteur » ne compte que les chaînes. Le seul obstacle à un failsafe en `.cbchain` est l'amorce du fil (`cb_reset` met la valeur à zéro, sans `in`).
- Blocs : leurs lectures de retour (direction, rapport, vitesse) sont inchangées ; la seule qui change est celle de `BRAKE_BUS` par `traction_update`.

**Idée ouverte (3, si le besoin se fait sentir)** : une fréquence de mise à jour par chaîne ou par étage (`every: 50ms`). Une chaîne lente ne réécrit pas sa sortie entre deux passages (le bus garde sa valeur) ; l'âge d'une lecture devient la période de son écrivain. Les entrées, la sécurité et les détecteurs de front restent rapides ; à auditer d'abord : les processeurs qui avancent d'un pas par appel (`cb_sym_ramp`).

<!-- EOF WIP - ComBus processors.md -->
