# AutoBattler — prototype de jeu tactique médiéval

Prototype sous Unreal Engine 5.8, en C++. Ce dépôt couvre les étapes 0 à 2 du guide :
projet, caméra isométrique, zones de déploiement, et deux armées de 4 types de troupes
(archer, homme d'armes, lancier, cavalerie légère) affichées en blocs de formes simples.
La simulation du combat (étapes 3 à 5) n'est pas encore écrite : la touche Espace lance
une bataille où rien ne bouge encore.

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

## Changer les armées sans coder

Sans réglage, les deux camps utilisent l'armée de démonstration définie dans
`Source/AutoBattler/Data/ABDefaultContent.cpp`. Pour faire les tiennes :

1. Content Browser → clic droit → **Miscellaneous → Data Asset** → `ABTroopData` :
   crée un asset par type de troupe et remplis ses valeurs.
2. Pareil avec `ABArmyPreset` : ajoute des escouades (type, position, orientation, ordres).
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
