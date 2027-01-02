# WIP - Config builder

Le builder de configuration : générer la config des cartes, des machines et des envs à partir de fichiers YAML, comme le ComBus Builder le fait pour les `.cb`. Ouvert le 2027-01-02, à la clôture de la norme matérielle ([archive](<archives/2027-01 - Hardware ports.md>)) ; WIP Master §2, ordre 6, et §3. Branche `config-builder`.

**Règles de départ** (propriétaire, 2027-01-02) :
- **le YAML est imposé pour les configs** : les cartes, leurs ports, les devices, les liens, les envs. Le C reste pour le code (modules, blocs, drivers) et pour les tests (leurs tables factices) ;
- **deux étapes** : le YAML vers le C ; puis la cohérence de la config machine contre le matériel ;
- **les règles du contrôle au boot** (`core/system/hw/check/`) passent au builder, en Python ; `NO_BOOT_CFG_CHECK` devient alors le défaut, puis le contrôle des tables et l'early stage quittent le firmware. Reste au boot la config dynamique (les broches réclamées, les canaux PWM, les expandeurs qui répondent), en arrêt net ;
- **un code discret** : la forme la plus courte d'abord, pas de seconde implémentation d'un mécanisme existant.

Tout le reste est **à décider** (§3).

---

## 1. L'état des lieux (2027-01-02, en lecture seule)

**Le ComBus Builder** (`scripts/combus_builder/`, environ 8 700 lignes avec le hook, [README](../scripts/combus_builder/README.md)) :
- lancé par un hook SCons (`extra_scripts = pre:scripts/combus_scons_hook.py`, section `[env]`), avant chaque compilation, et par un CLI pour une carte seule ;
- il lit les flags de la vraie compilation (`env["CPPDEFINES"]`, `flags.py`), et, pour les autres cartes d'un nœud, la config de PlatformIO (`node_context.py`, `ProjectConfig`) ;
- sa chaîne : la découverte et le YAML (`parser.py`), la diffusion entre les cartes d'un nœud (`diffusion.py`), la validation et la fusion (`canon/`), la génération du C++ (`generator.py`), les empreintes et les liens (`md5.py`, `links.py`). Il écrit dans `combus_generated/`, dans le dossier de build, jamais dans `src/` ;
- ses principes, à garder : aucune résolution silencieuse (une erreur explicite, jamais « le dernier gagne ») ; les flags viennent de la vraie compilation ; un `requires` non satisfait retire ce qu'il garde, avec un log ;
- 1987 tests pytest ; 57 fichiers YAML aujourd'hui (`.cb`, `.cbchain`, `.cbproc`, `.mtype`).

**Les configs écrites à la main** (environ 1 080 lignes de C++, `src/machines/config/`) :
- **la carte** (`boards/ESP32_8M_6S.h/.cpp`) : la table des ports (`boardPorts[]`, son enum), ce qu'il y a derrière (`DcDrvPins`, `DirectPins`), les ports de com (`comPorts[]`), le plafond des UART, la mesure de batterie (ses broches, ses canaux), les interrupteurs, l'indicateur d'erreur ; les modèles de drivers (`boards/drivers/DRV8801.h`, `DRV8874.h`), choisis par un flag ;
- **la machine** (`machines/volvo_A60H_bruder/`) : son nom, ses devices signal (`SigDev`, `sigDevArray`), ses `ComDev` (`board/com_dev.h`) ; par carte (`board/mainboard/ESP32_8M_6S/envCfg.h/.cpp`) : des constantes (`MAX_FW_SPEED`, `M_DEF_PWM_FREQ`…), les enums et les tables des devices DC et des servos, ses configs partagées, la fiche `machine` (`EnvCfg`), ses liens (`comLinks[]`) ; une chaîne en YAML déjà (`chains/key.cbchain`) ;
- **le choix par flags** : `boards.h` (`BOARD_*`), `machines.h` (`MACHINE_*`), `IS_MAINBOARD` / `IS_EXT_BOARD` choisissent l'arbre de la carte ;
- **la télécommande** (`src/remotes/config/`) : sa config à elle (`my_remote.h`, `driven_machines.h`).

**`platformio.ini`** (625 lignes, 27 envs) :
- une base (`[env]`), une base des machines (`[env:machines]`), une identité de machine réutilisée (`[volvo_A60H_id]`) ;
- l'env du Volvo : son identité, sa carte, son driver, ses sources de commande, ses contributeurs du failsafe, ses modules (`HAS_SIM_*`, `HAS_LIGHT_MANAGER`), ses options de debug ;
- les télécommandes, les bancs (`bench_*`), les nœuds de test (`test_node_*`) ;
- 13 envs de suites Unity, chacun avec sa liste de sources (`build_src_filter`) et ses flags.
- **Un flag mort** : `HAS_IGNIT_KEY` est encore défini 9 fois, mais plus aucun code ne le lit (retiré par le chantier de la clé). Un builder qui connaît les flags le refuserait.

**Le contrôle au boot**, à transférer (`core/system/hw/check/`, prouvé par `test_cfg_check`, 12 cas) : la table des ports (une broche dans un seul port, les lignes partagées avec un seul rôle, un canal d'expandeur dans un seul port) ; un connecteur, un usage ; chaque device DC, chaque servo (`dc_check`, `srv_check`) ; chaque lien (`combus_link_check`, au ComBus).

## 2. Ce qui est repris de la norme matérielle

D'après son [archive](<archives/2027-01 - Hardware ports.md>) §6 et le WIP Master §3 :
- **(d) le profil du contrôleur vérifié** : les broches occupées du porteur (module, devboard), les capacités `forbid` et `risk` de chaque broche ;
- **les bus** : un bus usager de son port, ses devices chacun à son adresse ; deux devices à la même adresse refusés. Le premier cas sera la PCA9685 (étape (e) des feux) ;
- **le nombre de canaux PWM** contre les devices PWM : une erreur de config, vue aujourd'hui seulement à l'init ;
- **(f) la carte son définie par IA** à partir de son schéma : l'épreuve prévue de la norme, à faire dans le format du builder.

Et du WIP Master §3 : un env racine et un sous-env par carte ; la config modulaire (un fichier par module optionnel, inclus par un flag) ; la table des liens et le paramétrage des `ComDev` ; `doc/board_architecture.md` à remanier avec ce chantier.

## 3. Les questions à décider

1. **Où vivent les fichiers, et sous quelle forme.** Un fichier par carte, par machine, par nœud ? À côté des `.cb` de la machine ? Une extension à eux (comme `.cb`, `.mtype`) ?
2. **`platformio.ini` : généré « au vol »** (propriétaire, 2027-01-02 ; il serait vite saturé par toutes les configs).
   - **La contrainte** : PlatformIO lit `platformio.ini` avant tout, hook compris ; un hook ne peut pas créer un env. La génération se fait donc avant `pio run`, par la commande du builder (que le wizard lance).
   - **Proposé** : un `platformio.ini` de base, écrit à la main et stable (la plateforme, les librairies, les flags communs, les envs des suites Unity et des bancs : des outils de développeur) ; un petit `.ini` généré par machine ou par carte, inclus par `extra_configs` (un motif, `config/generated/*.ini` par exemple). La barre de PlatformIO les voit comme les autres.
   - **Proposé aussi** : un schéma par sorte de fichier (carte, machine, télécommande), pour le wizard, pour une IA, et pour des erreurs claires ; des **modules nommés** plutôt que des flags (`modules: [traction, lights]`, le builder en tire les `HAS_*`) ; au build, le hook compare l'empreinte des YAML à celle des fichiers générés et refuse une config périmée (« lancez le builder »).
   - **Les `.ini` générés dans le dépôt** (propriétaire) : oui pour les configs officielles (les cartes du projet, une modification de véhicule documentée) ; non, du moins dans le dépôt officiel, pour les modifications personnelles des utilisateurs.
   - **Retenu pour l'instant** (propriétaire, 2027-01-02 : « on va laisser se tasser le tout ») : un `platformio.ini` de base (les envs de test, les bancs…) et des configs au format `.ini` qui s'externalisent, avec dedans les flags d'activation des fonctions, choisis par l'utilisateur. Première étape : ce découpage, fait à la main (§4). Le ComBus Builder n'en est pas touché : il lit les flags de la compilation, et `node_context.py` passe par `ProjectConfig`, qui fusionne les `extra_configs`.
   - **L'intention, à mûrir** (propriétaire, 2027-01-02 : « l'idée est neuve, doit encore mûrir, mais l'intention y est ») : l'utilisateur final définit son matériel (ses cartes, le matériel de son véhicule, sa télécommande) et sa config firmware de façon extrêmement simple, idéalement à partir d'une requête à une IA, d'un schéma. **Un petit wizard construit le projet d'un utilisateur** : soit à partir de configs déjà créées, en activant ou désactivant des options matérielles ; soit en « scratch » personnalisé, dans VS Code, pour les utilisateurs plus avancés. D'où, sans doute, un **catalogue officiel** (dans le dépôt) et un **espace de l'utilisateur** (hors du dépôt officiel), à concevoir.
3. **Le même builder, ou un second.** Étendre le ComBus Builder (même hook, même chaîne) ou en écrire un à côté, qui partage le parseur et les principes.
4. **Où va le C généré** : dans le dossier de build, comme `combus_generated/` (rien dans `src/`), ou dans le dépôt.
5. **La transition** : convertir le Volvo d'un coup, ou carte après carte ; l'ordre entre la génération (étape 1) et le contrôle (étape 2).
6. **Le contrôle en Python** : porté règle par règle depuis `check/`, avec un mutant par règle comme dans `test_cfg_check`.

**Proposition de découpage, à valider** : (a) le format des fichiers et leur place, sur le Volvo (les questions 1 et 4) ; (b) la génération de la carte et de la machine, le Volvo converti, même firmware au bit près si possible ; (c) les envs (la question 2) ; (d) le contrôle en Python, puis `NO_BOOT_CFG_CHECK` par défaut ; (e) ce qui est repris de la norme matérielle (§2) ; (f) la carte son, l'épreuve.

## 4. Première étape : le découpage de `platformio.ini`

À la main, sans builder, fait le 2027-01-02. `platformio.ini` ne garde que la base (`[platformio]`, `[env]`, `[env:machines]`) et les nœuds de test (`test_node*`, sans dossier de code à eux) : 138 lignes au lieu de 625. Le reste est inclus par `extra_configs` :
- `config/machines/volvo_A60H_bruder.ini` : l'identité et l'env du Volvo ; `config/remotes/remotes.ini` : les télécommandes ;
- `test/<suite>/<suite>.ini` : chaque suite Unity, à côté de son code (propriétaire) ;
- `src/bench/bench.ini` : le banc à deux cartes, à côté de son firmware.

**Le piège** : PlatformIO fusionne en silence deux sections du même nom (le dernier fichier lu gagne). Parade : `scripts/combus_builder/tests/test_project_ini.py` lit tous les fichiers d'`extra_configs` et refuse une section en double (prouvé : un env copié sans être renommé est refusé).

**La mise en forme** (propriétaire) : une en-tête courte et identique par fichier (le titre, la description de l'env, `Envs`, `Run`, `Included`) ; chaque option sur plusieurs lignes commence après son `=`, les suivantes alignées dessous, une ligne vide avant chaque bloc. **À reprendre** : les commentaires de `platformio.ini` et de `config/machines/volvo_A60H_bruder.ini`, encore ceux de l'ancien fichier unique ; ils se restructureront quand le builder produira les configs des machines.

Preuve : la config résolue par PlatformIO (`pio project config`), 31 sections, identique avant et après (seule la ligne `extra_configs` change) ; les 10 envs compilent ; des suites tournent avec leur `.ini` dans leur dossier.
