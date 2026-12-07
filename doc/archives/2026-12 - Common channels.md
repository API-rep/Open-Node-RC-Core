# Archive — Common channels (branche `common-channels-rework`)

Document **figé** : il n'est plus tenu à jour. Il garde ce qu'une session neuve doit savoir du chantier sans relire ses conversations. Le concept et la doc sont dans la doc du projet, en anglais ([syntaxe `.cb`](../configuration/cb_syntax.md), [README du builder](../../scripts/combus_builder/README.md), [familles de machines](../../src/core/config/machines/README.md)) ; l'historique détaillé est dans git (`git log main..common-channels-rework`).

Archivé le 2026-12-07. État : tout est commité et poussé, la validation interne est verte ; mergé dans `main` le 2026-12-07 (`--no-ff`), branche supprimée. Point de test : le tag annoté `test/common-channels-2026-12-07`. Ouvert et clos le même jour.

---

## 1. Ce que le chantier a livré

Un channel `BASE` s'écrit **une fois**, comme **modèle** dans le catalogue `src/core/config/channels/`. Un type de machine le choisit dans la section `base` de son `.mtype` ; un coupler le choisit dans son descripteur `<nom>/<nom>.coupler`, avec `nodeDirection`. Le `BASE` d'un nœud est son `.mtype` plus les couplers instanciés. Le code est dans `scripts/combus_builder/catalogue.py` (lecture à part du catalogue, comme les couplers), `parser.py` et `links.py`.

- Le dumper (10 `BASE`) et les types d'essai passent au catalogue. Les en-têtes générés de la Volvo, de la télécommande, du banc et des types d'essai sont **identiques** ; seule la remorque d'essai change (thème de `TEST_BRAKE_BUS`, ordre de deux identifiants).
- Un `.cb` hors catalogue qui déclare `scope: BASE` est refusé, sauf `candidate: true` (C3).

## 2. Règles (validées)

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

## 3. Décisions du propriétaire (2026-12-07)

- Portée : **`BASE` seulement** pour les modèles. `SYSTEM` et `BOARD` sont créés par l'appel des modules et processors (global au nœud, ou propre à la carte), comme aujourd'hui.
- Le modèle fixe six champs ; l'usage n'ajoute que la direction, dans un coupler.
- Un `BASE` candidat n'est pas fermé, mais pas encouragé : le modèle est le candidat validé.
- Un channel propre à un seul type est un modèle.
- Le choix des modèles se fait dans le `.mtype` (`base`), pas dans des `.cb` : on ne confond pas la définition complète et le choix.
- Dépendances : seul `requireComBus` est utile pour l'instant, et il appartient au rework des processors.
- **Le nom de la section est `base`** (Q3, tranché le 2026-12-07) : `base_def` laissait croire à une définition, et `channels:` est déjà le mot des `.cb`. Une entrée est un nom, ou `{ id: NOM, nodeDirection: … }` dans un coupler ; une liste (et non un dictionnaire) permet de refuser un nom écrit deux fois.
- Le catalogue est `src/core/config/channels/` (Q1, validé).
- Un coupler a son descripteur `<nom>.coupler`, avec la section `base` (Q2, validé) ; il ne choisit que des `BASE`, et le `BASE` d'un nœud est son `.mtype` plus les couplers instanciés (C5, C6).

## 4. Validation (2026-12-07)

| Contrôle | Résultat |
|---|---|
| pytest du builder | 1608 (43 tests du catalogue dans `test_catalogue.py`) |
| Mutants du builder | 17 sur le catalogue (dont 1 équivalent), 4 sur C3 : tués |
| Monkey de la génération | étendu au catalogue (noms inconnus, doubles, champs redéfinis, modèles invalides, direction oubliée, `BASE` hors catalogue), vert |
| Compilations (`.pio/build_all.sh`, 10 envs) | 10/10 |
| Suites Unity (COM4, écho sur COM5) | `test_combus_loopback` 103, `test_peer_link` 102, `test_remote_link` 3, `test_one_type` 4, `test_runlevel` 20, `test_remote_source` 34 : tous verts |
| Banc à deux cartes (`bench.py --a COM4 --b COM5 A B C`) | 53/53 |

À savoir : le port de la carte d'écho change avec la prise USB (COM5 ou COM6) ; un premier passage a échoué pour cette seule raison. Après le banc, remettre `bench_echo` sur l'écho.

## 5. Laissé de côté, et où c'est repris

| Sujet | Où |
|---|---|
| `requireComBus` (un processor déclare les `BASE` dont il a besoin) et les paquets `.cbproc` | [WIP - ComBus processors](<../WIP - ComBus processors.md>) §2 |
| Q4 : les channels critiques (`FAILSAFE_*`, `RUNLEVEL`) sont `SYSTEM`, donc hors catalogue ; rien à faire ici | clos |
| Q5 : thème `sound` à ajouter quand les modules son reviendront | [WIP - Master](<../WIP - Master.md>) §4 |
| Un modèle qui change casse tous ses usages (C10) : à écrire dans le journal du build | [WIP - Master](<../WIP - Master.md>) §4 |
| Revue indépendante en batterie, sur le tag ([ia-guidelines](../ia-guidelines.md) §3.7) | [WIP - Master](<../WIP - Master.md>) §1 bis |

## 6. Reprendre après ce chantier

- Lire d'abord [WIP - Master](<../WIP - Master.md>) : le chantier suivant est la norme des processors (§2, ordre 2).
- Les règles de travail : `CLAUDE.md`, puis [ia-guidelines.md](../ia-guidelines.md).
- Les outils de validation sont dans `.pio/` (ignoré par git, propre à ce poste) : `build_all.sh`, `unity_all.sh`, `unity_one.sh`, `d5_all.sh` (ports à vérifier).
