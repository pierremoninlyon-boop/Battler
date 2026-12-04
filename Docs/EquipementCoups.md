# Équipement, armure et coups

Règles décidées par Pierre le 3 décembre 2026 (document de conception « Équipement, armure et coups »).
Elles remplacent l'armure en couches et matériaux. Les chiffres sont des valeurs de départ, à régler en jouant :
dans le Data Asset `ABBehaviorTuning` (catégories « Blessures », « Armure », « Armes »), dans chaque `ABTroopData`
(catégorie « Équipement ») et, pour les tailles d'armes et les boucliers, dans `Data/ABEquipment.cpp`.

## Le coup

1. Attaque contre défense : le coup porte-t-il ? (`MeleeAttack`, `MeleeDefense`, comme avant.)
2. Il porte : **score de blessure** = tirage 0-100 + expérience de l'attaquant × 20.
3. **Critique** (95 ou plus) : le coup a trouvé une faille. On relance sans armure ; si la relance fait encore 95 ou plus, on relance et on additionne.
4. Sinon on **soustrait** l'armure de la zone (+ bouclier de face, + pavois porté dans le dos ; plafond 75) et l'expérience du défenseur × 20 (+ 5 pour une épée qui pare de face).
5. Le score se lit sur la graduation : effet selon la zone, PV perdus. À 0 PV, ou au dernier palier : hors de combat.

Flèches : le tirage 0-100 est multiplié par énergie / 90 J (au plus × 1,2), sans bonus d'expérience. Le bouclier les arrête physiquement s'il est sur le trajet ; sinon pas de bonus de bouclier.

## Graduation

| Score (PV perdus) | Tête | Torse | Bras | Jambes |
|---|---|---|---|---|
| 0-14 (0) | Rien | Rien | Rien | Rien |
| 15-29 (5) | Secoué 1 s | Recule d'un pas | Garde baissée 1 s | Trébuche, ralenti 2 s |
| 30-49 (15) | Sonné 3 s | Souffle coupé, recule 2 s | Frappe −30 % 10 s | Ralenti −30 % 10 s |
| 50-69 (30) | Sonné 6 s, saigne | Plaie, saigne | Bras blessé −50 %, saigne | Boite −50 %, saigne |
| 70-84 (50) | À terre 10 s, saigne fort | Plaie grave, se replie | Lâche bouclier, sinon arme (dague) | Tombe, se traîne |
| 85+ (80) | Hors de combat, 30 % de mourir | Hors de combat | Hors de combat | Hors de combat |

Hache : PV perdus × 1,25. Saignement grave (≥ 1 PV/s) : il sort de la ligne se bander 12 s.

## Armure

Un seul score 0-75 par zone. Chaque soldat : moyenne de sa troupe × `ArmorQuality` ± 15 au hasard, zone par zone ; sous 10, nue.

| Troupe | Tête | Torse | Bras | Jambes |
|---|---|---|---|---|
| Homme d'armes | 60 | 55 | 40 | 20 |
| Lancier | 45 | 35 | 20 | 10 |
| Cavalerie légère | 35 | 30 | 15 | 10 |
| Archer | 30 | 20 | 5 | 0 |

- Poids = somme des 4 zones ÷ 10, + bouclier, + pavois porté : % de vitesse en moins.
- Tête à 50 ou plus : casque fermé, vision −20 %.

### Armure abîmée

Chance = points arrêtés ÷ 10 en % ; ÷ 2 si la zone est à 50 ou plus ; masse × 2.
Permanent 60 % (−1 à −4), temporaire 30 % (−20 jusqu'à réparation : 10 s à l'écart de la mêlée),
gênant 10 % (tête : vision −40 % ; bras : frappe −25 % ; jambes : vitesse −20 % ; torse : vitesse −10 %, en attendant la fatigue).
À l'écart, il peut retirer une pièce gênante (plus souvent s'il est expérimenté) : la zone garde un quart de son armure.

## Armes

| Taille | Allonge | Bouclier possible |
|---|---|---|
| Courte (dague, coutelas) | 0,5 m | oui |
| Une main (épée, masse, hache d'arme) | 1 m | oui |
| Deux mains (épée longue, grande hache) | 1,5 m | non |
| Hast (vouge, bec, guisarme) | 2,2 m | non |
| Lance (lance, pique) | 3 m | non |

Le plus long frappe en premier. Hast et lance sous la moitié de leur allonge : attaque × 0,5.
Modificateurs : épée (coups 20 % plus rapides, −5 au score des coups parés de face), masse (abîme l'armure × 2),
hache (use les boucliers × 2, PV × 1,25).

Chaque troupe a une liste d'armes avec des poids (`WeaponOptions`). Plus un soldat est armuré, plus il prend une arme à deux mains
ou d'hast ; la préférence du joueur au recrutement (`PreferredSize`) multiplie le poids de cette taille par 3.

## Boucliers et pavois

| Bouclier | Tête, torse, bras | Jambes | Poids | Solidité |
|---|---|---|---|---|
| Bocle | +10 | — | 0,5 | 30 |
| Targe | +20 | — | 1,5 | 60 |
| Écu | +25 | +10 | 2 | 80 |

Seulement face à l'attaquant (60°), avec une arme courte ou à une main ; moins il est armuré, plus il en prend un.
Il perd la moitié des points qu'il arrête (hache × 2, flèche plantée −2) ; à 0 il casse.

Pavois : porté dans le dos, +40 contre ce qui vient de derrière (poids 4). Posé (3 s) quand le tireur s'arrête pour tirer :
il arrête les projectiles (solidité 150), pas les coups, ne bloque pas le passage. Un ennemi qui le touche le renverse ;
son tireur le relève (3 s), le reprend sur le dos pour bouger (3 s), ou l'abandonne s'il part en hâte.
Aucune troupe de démonstration n'en porte (`PaviseChance` = 0) : il viendra avec les arbalétriers.
