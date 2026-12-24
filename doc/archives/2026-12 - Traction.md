# Archive — Traction simulée et chaîne de simulation (branche `traction-rework`)

Document **figé** : il n'est plus tenu à jour. Il garde ce qu'une session neuve doit savoir du chantier sans relire ses conversations. Il réunit deux WIP : *Traction* (mené sur la branche) et *Simulation chain* (ouvert le 2026-10-29, dont les étapes ont été faites par la norme des processors et par ce chantier). La doc est dans le projet, en anglais : [module traction](../../src/core/system/modules/traction/README.md), [modules](../../src/core/system/modules/README.md), [processors et blocs](../../src/core/system/combus/processors/README.md), [chaînes de traitement](../processing_chains.md). L'historique détaillé est dans git (`git log main..test/traction-rework-2026-12-24`, 11 commits).

Archivé le 2026-12-24. État : tout est commité et poussé, la validation interne est verte (§4), le propriétaire a validé le comportement sur le camion. Point de test : le tag annoté `test/traction-rework-2026-12-24`. Branche ouverte le 2026-12-19 depuis `main` (le WIP Traction existait depuis le 2026-12-11).

---

## 1. Ce que le chantier a livré

**Le module traction du cœur** (`core/system/modules/traction/`), réutilisable par tout type de machine :
- quatre blocs, un par chaîne, chacun seul auteur de son bus : `engine` (la boîte, le régime, la charge), `traction` (les roues), `cruise` (le régulateur), `subgear` (les sous-vitesses) ;
- un modèle partagé, `drivetrain.h` : des fonctions pures (le régime dans un rapport, le couple à un régime, le convertisseur, le rapport voulu), appelées par les blocs, jamais par une chaîne ;
- les chaînes du module sont des modèles `protected: chain` ; une machine en donne une copie qui ne change que la config ;
- les flags : `HAS_SIM_TRACTION` (le module : `traction` et `engine`), `HAS_SIM_CRUISE`, `HAS_SIM_SUBGEAR`. Une partie absente n'écrit rien : son bus reste à sa valeur sûre ;
- les données d'une machine hors du code : `enum class Drivetrain { VOLVO_A60H }` et les presets dans `core/config/drivetrain/` (moteur `volvo_d16.h`, boîte `allison_6630.h`, la table `drivetrains.cpp` avec les sous-vitesses).

**La traction de la Volvo A60H** : le moteur D16 (régime, couple, charge `ENGINE_LOAD_BUS`), la boîte Allison automatique (6 avant, 2 arrière plafonnés à 55 %), la boîte à la main sur les flèches (un levier qui décide, protégé aux extrêmes), le convertisseur, le frein moteur, les sous-vitesses sur le modèle du dumper (le stick étalé sous le plafond), le régulateur sur CARRÉ (HAUT et BAS en SET+ / SET−). Le contrat avec le son est dans le README du module.

**Le frein** :
- le frein d'inversion hybride décide sur la **vitesse** (sous `manoeuvreUpTo`, pas de neutre), plus sur le rapport ;
- il sort du module : un modèle de chaîne du cœur, `core/config/combus/chains/brake.cbchain` (flag `HAS_SIM_BRAKE`) ;
- la pédale de la dumper passe par une **courbe** : nouveau processor `cb_expo_fn` (`processors/math/`), la courbe des radios RC, signée, bouts en place.

**La chaîne de simulation** (le WIP *Simulation chain*) : ses étapes sont faites.
- SC1, le pipeline signé : par la norme des processors.
- SC2, entrées et sorties séparées : chaque `*_STICK` a son `*_BUS` ; `steering` et `dump` réécrites (la rampe au niveau `sim`) ; la pédale sur `BRAKE_STICK`.
- SC3 : `GEAR_BUS` vaut 0 sans rapport (pas `zeroAt: neutral`, décision du propriétaire) ; `GEAR_SUB_CTRL` à 0 hors du mode.
- SC4, les défauts par couche et le remplacement par la machine : par la norme des processors (couches, `protected:`, un bus un auteur).
- SC5, la valeur sûre = le zéro logique, **codée dans le builder** : `zeroAt: neutral` déclare `CbusNeutral`, `zeroAt: start` déclare 0 (un nombre ou une énumération qui vaut 0) ; tout autre cas est une erreur, la liste vivante disparaît. `RUNLEVEL` est à son zéro (`IDLE` = 0).
- Les lectures directes du bus passent par les accesseurs (dashboards, moteur des chaînes, `main.cpp`).

**Le ménage** : `DRIVE_STATE_BUS`, `cb_dir`, l'archive `SimDev`, `simulation_struct.h`, `cb_center`, `cb_two_speed`, les processors en `.cbpro.bak` et le shim `motion_presets.h` sont retirés. Un défaut latent corrigé dans le mappeur des sources : l'inversion d'un axe centré.

**Le hook** : `_chain_headers()` liste les en-têtes lus par les chaînes, dont les en-têtes de module qui déclarent un bloc **ou une énumération**.

**Le vocabulaire et la doc** (en anglais simple, modèle : `processing_chains.md`) : processor = brique simple, bloc = brique complexe, module = un groupe de chaînes qui ne marchent pas l'une sans l'autre, avec ses blocs et ses calculs partagés. Nouvelle page des modules ; README des processors restructuré ; READMEs de la clé et du run level réécrits.

## 2. Règles (validées)

Elles sont dans la doc anglaise, chacune à sa place ; cette archive ne les recopie pas :
- ce qui fait un module, sa config, ses parties optionnelles : [modules](../../src/core/system/modules/README.md) ;
- le comportement de chaque bloc, les flags, le drivetrain : [module traction](../../src/core/system/modules/traction/README.md) ;
- processor, bloc ou module ; écrire un processor, écrire un bloc : [processors et blocs](../../src/core/system/combus/processors/README.md) ;
- la valeur sûre et `zeroAt` : [syntaxe `.cb`](../configuration/cb_syntax.md).

## 3. Décisions et pistes écartées

| Écarté | Pourquoi | Remplacé par |
|---|---|---|
| Six rapports en arrière, puis deux rapports plafonnés à 27 % (2026-12-20) | à 27 %, le camion ne montait pas un talus en arrière (le plafond de vitesse est celui de la commande du moteur) | deux rapports, R2 vers 55 % |
| Le manuel « influenceur » (une boîte auto qu'on pousse) | son effet se sentait mal ; le kick-down couvre déjà le couple en côte | un levier qui décide, protégé aux extrêmes (2026-12-21) |
| Le manuel accepté et protégé avec les fenêtres de l'automatique | fenêtres étroites et presque disjointes : les flèches étaient refusées presque partout. Les tests, à 21 % seulement, ne l'avaient pas vu | les limites du moteur à la main, 1000 à 2000 tr/min |
| Le modèle du tracteur agricole pour les sous-vitesses (vitesse tenue d'office) | la vitesse ne faisait que monter ; impossible de ralentir, le stick tiré coupe tout | le modèle du dumper : la vitesse lente à la pédale |
| L3 dans le régulateur (`CRUISE_UPDATE_BTN`) ; la reprise d'une ancienne consigne | appuyer sur le stick le faisait bouger (lu comme un frein) ; une machine qui repart seule à une vieille vitesse | CARRÉ seul ; jamais de reprise |
| Un canal « la machine travaille » lu par la clé, une config vivante de la clé, un délai allongé pour la Volvo | un canal pour un seul cas et un risque d'incohérence avec `RUNLEVEL` ; un front raté laisserait le délai coupé ; ça repousse sans régler | le délai d'inactivité garde son rôle d'homme mort (la VACMA des trains) |
| Le frein du stick renforcé seul, par un second bus d'urgence ou une pédale bornée sous le maximum (2026-12-24) | un bus de plus pour un réglage ; la pédale bornée n'arrêtait plus la machine gaz tenus | la courbe sur la pédale (`cb_expo_fn`, 1000 ‰) et `brakeStep` plus fort |
| `GEAR_BUS` en `zeroAt: neutral` (point mort = 0, arrière = −1, SC3 du WIP Simulation chain) | les rapports arrière sont choisis par le sens des roues ; un rapport 0 dit « pas de poussée » | `GEAR_BUS` à 0 sans rapport |
| Les blocs de la traction dans `dumper_truck/blocks/` | pas réutilisables par un autre type | le module traction du cœur |

Réglages corrigés sur le camion, avec leur raison : le tableau des réglages en fin de WIP Traction (dans git, au tag) et les commentaires des chaînes de la dumper. Les derniers, le 2026-12-24 : roue libre 15 s au lieu de 5 s (`coastStep` 110), frein à fond 0,7 s, la pédale en courbe quadratique, `accelStep` 50, sous-vitesses 20 / 30 / 40 %.

## 4. Validation (2026-12-23 et 2026-12-24)

- pytest : 1957 verts.
- Compilations, 2026-12-24, après le dernier commit de code : les 10 envs firmware, toutes OK.
- Unity sur la carte de test (`e8:6b:ea:f6:ee:50`, COM6), 2026-12-24, après le dernier commit de code : les 8 suites, 458 cas verts (`test_combus_loopback` 103, `test_peer_link` 102, `test_remote_link` 3, `test_one_type` 4, `test_runlevel` 39, `test_remote_source` 37, `test_processors` 81, `test_chains_volvo` 89).
- Mutants (chacun a mordu, puis le code a été restauré) :
  - le hook sans la clause des énumérations : 6 échecs ;
  - la chaîne `subgear` de la dumper sans `HAS_SIM_SUBGEAR` : 2 échecs ; `cruise` sans `HAS_SIM_TRACTION` : 1 échec ;
  - le profil A60H sans sous-vitesses : 6 échecs dans `test_chains_volvo` ;
  - `cb_expo` sans sa partie quadratique : 4 échecs dans `test_processors` ;
  - et, plus tôt sur la branche, un mutant par règle et par correction (le détail dans les messages de commit).
- Les chaînes générées par env sont identiques avant et après le déménagement en module (Volvo et `test_chains_volvo` : 16 ; `test_processors` et `test_runlevel` : 9).
- Camion (`f8:b3:b7:44:81:78`), essais du propriétaire du 2026-12-20 au 2026-12-24 : la boîte auto et à la main, les rapports arrière, les sous-vitesses, le régulateur, le frein hybride, la pédale en courbe, l'accélération. Validé : « nettement mieux, on garde comme ça ».

### 4.1 Pour la revue indépendante

À donner tel quel à l'agent qui fait la revue en bloc ([ia-guidelines](../ia-guidelines.md) §3.7).

- **Point de départ** : `git switch --detach test/traction-rework-2026-12-24`, le dernier commit de la branche avant son merge (la branche est supprimée après le merge). Les commits du chantier : `git log --oneline main..test/traction-rework-2026-12-24` avant le merge, `git log --oneline <merge>^1..test/traction-rework-2026-12-24` après.
- **Revues extérieures déjà faites sur ce chantier** : aucune. Seuls essais extérieurs : ceux du propriétaire sur le camion (§4).
- **Essais internes (Claude), à rejouer** :

  | Essai | Commande | Résultat |
  |---|---|---|
  | pytest | `python -m pytest scripts/combus_builder/tests` | 1957 verts |
  | compilations | les 10 envs firmware (`volvo_A60H_bruder`, `remotes`, `bench_*`, `test_node_mainboard`) | toutes OK |
  | Unity | `pio test -e <suite> --upload-port <port> --test-port <port>`, les 8 suites, sur la carte au strap GPIO 18 ↔ 19 | 458 cas verts |
  | modularité du module | `python -m pytest scripts/combus_builder/tests/test_traction_module.py` | 5 cas verts |

- **Pas rejoué** : le banc à deux cartes (`bench.py`) et le monkey à grande échelle. Le chantier ne touche ni les liens ni la génération des `.cb` ; seul le hook des chaînes change, couvert par pytest et par le monkey des chaînes de pytest (graines par défaut).
- **Pas testé** :
  - une seconde machine qui utilise le module traction (un seul profil, `VOLVO_A60H`) ;
  - le module sans `HAS_SIM_CRUISE` ou sans `HAS_SIM_SUBGEAR` sur une carte : prouvé par la génération et la compilation (`test_traction_module.py`), pas en marche ;
  - la veille automatique sous régulateur (2 min sans entrée touchée) sur le camion ;
  - le module son, qui lira les bus du moteur : il n'existe pas.
- **Où regarder en priorité** :
  - `drivetrain.cpp` : le régime, le couple, le convertisseur, le rapport voulu ;
  - `engine.cpp` : la boîte auto, le manuel et sa protection, la garde après un passage ;
  - `traction.cpp` : la cible, le frein qui coupe la cible, les pas d'inertie et la masse ;
  - `cruise.cpp` : tous les relâchements, le plafond d'une sous-vitesse ;
  - `cb_rev_stick_brake.cpp` : le neutre hybride sur la vitesse ;
  - `cb_expo.cpp` : la courbe, ses bornes, le calcul sur 64 bits ;
  - `scripts/combus_scons_hook.py` : `_chain_headers()` et la lecture des énumérations d'un module.

## 5. Laissé de côté, et où c'est repris

| Sujet | Où |
|---|---|
| Une machine sans clé ne démarre jamais (démarrage au boot, 0 = désactivé pour les délais) | [WIP - Master](<../WIP - Master.md>) §4 |
| Le module comme « link virtuel », la promotion de `BASE` par un module (venu de l'archive des processors, pas traité) | [WIP - Master](<../WIP - Master.md>) §4 |
| La masse vivante (charge, pente, attelage), le vrai variateur en sortie de `TRACTION_BUS`, la rétrogradation automatique en manuel | [module traction](../../src/core/system/modules/traction/README.md), section *Later* |
| Le régulateur et la veille : une alerte avant la coupure, ou une micro-variation qui relance le délai, si le besoin se fait sentir | [WIP - Master](<../WIP - Master.md>) §4 |
| La courbe cubique de `cb_expo` (`power: 3`), si la pédale reste trop sèche | [WIP - Master](<../WIP - Master.md>) §4 |
| Le module son : un moteur audio qui lit les bus du moteur ; le réglage « son » de la télécommande | [deferred_features.md](../deferred_features.md) §7 |
| Les MD5 du `BASE` et du lien de la télécommande ont changé ; le retour d'information vers la télécommande (lecture seule) ; comment le builder sait que ce lien ne porte que les entrées | [WIP - Remote firmware](<../WIP - Remote firmware.md>) |
| La passe en anglais simple : README du failsafe, `chains.md`, `cbchain_syntax.md` ; le titre du README des processors ; « fiche » dans le builder Python | [WIP - Master](<../WIP - Master.md>) §4 |
| Les drapeaux de traitement (`HAS_INPUT_PROC`, `HAS_SIM_PROC`), `HAS_BRAKE_NEUTRAL_HYBRID` | [WIP - Master](<../WIP - Master.md>) §4 (norme de nommage) |
| Revue indépendante en batterie, sur le tag | [WIP - Master](<../WIP - Master.md>) §1 bis |

## 6. Reprendre après ce chantier

- Lire d'abord [WIP - Master](<../WIP - Master.md>) : le chantier suivant est les feux ([WIP - Light rework](<../WIP - Light rework.md>)).
- Les règles de travail : `CLAUDE.md`, puis [ia-guidelines.md](../ia-guidelines.md).
- Les cartes se reconnaissent par leur MAC, jamais par leur port COM : le camion `f8:b3:b7:44:81:78` (aucun test sans demander), la carte de test `e8:6b:ea:f6:ee:50`, la carte d'écho `f8:b3:b7:42:f2:b8`.
