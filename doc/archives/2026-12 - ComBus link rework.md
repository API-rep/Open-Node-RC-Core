# Archive — ComBus link rework (branche `combus-link-rework`)

Document **figé** : il n'est plus tenu à jour. Il garde ce qu'une session neuve doit savoir du chantier sans relire ses conversations : ce qui a été fait, ce qui a été décidé, ce qui a été laissé de côté et où le reprendre. Le concept et la doc du rework sont dans la doc du projet, en anglais ; l'historique détaillé est dans git (`git log main..combus-link-rework`).

Archivé le 2026-12-05. État à cette date : tout est commité et poussé (dernier commit `7ddf45a`), la validation complète est verte ; restent la relecture de la doc (session doc, en parallèle du chantier suivant) et le merge dans `main` (feu vert du propriétaire).

---

## 1. Ce que le chantier a livré

- **Les liens ComBus** : handshake et contrat (MD5), trames, perte et valeurs sûres, liens entre cartes et entre nœuds, couplers et appairage. Concept d'entrée : [linking_nodes.md](../linking_nodes.md) ; détails : `src/core/system/combus/protocol/` (README par dossier).
- **Le failsafe** à deux chaînes (dure `HALT`, douce `IDLE`) et ses contributeurs : [failsafe_module.md](../../src/core/system/failsafe/failsafe_module.md).
- **Les sources de commandes** (manette PS4, télécommande du projet) : [sources de commandes](../../src/core/system/input/README.md).
- **Le ComBus Builder** et ses vues, tables de liens et contrats : [scripts/combus_builder/README.md](../../scripts/combus_builder/README.md).

## 2. Validation à la clôture (2026-12-05)

| Contrôle | Résultat |
|---|---|
| Compilations (`.pio/build_all.sh`, 10 envs) | 10/10 |
| Suites Unity (`test_combus_loopback`, `test_peer_link`, `test_remote_link`, `test_one_type`, `test_runlevel`, `test_remote_source`) | 6/6 |
| Banc à deux cartes (`test/two_boards/bench.py --a COM4 --b <écho> A B C`) | 53/53 |
| pytest du builder | 1146 |
| Essais sur la Volvo (propriétaire) | faits aux derniers flashs ; un essai long à la prochaine démo RC |

Méthode de preuve suivie : [ia-guidelines.md](../ia-guidelines.md) §3.7 (règles validées d'abord, test qui échoue sur l'ancien code, mutants, revue indépendante).

## 3. Revues indépendantes 08 et 09 (Kimi)

| Constat | Décision | Commit |
|---|---|---|
| 08-1 : une carte fille ne réagit pas à son failsafe dur | décidé : un processeur `HALT` sur la fille, sans mémoire ; à faire avec la première carte fille | `ea84d51` (WIP Master §4) |
| 08-2 : une source qui se tait continue de piloter | âge maximal du dernier échantillon dans le module générique (PS4 : 250 ms) | `3e3ac71` |
| 08-3 : une source qui revient avec une commande tenue | attente du repos (`WAITING`, 100 ms), champ `.cb` `safeAtInit` | `b61e90a`, `291527b` |
| 08-3, extension : la clé démarre avec un stick tenu | canal `INPUTS_SAFE_INIT`, ligne `safe_init` de la chaîne du runlevel, `KEY_BTN` exempté | `a934928` |
| 08-4 : un lien refusé au démarrage est invisible | compte comme un lien muet ; ligne vide = les deux pertes ; attelage refusé surveillé | `1fc1bd3` |
| 08-5 : deux sources vivantes gardent les commandes relayées | `RemoteSourceDev::release()` | `9aef516` |
| 08-6 : log « Bluetooth started » mensonger | l'échec est écrit | `07e564a` |
| 09 : A1 âge, A3 porte, listes sans tableau, `REFUSED` au tableau de bord | corrigés | `1fc1bd3`, `7ddf45a` |

**Limites acceptées par le propriétaire**, chacune tracée « review 09 » dans le code :
- **A2** : les valeurs d'avant une coupure ne pilotent jamais, parce qu'une reconnexion Bluetooth dure plus que l'âge maximal (`input_sources.cpp`, `kPs4MaxAgeMs`).
- **Trouvaille 1** : la bibliothèque PS4 copie un rapport sans verrou ; une lecture peut mêler deux rapports, sans pouvoir faire passer une commande tenue pour une commande au repos. Accepté jusqu'au retrait du Bluetooth (`ps4_backend.cpp`, `ps4_backend_refresh`).
- **Trouvaille 3** : la liste des sources est fixée au boot et n'est pas revérifiée en marche (`remote_source.cpp`, calcul de `count`).

## 4. Laissé de côté, et où c'est repris

| Sujet | Où |
|---|---|
| Retrait de `layerOk()` (identité des écritures), avec ses deux préalables | [WIP - ComBus processors](<../WIP - ComBus processors.md>) §4 |
| Étage système des processeurs, état privé, verrou `HALT` | [WIP - ComBus processors](<../WIP - ComBus processors.md>) §2.10 et §4 |
| `HALT` de la première carte fille | [WIP - Master](<../WIP - Master.md>) §4 |
| Logs qui n'attendent jamais (saccades de 11 à 23 ms mesurées au levier 0, §5 ci-dessous) | [WIP - Master](<../WIP - Master.md>) §4 |
| Rapport PS4 mêlé, à retirer avec le Bluetooth | [WIP - Node transports](<../WIP - Node transports.md>) §2 |
| Valeur sûre du frein d'une remorque dételée (frein de rupture), au premier vrai coupler | [WIP - ComBus processors](<../WIP - ComBus processors.md>) §2.8 |
| Monkey test long sur cartes par un agent tiers | facultatif, après le merge (coût jugé trop élevé pour la clôture) |
| La vraie Volvo à deux cartes (mère et extension, moteurs) | au banc moteurs du propriétaire |

## 5. Historique de la clôture (repris du WIP Master au 2026-12-05)

1. **Doc du rework** en anglais, faite le 2026-11-11 (WIP et notes répartis puis supprimés). Concept d'entrée : [linking_nodes.md](../linking_nodes.md).
2. **Test à deux cartes** : deux ESP32 en USB, liaison croisée GPIO 17 ↔ 16, masse commune par l'USB. Le banc (`test/two_boards/bench.py`) est vert sur tous ses scénarios (A, B, C, monkey, corruption, trames forgées, charge, configurations mal assorties). Les deux bouts d'un lien sont joués par les firmwares du banc (`src/bench/`, envs `bench_*`).
   - **Levier 0, mesuré le 2026-11-28** : les pics de la boucle viennent des logs de `DEBUG_SYSTEM`. Monkey MA, MB, MC (graines `1795859226`, `1795859614`, `1795859963`, 300 événements), avec puis sans `DEBUG_SYSTEM` :

     | | pic ComBus (a / b) | pic ComBus après un événement | boucle la plus longue (a / b) |
     |---|---|---|---|
     | MA avec / sans debug | 24,0 / 23,3 ms → 4,4 / 2,9 ms | ~11 ms → ≤ 1,0 ms | 32 / 23 ms → 18 / 18 ms |
     | MB avec / sans debug | 23,2 / 23,3 ms → 2,1 / 2,9 ms | ~11 ms → ≤ 1,2 ms | 32 / 23 ms → 20 / 17 ms |
     | MC avec / sans debug | 13,3 / 14,7 ms → 3,4 / 2,5 ms | ~11 ms → ≤ 1,0 ms | 22 / 22 ms → 22 / 16 ms |

     Cause : `sys_log_*()` écrit chaque ligne sur l'USB série et la boucle attend qu'elle parte (~87 µs par caractère à 115 200 bauds), que quelqu'un lise ou non. Sans les logs, le code du lien prend ≤ 1 ms par événement. Reste hors ComBus : la boucle entière à 16-22 ms sans debug, probablement la console du banc (déduit, pas mesuré). Pas mesuré : `DEBUG_DASHBOARD`, à mesurer sur la Volvo. Pas de risque de sûreté.
3. **Sources de commandes**, recadrées le 2026-11-24 (modèle B : chaque source est un module de la carte d'acquisition, qui écrit les entrées `BOARD` du type). R0 à R5 commités le 2026-11-27 ; essai de la Volvo le 2026-11-30 (corrigés en passant : `86179fb`, `dc56211`) ; WIP Local remote clos le 2026-12-01.
4. **Revues indépendantes** 02, 04, 05, 06-07 (builder), 08 et 09 : constats vérifiés, corrigés ou décidés, commités (voir `git log` et le §3).

## 6. Reprendre après ce chantier

- Lire d'abord [WIP - Master](<../WIP - Master.md>) : le chantier suivant et ce qui attend.
- Les règles de travail : `CLAUDE.md`, puis [ia-guidelines.md](../ia-guidelines.md).
- Les outils de validation sont dans `.pio/` (ignoré par git, propre à ce poste) : `build_all.sh`, `unity_all.sh` (variable `SUITES`), et le banc ci-dessus. La carte Unity est sur COM4 ; l'écho change de port selon la prise USB (COM5 ou COM6) : le vérifier avant chaque passage.
