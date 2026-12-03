# Armure, PV et blessures

Règles décidées par Pierre le 3 décembre 2026. Les chiffres sont des valeurs de départ, à régler en jouant
(dans `Data/ABEquipment.cpp` pour le matériel, dans le Data Asset `ABBehaviorTuning`, catégorie « Blessures », pour le reste).

## Équipement

- Aucun soldat n'est équipé pareil. L'arme principale de la troupe est fournie à tous (épée, lance, arc).
- Le reste s'achète, soldat par soldat : budget = budget moyen de la troupe ± un écart au hasard
  (hommes d'armes 90 ± 35 %, archers 25 ± 40 %).
- Chaque troupe a une liste de priorités ; deux pièces voisines peuvent s'inverser (25 % de chance).
  On achète dans l'ordre ce qu'on peut payer, une pièce trop chère est sautée.
- Plus tard : constitution d'armée par curseurs (arme principale, expérience, qualité du matériel),
  sans voir le détail de l'équipement avant la bataille. Pour les tests : soldats moyens.

Pièces : gambison, cale, chausses rembourrées (rembourré) ; haubergeon, camail, chausses de maille (maille) ;
chapel de fer, bassinet, brigandine, bras d'armure, harnois de jambes (plates). Armes d'appoint : dague, épée courte, maillet.

## Zones et armure

- 4 zones : tête, torse, bras, jambes. Les PV sont globaux ; la zone choisit l'armure, le handicap,
  et multiplie les dégâts (tête × 1,5, torse × 1, bras × 0,6, jambes × 0,7).
- L'armure est faite de couches, de l'extérieur (plates) vers l'intérieur (gambison). Chaque couche retire une part fixe
  du coup selon son matériau et le type de coup, puis s'use de ce qu'elle a arrêté.

| Dégâts arrêtés | Taille | Estoc | Contondant | Défauts |
|---|---|---|---|---|
| Rembourré | 5 | 4 | 6 | aucun |
| Maille | 14 | 7 | 3 | 4 % |
| Plates | 25 | 22 | 9 | 12 % |

- Défauts de l'armure : un coup peut passer sous une couche rigide (aisselle, visière). Chance = défaut du matériau
  × (1 pour l'estoc, 0,3 sinon) × (0,5 + expérience + habileté de l'arme ; la dague est la meilleure).

## Où porte le coup

- Corps à corps : poids de base par zone × préférence de l'arme × (1 + expérience × 3 × faiblesse de la zone), puis hasard.
  Un vétéran vise donc plus souvent la zone la moins protégée, et choisit plus souvent le coup (taille ou estoc) qui passe le mieux.
- Flèches : la zone dépend de la hauteur où la flèche entre dans le corps. Une flèche est un coup d'estoc.

## Blessures

- Jambes : le soldat ralentit (jusqu'à −70 %).
- Bras : il frappe et pare moins bien (jusqu'à −60 %) ; un archer vise moins bien.
- Tête : il est sonné quelques secondes (ne frappe plus, se défend mal, titube). Un coup contondant sonne même à travers le casque.
- Saignement : la taille et l'estoc font saigner, pas le contondant. Une petite plaie se referme seule.
  Une plaie grave (≥ 1 PV/s) fait sortir le soldat de la ligne : il se bande 12 s à l'écart, puis revient.

## À 0 PV

- Le soldat tombe, hors de combat. Il survit à la bataille, sauf si un ennemi qui n'a plus personne debout
  à frapper l'achève (30 % de chance par coup possible). Le bilan de fin compte morts et hors de combat séparément.
