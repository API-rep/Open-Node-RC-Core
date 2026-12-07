# Common channels

Statut : **règles validées (2026-12-07)** (document `WIP`), ouvert le 2026-12-07 sur la branche `common-channels-rework`. Aucun code n'est écrit. Premier chantier de l'ordre du [WIP Master](<WIP - Master.md>) §2 ; reprend le §2.8 du [WIP ComBus processors](<WIP - ComBus processors.md>), qui garde les paquets de processors.
Public : le propriétaire et les sessions de travail sur le ComBus Builder.
Plan : §1 objectif, §2 vocabulaire, §3 règles, §4 résultat attendu, §5 étapes et preuves, §6 décisions du propriétaire, §7 questions ouvertes.

## 1. Objectif

Un même channel `BASE` est aujourd'hui écrit à chaque endroit qui l'emploie : le profil du type, le coupler, le type de la remorque. L'idée est née avec les couplers : des bus identiques déclarés des deux côtés. `TEST_BRAKE_BUS` est écrit trois fois (tracteur, remorque, coupler), avec un thème différent dans la remorque.

On les écrit **une fois**, dans un catalogue de **modèles** du cœur. Un type de machine et un coupler **choisissent** des modèles, comme un `#include` : ils ne redéfinissent rien. Le `BASE` devient une convention de channels machine, et un nom a un seul type, par construction.

## 2. Vocabulaire

| Mot | Sens |
|---|---|
| modèle | la définition complète d'un channel `BASE` (un fichier `.cb` du catalogue), validée |
| catalogue | le dossier du cœur qui contient les modèles ; lu à part, comme les couplers : il n'entre jamais dans la découverte |
| choisir | écrire le nom d'un modèle dans le `.mtype` d'un type, ou dans le descripteur d'un coupler |
| `.cb` | une **définition complète** (un modèle, un `SYSTEM`, un `BOARD`, un candidat local) |
| `.mtype` | le contrat d'un type : ses couplers supportés et, désormais, les modèles qu'il choisit (`base`) |

## 3. Règles

Chaque règle : une phrase, un exemple, la preuve prévue.

**C1. Un modèle est la définition complète d'un channel `BASE`, dans le catalogue.** Il fixe le nom, le type, la valeur sûre, `zeroAt`, le thème et le libellé. Le catalogue est lu à part : seuls les modèles choisis entrent dans un nœud.
Exemple : `BRAKE_BUS` est écrit une fois (analogique, valeur sûre `0`, thème `core`).
Preuve : pytest ; un modèle non choisi n'est pas dans les fichiers générés.

**C2. Le catalogue ne contient que des `BASE` validés.** Pas de `candidate`, pas de `requires`, pas de direction : une direction s'écrit à l'usage, dans un coupler. Un id est unique dans le catalogue.
Exemple : un modèle avec `nodeDirection:` est refusé.
Preuve : pytest, un test par champ refusé.

**C3. Un channel `BASE` est un modèle, ou un candidat local.** Un `.cb` hors catalogue qui déclare `scope: BASE` est refusé, sauf avec `candidate: true` (le mécanisme `_NEXT` actuel). On ne ferme pas la porte au candidat, on ne l'encourage pas : un candidat validé devient un modèle.
Exemple : un `BASE` sans `candidate` dans `machines/dumper_truck/` : refusé, avec le nom du catalogue.
Preuve : pytest.

**C4. Un type choisit ses modèles dans son `.mtype`.** Une section `base` liste les noms ; un nom inconnu, ou écrit deux fois, est refusé. Le `.mtype` choisit, il ne définit rien. Une entrée est un nom, ou `{ id: NOM, … }` quand elle porte un paramètre (refusé dans un type : un type n'en a pas).
Exemple :
```yaml
base:
  - BRAKE_BUS
  - THROTTLE_BUS
```
Preuve : pytest ; la Volvo génère les mêmes fichiers qu'avant (§4).

**C5. Un coupler choisit ses modèles dans son descripteur, avec `nodeDirection`.** Chaque entrée nomme un modèle et dit ce qui voyage, vu de la prise. `nodeDirection` est obligatoire. Un coupler ne choisit **que des `BASE`**, ses channels de lien. Ses channels **locaux** (`BOARD`, ou `SYSTEM` venant d'une autre carte du nœud, préfixés du nom du coupler et sous `requires` du drapeau de leur côté) restent des définitions complètes, des `.cb` de son dossier : ils ne sont jamais `BASE`.
Exemple :
```yaml
base:
  - { id: TEST_BRAKE_BUS, nodeDirection: uplink }
  - { id: TEST_TILT_ANGLE, nodeDirection: downlink }
```
Preuve : pytest ; les liens générés sont identiques (flux, MD5 aux jetons près).

**C6. Le `BASE` d'un nœud est son `.mtype` plus les couplers qui y sont instanciés.** Il réunit les modèles du `base` du type et ceux des couplers dont le nœud porte le drapeau (`HAS_COUPLER_SOCKET_<NOM>`, `HAS_COUPLER_PLUG_<NOM>`), fusionnés par nom : un modèle choisi par le type et par un coupler est un seul channel, qui prend la direction du coupler. Un coupler seulement **supporté** par le `.mtype` (son contrat avec la télécommande), sans être instancié, n'ajoute rien. Les extensions prennent ceux de la carte mère (R11 de ComBus directions).
Exemple : un tracteur sans coupler n'a pas `TEST_TILT_ANGLE` ; avec `HAS_COUPLER_SOCKET_TEST_COUPLER`, il l'a, sur toutes ses cartes.
Preuve : pytest ; les tests existants `test_a_supported_coupler_adds_nothing_without_it` et ceux de l'héritage des extensions, inchangés.

**C7. L'usage ne redéfinit rien du modèle.** Un choix qui écrit `type`, `value`, `zeroAt`, `theme` ou `infoName` est refusé. Les contrôles « même type, même valeur, même `zeroAt` » entre un type et un coupler deviennent vrais par construction.
Preuve : pytest, un test par champ.

**C8. Un nom du catalogue ne se redéclare pas ailleurs.** Un `.cb` qui déclare l'id d'un modèle est refusé, avec un message qui nomme le modèle.
Preuve : pytest.

**C9. Les extensions et la télécommande restent comme elles sont.** Les extensions prennent les couplers de la carte mère ; la télécommande a ses entrées. Seule change l'origine de la définition.
Preuve : la suite existante, inchangée.

**C10. Un modèle ne change plus sans casser ses usages.** Modifier un modèle change les MD5 de tous les types et couplers qui le choisissent : c'est un changement cassant, à écrire comme tel dans le journal du build et dans la doc.

**C11. `requireComBus` n'est pas dans ce chantier.** Un processor qui déclare les `BASE` dont il a besoin, vérifiés par le builder, relève du rework des processors (ordre 2), qui a besoin du format des paquets `.cbproc`. Les processors de base du type et leurs surcouches de même nom suivent le §2.3 du WIP des processors. Ce chantier prépare seulement le terrain : un catalogue des noms disponibles.

## 4. Résultat attendu

- `core/config/machines/dumper_truck/combus/*.cb` (6 `BASE`) et la part `BASE` de `light/light.cb` (4) deviennent des modèles ; le `.mtype` du dumper les liste.
- Les coupler `.cb` gardent leurs canaux locaux (`BOARD`, `SYSTEM` sous `requires`) ; leurs `BASE` passent par le descripteur.
- Le code généré de la Volvo et des types d'essai est identique : même ordre des identifiants, mêmes MD5. Seule exception attendue : la remorque d'essai, dont `TEST_BRAKE_BUS` prend le thème du modèle (ses identifiants et MD5 changent, sans effet hors des tests).
- Un channel propre à un seul type (`DUMP_BUS`) est un modèle comme les autres.

## 5. Étapes et preuves

Méthode : [ia-guidelines.md](ia-guidelines.md) §3.7. Un commit par intention, sur feu vert seulement.

| Étape | Contenu | Preuve |
|---|---|---|
| K0 | Catalogue vide et lecture à part | pytest |
| K1 | `base` du `.mtype`, descripteur de coupler, règles C1 à C8 | pytest : chaque règle un test, qui échoue d'abord ; mutants |
| K2 | Migration du dumper et des types d'essai | en-têtes générés identiques (sauf la remorque), 10 compilations |
| K3 | Monkey étendu aux choix de modèles (noms inconnus, doubles, champs redéfinis) | monkey, 6000 graines |
| K4 | Doc : `cb_syntax.md`, README du builder, `channel_directions.md` | relecture |

## 6. Décisions du propriétaire (2026-12-07)

- Portée : **`BASE` seulement** pour les modèles. `SYSTEM` et `BOARD` sont créés par l'appel des modules et processors (global au nœud, ou propre à la carte), comme aujourd'hui.
- Le modèle fixe six champs ; l'usage n'ajoute que la direction, dans un coupler.
- Un `BASE` candidat n'est pas fermé, mais pas encouragé : le modèle est le candidat validé.
- Un channel propre à un seul type est un modèle.
- Le choix des modèles se fait dans le `.mtype` (`base`), pas dans des `.cb` : on ne confond pas la définition complète et le choix.
- Dépendances : seul `requireComBus` est utile pour l'instant, et il appartient au rework des processors.
- **Le nom de la section est `base`** (Q3, tranché le 2026-12-07) : `base_def` laissait croire à une définition, et `channels:` est déjà le mot des `.cb`. Une entrée est un nom, ou `{ id: NOM, nodeDirection: … }` dans un coupler ; une liste (et non un dictionnaire) permet de refuser un nom écrit deux fois.
- Le catalogue est `src/core/config/channels/` (Q1, validé).
- Un coupler a son descripteur `<nom>.coupler`, avec la section `base` (Q2, validé) ; il ne choisit que des `BASE`, et le `BASE` d'un nœud est son `.mtype` plus les couplers instanciés (C5, C6).

## 7. Questions ouvertes

- **Q4. Les channels critiques** (`FAILSAFE_*`, `RUNLEVEL`) : ils sont `SYSTEM`, donc hors catalogue ; la proposition « un `critical` ne peut pas être candidat » ne concerne donc plus ce chantier.
- **Q5. Thème `sound`** à ajouter quand les modules son reviendront.

## 8. Avancement (2026-12-07)

| Étape | État | Preuve |
|---|---|---|
| K0, K1 | fait | `catalogue.py`, `base:` du `.mtype` et du `.coupler`, règles C1 à C8 : `test_catalogue.py` (43 tests), 17 mutants dont 1 équivalent |
| K2 | fait | le dumper (10 `BASE`) et les types d'essai passent au catalogue ; **les en-têtes générés de la Volvo, de la télécommande, du banc et des types d'essai sont identiques**, sauf la remorque d'essai (thème de `TEST_BRAKE_BUS`, ordre de deux identifiants) |
| K3 | fait | C3 appliquée (4 mutants tués) ; monkey du catalogue (noms inconnus, doubles, champs redéfinis, modèles invalides, direction oubliée, `BASE` écrit hors catalogue) |
| K4 | fait | `cb_syntax.md`, README du builder, README des familles de machines |
| Validation | **interne faite** | pytest (1608), 10 compilations, mutants, monkey, 6 suites Unity sur COM4 (103, 102, 3, 4, 20, 34 tests) et banc à deux cartes (53/53) : verts le 2026-12-07. Reste la revue externe |
