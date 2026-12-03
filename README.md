# AutoBattler — prototype de jeu tactique médiéval

Prototype sous Unreal Engine 5.8, en C++. Ce dépôt couvre le premier jalon :
caméra isométrique, zones de déploiement, deux armées de 6 escouades de 20
(lanciers avec officier, hommes d'armes, archer, cavalerie légère) affichées en blocs
de formes simples, et la bataille complète : déplacements, ordres, tir, mêlée, charges,
moral, recul et déroute, jusqu'à la victoire.

> **Attention** : ce code a été écrit sans pouvoir le compiler (pas d'Unreal disponible
> là où il a été écrit). Attends-toi à quelques erreurs de compilation au premier essai.
> Copie-moi le message d'erreur exact et je corrige.

## Ouvrir le projet

1. Installe Unreal Engine 5.8 (Epic Games Launcher) et Visual Studio avec les charges de
   travail « Développement Desktop en C++ » et « Développement de jeux en C++ ».
2. Clone ce dépôt (avec Git LFS installé : `git lfs install`).
3. Clic droit sur `AutoBattler.uproject` → **Generate Visual Studio project files**.
4. Ouvre `AutoBattler.sln`, choisis la configuration **Development Editor**, et lance avec **F5**.
   L'éditeur Unreal s'ouvre.

## Première bataille (2 minutes)

1. Dans l'éditeur : **File → New Level → Basic** (un sol et une lumière).
2. Agrandis le sol : sélectionne `Floor`, mets son échelle à `X = 400, Y = 400`
   (le sol de base fait 1 m, on veut 400 m).
3. **File → Save Current Level As** → `Content/Maps/L_Field`.
4. **Edit → Project Settings → Maps & Modes** : mets `L_Field` en *Editor Startup Map* et *Game Default Map*.
5. Clique sur **Play**. Les deux zones (bleue et rouge) et les deux armées apparaissent.

## Commandes

| Touche | Action |
| --- | --- |
| Z Q S D ou flèches | Déplacer la caméra |
| Molette | Zoom |
| A / E | Tourner la vue d'un quart de tour |
| Espace | Lancer la bataille |
| R | Redéployer à l'identique |
| N | Redéployer avec une nouvelle graine |
| T | Vitesse de la bataille ×1, ×2, ×4 |

## Ce qui se passe pendant la bataille

Chaque escouade porte une étiquette : type, soldats restants, état et moral. L'officier est
le cylindre doré devant le bloc. Les volées de flèches sont dessinées en arcs. Le détail
(charges, fuites, officiers tués, désobéissances) s'affiche dans l'**Output Log**
(Window → Output Log, filtre `LogAutoBattler`).

| Étiquette | Ce que ça veut dire |
| --- | --- |
| Ferme / Mêlée | L'escouade suit ses ordres (ou son instinct) |
| Charge ! | Elle court sur sa cible : l'impact fait des pertes et un coup au moral |
| Cède du terrain | Elle perd l'échange (moral plus bas que l'adversaire, ou pertes plus rapides) : elle recule en ordre en se battant |
| FUIT | Elle a cédé avec un moral sous 30 : elle court vers l'arrière et quitte le terrain |
| Hérisson | L'officier des lanciers a fait former le hérisson face à la cavalerie |
| Se dégage | La cavalerie quitte la mêlée pour recharger |
| Désobéit | Elle suit ses ordres par défaut au lieu des tiens (pas d'officier, moral bas, pertes) |

La bataille se termine quand un camp n'a plus aucune escouade ferme ou en recul ordonné
(déroute ou anéantissement). Le bilan s'affiche à l'écran.

## Régler le combat sans recompiler

Toutes les valeurs du combat (létalité, moral, distances, obéissance, charge…) sont dans
`Source/AutoBattler/Data/ABBehaviorTuning.h`, commentées. Pour les changer sans recompiler :

1. Content Browser → clic droit → **Miscellaneous → Data Asset** → `ABBehaviorTuning`.
2. Pose un `ABBattleSetup` dans ta map et choisis cet asset dans **Tuning**.
3. Change une valeur, puis **R** pour rejouer la même bataille (même graine) et comparer.

## Changer les armées sans coder

Sans réglage, les deux camps utilisent l'armée de démonstration définie dans
`Source/AutoBattler/Data/ABDefaultContent.cpp`. Pour faire les tiennes :

1. Content Browser → clic droit → **Miscellaneous → Data Asset** → `ABTroopData` :
   crée un asset par type de troupe et remplis ses valeurs.
2. Pareil avec `ABArmyPreset` : ajoute des escouades (type, position, orientation, officier, ordres).
3. Pose un `ABBattleSetup` dans ta map (panneau Place Actors) et choisis
   `PlayerArmy` et `EnemyArmy`.

## Organisation du code

| Dossier | Contenu |
| --- | --- |
| `Data/` | Types de troupes, ordres, armées (les données, aucune logique) |
| `Simulation/` | L'état des escouades, les formations, le sous-système de bataille |
| `Visual/` | L'affichage des escouades (une instance de mesh par soldat) |
| `Game/` | GameMode, contrôleur du joueur, caméra, zones de déploiement, mise en place |

La simulation ne dépend jamais de l'affichage : c'est ce qui permettra le multijoueur plus tard.
