# Bibliothèque 3D — pilote BFC

Le visualiseur ouvre par défaut les six modèles sélectionnés pour Rupture. La berline, le break et le SUV sont adaptés au stationnement. Le garage et l’entrepôt correspondent aux zones artisanales. La maison à colombages est réservée aux sites où ce type d’architecture est documenté. Les niveaux retenus sont hébergés dans `selection/` et vérifiés par rapport aux empreintes SHA-256 publiées par Tevy. Le menu permet aussi de consulter le catalogue complet et d’ouvrir un GLB local.

## Test
Servir le dépôt par HTTP (par exemple `python -m http.server 8000` à la racine) et ouvrir `http://localhost:8000/bfc/bibliotheque-3d/`. Le visualiseur charge Three.js, Meshopt et le décodeur KTX2 via jsDelivr. Le fichier local est lu dans le navigateur.

## Intégration dans le jeu (prochaine étape)
Le fichier BFC actuel est un HTML autonome de plus de 26 millions de caractères, avec Three.js, Rapier et GLTFLoader. La fonction `attachImportedCar(model,c)` décode actuellement des GLB embarqués puis appelle `mountImportedCar`. Cette dernière applique les matrices aux géométries et adapte la finition ; elle ne doit pas recevoir un véhicule à pièces mobiles sans adapter la séparation des roues, pivots, portes et matériaux. Préserver la physique, le gabarit et les collisions existants.

- Externaliser progressivement les ressources plutôt que d'ajouter des chaînes base64.
- Charger uniquement les modèles validés ; configurer MeshoptDecoder et KTX2Loader sur le chargeur du jeu, avec la même version de Three.js que le jeu.
- Tester une voiture en garage avant de la rendre pilotable. Préserver la voiture de secours.
- Tester un bâtiment sur une véritable empreinte géographique avant la généralisation ; adapter les collisions séparément.
- Ne pas présenter Cesium Man comme photoréaliste : c'est un personnage de test animé.
- Valider les LOD, la mémoire et le chargement asynchrone sur une zone pilote, puis mesurer avant d'étendre.
- Vérifier chaque licence, conserver les crédits, et n'utiliser les fichiers distants en production qu'après vérification de leur disponibilité et des conditions d'hébergement.

## Sources
Les modèles Tevy sont annoncés CC0 1.0 : https://github.com/iruizsalinas/tevy. Les versions sont épinglées dans le catalogue. Le personnage Cesium Man est sous CC BY 4.0, hors marques et logos : https://github.com/KhronosGroup/glTF-Sample-Assets/blob/main/Models/CesiumMan/LICENSE.md.
