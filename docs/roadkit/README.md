# Validation RoadKit France

Le comparatif A6 près de Chalon-sur-Saône reprend le même point de vue et la même BMW 116i avant et après l’intégration. Le point de départ est le commit `79d3f10` de la branche qui ajoute la réapparition sur la route. Le scénario de nuit baisse l’éclairage et place un projecteur à hauteur de phares pour vérifier la réaction des panneaux.

| Éclairage et caméra | Avant | Après |
| --- | --- | --- |
| Jour, extérieur | [Capture](a6-avant-jour-exterieur.png) | [Capture](a6-apres-jour-exterieur.png) |
| Jour, cockpit | [Capture](a6-avant-jour-cockpit.png) | [Capture](a6-apres-jour-cockpit.png) |
| Nuit, extérieur | [Capture](a6-avant-nuit-exterieur.png) | [Capture](a6-apres-nuit-exterieur.png) |
| Nuit, cockpit | [Capture](a6-avant-nuit-cockpit.png) | [Capture](a6-apres-nuit-cockpit.png) |

### Échangeur A36/A39 et modèles

- Dole et Authume, [extérieur](a36-a39-jour-exterieur.png) et [cockpit](a36-a39-jour-cockpit.png).
- Catalogue des 79 familles, [planche 1](catalogue-1.png), [planche 2](catalogue-2.png) et [planche 3](catalogue-3.png).

### Contrôles

- Vérification du GLB, des pivots, des attributs PBR, des références de placement et des 108 tuiles. Les maxima sont de 1 768, 440 et 196 triangles par variante, du LOD proche au LOD éloigné.
- 653 tronçons enrichis dans la tuile pilote A6 et zéro intrusion des nouvelles glissières au contrôle des milieux de segment. Vérification des profils métalliques et béton par rayons dans Rapier, de la réapparition avec R et avec Y, et de la sortie et du retour dans la voiture par la croix de direction.
- Chargement de la tuile de l’échangeur A36/A39 et vérification des deux références et des destinations. Le rapport JSON donne les libellés et les [mesures brutes](mesures.json).
- Le banc Rapier du dépôt passe le choc contre un mur, la réinitialisation et la direction sous accélération. Le pilotage automatisé de **La ligne du Doubs** à Besançon a franchi les 32 portes et terminé premier en 1 min 23,8 s.
- À L’Abergement-Sainte-Colombe, le test de conduite sur 914 m du tracé IGN n’a relevé aucun contact avec le décor. L’écart maximal entre les axes du jeu et du tracé IGN était de 14 cm.

Les mesures de rendu utilisent Microsoft Edge avec SwiftShader et une vue figée de 1 150 × 740 pixels. En extérieur de jour sur l’A6, le rendu passe de 77 à 112 appels et de 1,58 à 1,98 million de triangles. Le temps CPU correspond à l’appel de rendu. La cadence logicielle mesure ce banc fixe et ne permet aucune conclusion sur les performances d’une ROG Ally X.

Un essai supplémentaire avec accélération matérielle sur Intel UHD Graphics 630 en Direct3D 11 donne une médiane d’environ 55 i/s avant et 56 i/s après, sur 35 intervalles d’images à l’arrêt sur le pilote A6. La durée de cet essai permet de vérifier le fonctionnement sur cet ordinateur. Les performances en conduite prolongée et sur ROG Ally X restent à mesurer.

### Couverture

Le comparatif de la préversion 0.5.15-rc1 utilise 39 973 tronçons enrichis, 95 panneaux de sortie et 462,36 km de glissières calculées. Les glissières relevées sont conservées à part. Les modèles de portiques, installations de péage, aires et autres équipements qui manquent d’une implantation vérifiable sont disponibles dans le catalogue. Les [sources et leurs licences](../../bfc/Sources.html) distinguent les données cartographiques et les références techniques.

### Ponts et terre-pleins après le comparatif

- 557,51 km de séparateurs centraux DBA calculés d’après les emprises et les dégagements. Contrôle Rapier d’un séparateur sur l’A6, à 1,46 m du bord de chaussée pour l’axe du dispositif.
- À Dole, passages testés sur et sous l’échangeur A36/A39 avec quatre roues en appui au croisement et 6,57 m entre les axes de chaussée.
- À Chalon, passages testés sur les deux chaussées de l’A6 et sur la D978 en dessous, avec quatre roues en appui au croisement et une rehausse de 6 m.
- Le test de roulage a suivi un parcours de 572 m de l’A6, raccordements compris, avec au moins deux roues en appui après la mise en route. La réapparition a conservé le niveau sur l’A6 et sur la D978.

Le générateur couvre 123 tuiles contenant des profils rehaussés. Les deux points pilotes utilisent des écarts tirés de la BD TOPO IGN. Les autres rehausses et les profils d’approche sont estimés. Les [captures dans le jeu](ponts-separateurs.jpg) montrent l’échangeur de Dole, le passage de la D978 et les séparateurs sur l’A6.
