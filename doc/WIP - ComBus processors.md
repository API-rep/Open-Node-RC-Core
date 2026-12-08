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

Côté channels, la règle est décrite dans `doc/configuration/cb_syntax.md` (champ `value` : valeur sûre = neutre) et `src/core/system/failsafe/README.md` (la perte d'un lien est un fait, la chaîne décide de la sévérité). Côté traitement, elle impose :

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
- **sortir de `HALT` demande un redémarrage** (à mettre en œuvre en S3) : aujourd'hui `HALT` se quitte par un front de clé après la retombée de la faute, ou par le front de la chaîne douce (qui, sautée par le *claim* de la chaîne dure, voit son front à la retombée et écrit `IDLE`) ; avec un `HALT` verrouillé jusqu'au redémarrage, ces deux sorties disparaissent.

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

## 3. Premier pas fait (recadrage du 2026-10-25)

| Flag | Chaîne | Code | Channels produits |
|---|---|---|---|
| `HAS_INPUT_PROC` | `inputChain` (boutons vers états, runlevel) | `volvo_A60H_bruder/combus/processors/input/proc_config.cpp` (était sous `IS_MAINBOARD`) | `KEY_ACTIVE` (avec `HAS_IGNIT_KEY`), `DIRECT_DRIVE`, `CRUISE_ACTIVE` — `dumper_truck/processors/input.cb`, thème `input` |
| `HAS_SIM_PROC` | `simChain` (régime, traction, état de conduite) | `volvo_A60H_bruder/combus/processors/sim/proc_config.cpp` (était sous `IS_MAINBOARD`) | `ESC_SPEED_BUS`, `DRIVE_STATE_BUS`, `ESC_RPM_BUS` — `dumper_truck/processors/traction.cb`, `throttle.cb`, thème `sim` (nouveau) |

Les deux flags sont posés sur la carte mère de la Volvo et du nœud d'essai. Le lien « remote envoie l'intention, la machine calcule l'état » a été acté en même temps : `KEY_BTN`, `DIRECT_DRIVE_BTN` et `CRUISE_TOGGLE_BTN` sont des commandes `BASE downlink`.

## 4. Questions ouvertes

- **Passage de `millis()` à zéro (49,7 jours), deux défauts** relevés à l'audit du 2026-11-17, reportés à ce chantier (décision du propriétaire) : une échéance absolue `now + durée` comparée par `<` / `>=`.
  - `cb_brake.cpp:89-96` (`holdUntilMs`, `reverseHoldMs` 400 ms) : si la fenêtre chevauche le passage, le frein reste à fond 49,7 jours.
  - `cb_gear.cpp:285-291` (`dampEndMs`, `upshiftDampMs` 500 ms) : l'accélération reste gelée ; en plus, 0 sert de marqueur « pas de fenêtre ».
  - Correctif proposé : `(int32_t)(now - deadline) >= 0` (la forme de `combus_pairing`), un booléen de fenêtre active dans `cb_gear`, un test Unity à cheval sur le passage. Le protocole, lui, est sain.

- Format du paquet (`.cbchain`) : contenu (YAML qui décrit la chaîne, ou YAML qui pointe vers le C++ des processors), place des `.cb` inclus. Champs déjà décidés : `stage` et, pour l'étage `source`, `source` (§2.9).
- Ce qui est généré à partir du paquet (tableaux `CbProc` / `CbChain`, aujourd'hui écrits à la main dans `proc_config.cpp` et les `*_config.h`), et ce qui reste du C++ écrit à la main (les fonctions des processors).
- Comment se déclare une redéfinition de configuration seule (nom du traitement type, champs remplaçables).
- Liste des thèmes qui ont des chaînes, et nom de leurs flags ; place de la chaîne du runlevel, aujourd'hui dans les chaînes d'entrée (piste : l'étage système, §2.10).
- **Retrait de `layerOk()`** (identité des écritures, `combus_access.cpp`), décidé au link rework (2026-12-05) : gardée pour le merge, elle ne refuse rien dans une configuration valide (le code de la carte écrit en `BOARD`, les liens n'écrivent que leur vue ou leur table). Deux préalables à son retrait : un contrôle du builder (une table de lien qui n'est pas une source ne vise jamais un `BOARD`) ; et la portée du lien à la place de l'identité pour savoir si un lien va vers un autre nœud, **réglé** par le chantier ComBus directions (2026-12-06) : l'indicateur `interNode` de `combus_frame.cpp` est retiré avec le chemin sans table entre nœuds.
- **Restes du chemin sans table entre nœuds** (ComBus directions, 2026-12-06) : depuis que tout lien entre nœuds a sa table, ces morceaux ne servent plus : la taille de trame de la vue `BASE` (`combus_tx.cpp`, `case ChanLayer::BASE`), le comptage `INTER_NODE` de `wireCounts()` (`combus_link_setup.cpp`), l'attente du MD5 `BASE` dans `combus_link_start()`, la génération de `combus_base_md5.h` et des constantes `kCombusBaseStable*`. À retirer avec les protocoles, preuve à part.
- **Le verrou `HALT` dans l'étage système** (§2.10) : un processeur avec un état `{ latched }`, mais il doit voir `HALT` avant qu'on puisse l'écraser. Le `HALT` écrit par le `default` de `main.cpp` arrive dans `RUNLEVEL` au cycle suivant ; placé après les chaînes de la machine, le verrou arrive trop tard (sur un front de `KEY_ACTIVE`, `runlevel` a déjà écrit `STARTING` par-dessus). Deux pistes : le processeur a deux points d'appel (il observe en tête de boucle, il impose après les chaînes) ; ou l'automate de `main.cpp` garde le verrou avec son `lastRunLevel`, vérifié avant le `switch` (sinon `STARTING` réveille les moteurs un cycle).
- Fichier mort à nettoyer : `volvo_A60H_bruder/combus/processors/runlevel/runlevel_procs.h` n'est inclus nulle part (remplacé par `input/runlevel_config.h`).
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
