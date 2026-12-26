# Archive — La clé, propriété de la source (branche `key-source`)

Document **figé** : il n'est plus tenu à jour. Il garde ce qu'une session neuve doit savoir de ce petit chantier sans relire ses conversations. Il n'avait pas de WIP à lui : sa conception était au [WIP - Master](<../WIP - Master.md>) §4 (« Une machine sans clé ne démarre jamais »). La doc est dans le projet, en anglais : [module de la clé](../../src/core/system/modules/key/README.md), [module du run level](../../src/core/system/modules/runlevel/README.md), [sources de commandes](../../src/core/system/input/README.md). L'historique : `git log main..test/key-source-2026-12-26`.

Archivé le 2026-12-26. État : tout est commité et poussé, la validation interne est verte, le propriétaire a validé sur le camion. Point de test : le tag annoté `test/key-source-2026-12-26`. Branche ouverte le 2026-12-24 depuis `main`.

---

## 1. Le problème

Une machine sans `HAS_IGNIT_KEY` ne démarrait jamais : seule l'étape `start` du run level mène à `STARTING`, et elle exigeait la clé. Personne n'en souffrait (les envs sans clé étaient des bancs), mais la doc laissait croire qu'une telle machine roule. Et une machine fixe (un convoyeur) n'avait aucun moyen de ne jamais s'arrêter ni s'endormir seule.

## 2. Ce que le chantier a livré

- **La clé est une propriété de la source, pas de la machine** (décision du propriétaire, 2026-12-24). Une même machine doit pouvoir être prise en main par une télécommande basique (sans bouton de clé, en mode basique) comme par une manette complète (en mode simulation).
- **La clé automatique** : une source sans bouton de clé se déclare `autoKey` (`RemoteSourceDev`) ; la carte donne le canal de la clé au gestionnaire des sources (`RemoteSources::keyInput`, `KEY_BTN`). À chaque prise de main (au boot, après une perte), une fois toutes les entrées au repos, le gestionnaire envoie une impulsion courte de 60 ms sur `KEY_BTN`. Le bloc de la clé et le run level ne changent pas. Un `static_assert` lie les 60 ms à l'impulsion courte du module de la clé.
- **Le redémarrage au retour de la source** (décidé) : la convention de la RC basique, avec la garantie du retour au repos. Une faute douce qui disparaît sans perte de la source ne redémarre rien ; une faute dure non plus.
- **Le 0 désactive** : `idleTimeoutMs` (bloc de la clé) et `timeoutMs` (`cb_timeout`, la veille). Une source sans bouton de clé va avec `idleTimeoutMs: 0`, sinon la clé arrêterait la machine et rien ne la retournerait.
- **`HAS_IGNIT_KEY` retiré** (décision du propriétaire) : le module de la clé (`KEY_ACTIVE`, la chaîne `key`) suit `HAS_INPUT_PROC`, `HAS_RUNLEVEL_MANAGER` et `HAS_REMOTE` ; les étapes `start`, `stop` et `sleep_timeout` du run level suivent `HAS_REMOTE`. Une carte sans source ne démarre jamais et ne s'endort jamais (rien ne pourrait la réveiller). Aucun env ne gagne le module ; seul le banc `bench_node_*` perd `KEY_ACTIVE`, que l'extension produisait sans lecteur.

## 3. Décisions et pistes écartées

| Écarté | Pourquoi | Remplacé par |
|---|---|---|
| La clé, convention du lien de la télécommande (la télécommande envoie une impulsion à la connexion) | la télécommande ne sait pas quand la machine a fini d'attendre le retour au repos ; elle doit rester sans état | l'impulsion par le gestionnaire des sources, côté machine |
| La négation dans le builder (`requires: ["!HAS_IGNIT_KEY"]`) pour une étape « démarrage sans clé » | une évolution du builder pour un seul cas | la clé automatique |
| Écrire `STARTING` dans `init.cpp` sous `#ifndef HAS_IGNIT_KEY` | une écriture de `RUNLEVEL` hors de son propriétaire | la clé automatique |
| Réarmer l'impulsion en continu (clé ÉTEINTE et entrées au repos) | la machine s'éteindrait et se rallumerait toutes les 2 min | `idleTimeoutMs: 0` |
| Un avertissement au build pour une machine qui ne démarre jamais | inutile une fois le flag retiré | — |
| Écrire `KEY_BTN` à chaque cycle pour une source `autoKey` (la première version) | masquait le bouton de clé d'une source qui en a un : TRIANGLE ne faisait plus rien à l'essai du camion | `KEY_BTN` écrit seulement pendant l'impulsion, faux une fois à sa fin |

## 4. Validation (2026-12-24 et 2026-12-26)

- pytest : 1957 verts.
- Compilations : les 10 envs firmware.
- Unity sur la carte de test (`e8:6b:ea:f6:ee:50`) : les 8 suites vertes après le retrait du flag (`test_combus_loopback` 103, `test_peer_link` 102, `test_remote_link` 3, `test_one_type` 4, `test_runlevel` 40, `test_remote_source` 43, `test_processors` 82, `test_chains_volvo` 89) ; après la correction du 2026-12-26 : `test_remote_source` 44, `test_peer_link` 102, `bench_machine` compilé.
- Mutants (chacun a mordu, puis le fichier a été restauré) : le 0 qui ne désactive plus, dans `cb_timeout` et dans la clé (1 échec chacun) ; pas d'impulsion (4) ; impulsion en boucle (3) ; `autoKey` ignoré (1) ; impulsion pendant l'attente (M6b, 2 : le mutant sur `autoKey` seul était équivalent) ; impulsion jamais relâchée (1) ; une perte qui ne coupe pas l'impulsion (1) ; l'écriture remise à chaque cycle (1).
- **Un test passait à vide**, trouvé par un mutant : la perte en pleine impulsion démarrait avec `KEY_BTN` déjà levé par `setUp`. Corrigé.
- **Des passages « 1 test cases: 0 succeeded »** (trois fois sur ces deux jours) : un raté de la liaison série au téléversement ; chaque relance a donné le résultat attendu.
- Camion (`f8:b3:b7:44:81:78`), essais du propriétaire du 2026-12-26 : le firmware normal (la PS4 garde sa clé, rien ne change) ; puis une version d'essai, la PS4 en `autoKey` et `idleTimeoutMs: 0` : démarrage seul à la connexion, rien avec un stick tenu, démarrage au relâchement, redémarrage au retour de la manette, pas d'arrêt après 2 min. Le défaut de TRIANGLE (§3) trouvé, corrigé et revérifié. Le firmware normal remis ensuite.

### 4.1 Pour la revue indépendante

À donner tel quel à l'agent qui fait la revue en bloc ([ia-guidelines](../ia-guidelines.md) §3.7).

- **Point de départ** : `git switch --detach test/key-source-2026-12-26` ; les commits : `git log --oneline <merge>^1..test/key-source-2026-12-26`.
- **Revues extérieures déjà faites** : aucune ; seuls essais extérieurs, ceux du propriétaire sur le camion.
- **Essais à rejouer** : pytest (`python -m pytest scripts/combus_builder/tests`, 1957) ; les 10 compilations ; les 8 suites Unity sur la carte au strap GPIO 18 ↔ 19.
- **Pas testé** : une vraie source sans bouton de clé (aucune n'existe : le récepteur RC basique et la télécommande du projet sans clé sont à venir ; l'essai a déguisé la PS4) ; une machine fixe en marche longue avec les deux délais à 0.
- **Où regarder en priorité** :
  - `remote_source.cpp`, étape 4 : la prise de main (`tookOver`), l'impulsion, son écriture seulement pendant l'impulsion ;
  - `runlevel.cbchain` : les `requires` des étapes de la clé ;
  - `key_active.cb` : ses `requires`, et le contrat `SYSTEM` des nœuds à plusieurs cartes ;
  - `cb_key.cpp` et `cb_timeout.cpp` : le 0.

## 5. Laissé de côté, et où c'est repris

| Sujet | Où |
|---|---|
| Une vraie source sans bouton de clé (récepteur RC, télécommande basique du projet) | [WIP - Remote firmware](<../WIP - Remote firmware.md>) |
| Les deux délais réglables en live config (aujourd'hui dans la config de la chaîne) | [WIP - Remote firmware](<../WIP - Remote firmware.md>) §6 |
| Une clé simulée en `.cbchain` (un agrégateur qui écrit la clé selon une commande choisie), si un jour le besoin s'en fait sentir | [WIP - Master](<../WIP - Master.md>) §4 |
| Revue indépendante en batterie, sur le tag | [WIP - Master](<../WIP - Master.md>) §1 bis |

## 6. Reprendre après ce chantier

Lire d'abord [WIP - Master](<../WIP - Master.md>) : le chantier suivant est les feux, sur une carte externe « son et lumière » ([WIP - Light rework](<../WIP - Light rework.md>)), avec un module écrit de zéro.
