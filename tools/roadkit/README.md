# RoadKit France

Le catalogue associe 93 familles à trois niveaux de détail. Les modèles ont été créés dans Blender 5.2.3 à partir de profils, tôles, tubes et pièces paramétriques. Le fichier `roadkit.blend` contient les sources et les images originales de matériaux. Le GLB est une bibliothèque partagée, avec des matériaux métalliques et diélectriques, des UV et des cartes de normales pour les surfaces concernées.

Le jeu utilise les voies séparées d’origine. Le calage avec OpenStreetMap apporte les voies par sens lorsqu’elles sont renseignées et les bretelles. Le shader place les lignes longitudinales avec des distances métriques et réserve la place disponible aux accotements. Les zébras et les joints de pont ajoutés sont des éléments de rendu. Les profils de tablier sont chargés séparément pour les ouvrages reconstruits.

Les directions, numéros de sortie et implantations cartographiées proviennent d’OpenStreetMap. Les glissières déjà relevées utilisent les nouveaux profils. Les glissières complémentaires sont déduites des deux chaussées et des emprises de pont signalées, avec contrôle du dégagement et exclusion des rails déjà cartographiés. Ce sont des propositions de placement pour le jeu. Les équipements dont l’implantation est inconnue restent disponibles dans le catalogue. La barrière animée est limitée aux voies de péage identifiées et suffisamment étroites. Les dimensions sans mesure publiée sont des approximations artistiques.

Les modèles ponctuels sont fusionnés par matériau au chargement, puis instanciés par cellules de 320 m. Les cellules proches utilisent le détail fin et les deux niveaux simplifiés prennent le relais au-delà de 490 m et de 1 050 m. Les cellules à plus de 2 050 m ne sont plus affichées. Les glissières et panneaux sont groupés par tuile, les collisions Rapier sont simplifiées et suivent les volumes utiles. Les vis et les marquages ont un rôle visuel.

## Reproduction

Depuis la racine du dépôt avec Blender, Node et Python. Le traitement des données utilise osmium, pyproj et Shapely.

```text
blender -b -t 4 --python-exit-code 1 -P tools/roadkit/build_models.py -- bfc/roadkit
python tools/roadkit/build_data.py bfc/data <dossier-des-extraits-Geofabrik>
python tools/roadkit/build_traffic.py bfc/data <dossier-des-extraits-Geofabrik>
python tools/roadkit/build_bridges.py bfc/data
node tools/roadkit/integrate.mjs
python tools/roadkit/verify.py
node tools/test-bfc-physics.mjs
python bfc/serve.py --port 8775
```

Le comparatif utilise le serveur du jeu et celui du commit de départ `79d3f10`, sur le port 8774. Le script ci-dessous demande Playwright et Microsoft Edge. Il enregistre les vues extérieures et cockpit de jour et de nuit, les planches des modèles et les mesures de rendu.

```text
python tools/roadkit/browser_test.py --output captures
```

Les références consultées figurent dans `reference-credits.json`. Les photographies restent en dehors du jeu. Les sources techniques et les licences sont détaillées dans [Sources.html](../../bfc/Sources.html).

Le module galvanisé `gs4-meshy.glb` provient d’une génération Meshy 6 Lite, avec une image de référence du profil GS4 du catalogue. Le script suivant transforme le GLB téléchargé en trois niveaux de détail et ajoute les cartes PBR. Le fichier `gs4-meshy.json` donne les extrémités des 13 modules qui composent les 52 m ajoutés à l’accotement de l’A6 près de Chalon. Le positionnement est estimé à partir du tracé. Les modules et leurs collisions suivent la pente.

```text
blender -b --python-exit-code 1 -P tools/roadkit/prepare_meshy_rail.py -- tools/roadkit/gs4-meshy-source.glb bfc/roadkit/gs4-meshy.glb
```

### Signalisation de circulation

Les nœuds OpenStreetMap sont raccordés aux approches des routes du jeu. Le poteau est conservé à sa position cartographiée lorsqu’elle est suffisamment en retrait. Les nœuds placés au milieu d’une voie sont représentés sur un accotement dégagé. Le manifeste `bfc/data/traffic/manifest.json` recense les types identifiés, les modèles installés et les repères ambigus ou non pris en charge.

Les feux d’un même groupe alternent par axe de circulation, avec 25 secondes de vert, 3 secondes de jaune et 2 secondes de rouge pour libérer le carrefour. Le regroupement et les durées sont des réglages du jeu. Le test dans Edge à Dijon a contrôlé huit têtes sur un cycle complet, une seule lampe allumée par tête, aucun vert simultané sur les deux axes et le changement d’état à l’arrêt. Voir les [trois phases en jeu](../../docs/roadkit/dijon-cycle-feux.jpg).

### Ponts et séparateurs des autoroutes

Les séparateurs DBA utilisent un profil symétrique, avec un contrôle de largeur et de dégagement sur chaque tronçon. Le calcul laisse la place aux glissières relevées, aux bretelles et aux chaussées rapprochées. Les piles de pont sont ajoutées aux emplacements qui dégagent la route inférieure.

Le calcul des ponts repère les chaussées qui se croisent avec une indication de pont dans le réseau routier. Il remplace la surface concernée par un tablier et des raccordements en pente. Les roues utilisent le tablier Rapier lorsqu’il se trouve sous leur rayon. La voie inférieure garde son propre sol. Les écarts de niveau aux points pilotes près de Dole et de Chalon utilisent les différences mesurées dans la BD TOPO de l’IGN. Les autres rehausses et les raccordements sont des estimations pour le jeu.

Les captures du pilote A6, les vues de l’échangeur A36/A39, les trois planches et les résultats des contrôles sont regroupés dans le [rapport de validation](../../docs/roadkit/README.md).
