# AutoBattler — prototype de jeu tactique médiéval

Prototype sous Unreal Engine 5.8, en C++. Premier test des **soldats individuels** :
les 4 troupes du jalon 1 par camp, 10 soldats chacune avec un officier : 2 d'hommes d'armes,
2 de lanciers (l'une devant, l'autre qui garde des archers), 2 d'archers, 1 de cavalerie légère,
sur une plaine. Chaque soldat voit, décide et combat seul, selon sa vision et son rôle.
Les ordres viendront plus tard.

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
| V | Cônes de vision : aucun, officiers, tous les soldats |

## Comment pensent les soldats

- **Vision.** Au calme, un soldat voit loin devant lui ; sur les côtés, sa vision porte de moins en
  moins loin vers le dos, qui reste aveugle. Il sent tout ce qui est à moins de 2,5 m.
- **Épuisement** (de 0, frais, à 100, brisé). Une seule jauge par soldat, qui mêle fatigue physique
  et nerveuse. Elle monte avec l'effort (courir, frapper, d'autant plus que l'équipement est lourd),
  avec le danger (ennemis proches, mêlée, coups parés ou reçus, flèches qui tombent autour) et avec
  les chocs (voir tomber ou fuir un camarade, perdre son officier). L'expérience, le rang d'officier,
  la voix de l'officier et des camarades autour la freinent. Elle redescend au repos (au calme, sans
  courir ni frapper, deux fois plus vite près de l'officier), mais jamais sous un plancher fixé par
  le poids de l'équipement et les blessures. L'expérience abaisse l'épuisement de départ.
  Le corps faiblit peu à peu : vitesse, attaque, défense et précision baissent, le cône et la portée
  de vision se resserrent (touche **V** pour voir les cônes). Le comportement change par paliers :
  sous 35, il contre-charge ; au-delà de 60 au contact, il recule en faisant face ; au-delà de 75, il
  n'entend plus les ordres ; vers 80 (chacun a son seuil, les vétérans tiennent plus longtemps),
  il fuit. Un blessé à bout peut aussi quitter sa troupe seul, avant toute déroute.
  Les fuyards s'éparpillent vers l'arrière. Dès qu'ils ne voient plus de danger, ils s'arrêtent,
  se reposent et, redescendus sous 60, rejoignent leur troupe.
- **Rôle = arme + place.** L'homme d'armes marche vers l'ennemi et frappe. L'archer tire d'abord selon l'angle calculé pour la distance ;
  sa troupe observe où retombent les flèches et corrige les tirs suivants (trop court, trop long, à gauche, à droite).
  Si sa troupe rate trop, il se rapproche. Immobile, il se pose : en 6 s son tir se resserre et il tire 35 % plus vite.
  Il s'écarte d'un fantassin qui l'approche, sauf s'il est encore frais. L'officier se tient dans la
  ligne, juste en retrait ; il voit large (l'épuisement le touche peu) et crie ses ordres : « En avant »,
  « Serrez les rangs », « Faites face », « Boucliers », « Chargez », « Reculez », « Tirez » sur une
  cible. Seuls les soldats à portée de voix et pas encore à bout l'entendent.
- **Flèches réelles.** Chaque flèche vole vraiment : elle retombe sous son poids, ralentit dans l'air
  et touche le premier soldat ou bouclier qu'elle rencontre, ami compris, sinon se plante dans le sol.
  Un seul mode de tir : l'archer vise, et son erreur suit un cône de précision (élargi par l'épuisement,
  resserré par l'expérience et quand il est posé). Pour tirer loin, il faut lever l'arc : la flèche
  part en cloche, et l'erreur au point d'arrivée grandit avec la distance. Si des camarades sont sur
  la trajectoire, il tire par-dessus en cloche, ou attend.
- **Dégâts et armure.** Toutes les armes retirent des points de vie. Une flèche fait des dégâts selon
  son énergie à l'impact (poids et vitesse). L'armure retire une part fixe de chaque coup et s'use
  à force d'encaisser.
- **Boucliers.** Ils sont réels et visibles. Baissé, le bouclier couvre le torse face à l'avant ;
  levé (quand des flèches tombent près du soldat, ou sur ordre), il est incliné au-dessus de la tête
  et arrête ce qui tombe, mais plus ce qui arrive à plat. Bouclier levé, le soldat avance moins vite,
  voit moins et se défend moins bien au corps à corps. Il le baisse pour se battre ou courir.
- **Charge.** Seule une troupe dont l'officier crie « Chargez » court sur l'ennemi : le choc est fort,
  mais le chargeur se défend mal. Face à une charge, chacun réagit selon son épuisement, sans ordre :
  frais, il contre-charge ; éprouvé, il tient la ligne de pied ferme (mieux défendu) ; à bout, il
  recule. Les soldats en bout de ligne qui ont la place plient pour prendre le chargeur de flanc.
- **Lanciers.** Le lancier garde l'ennemi à longueur de lance : il s'arrête là au lieu de coller,
  et recule d'un pas s'il a la place. Si l'ennemi reste sous sa pointe, il lâche la lance pour son
  arme secondaire (dague, parfois épée) ; un expérimenté la sort plus tôt. Déployés près d'archers,
  les lanciers les protègent en se plaçant entre eux et la menace, sans poursuivre ; loin d'archers,
  ils font comme les hommes d'armes. Face à des cavaliers, chacun plante sa lance vers celui qu'il
  voit arriver ; l'officier, lui, crie « Hérisson » : cercle serré, lances vers l'extérieur.
  Une lance a un bonus contre la cavalerie (AntiCavalry).
- **Cavalerie légère.** Parmi ce qu'elle voit, elle chasse d'abord les archers, puis les fuyards, puis
  les troupes vulnérables (à bout, occupées en mêlée, isolées, prises de flanc), les lanciers
  en dernier. Pas d'archer en vue : elle passe à autre chose. Elle s'écarte en route des lances tournées vers elle. Elle trotte, puis charge au galop. Contre des
  archers ou des fuyards, elle reste au contact ; contre une troupe qui tient, elle frappe avec
  l'élan, dégage, se reforme plus loin et recharge. Face à assez de lances plantées tournées vers
  lui, le cheval refuse : le cavalier se dérobe et va chercher ailleurs. De flanc, ou avant que les
  piques soient plantées, il passe.
- Les soldats restent près de leurs camarades sans place fixe : la formation émerge.

Les morts restent couchés au sol, les fuyards sont ternes. L'étiquette au-dessus de chaque troupe
donne l'effectif, l'épuisement moyen, et le dernier ordre de l'officier. Le détail
s'affiche dans l'**Output Log** (Window → Output Log, filtre `LogAutoBattler`).

La bataille se termine quand un camp n'a plus aucun soldat qui tient, ou quand 80 % de ses
survivants sont en fuite (réglable : RoutFraction).
Le bilan s'affiche à l'écran.

## Régler le combat sans recompiler

Toutes les valeurs du comportement (vision, épuisement, officier, combat…) sont dans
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
