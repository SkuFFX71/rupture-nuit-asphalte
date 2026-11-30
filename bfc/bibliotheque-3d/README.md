# Bibliothèque 3D — pilote BFC

Cette branche ajoute un visualiseur autonome à `bfc/bibliotheque-3d/index.html` et un catalogue JSON. Elle ne modifie pas `bfc/index.html`, la physique, la carte ni le déploiement stable. Les GLB sont référencés à distance, pas vendus ni copiés dans Git.

## Test
Servir le dépôt par HTTP (par exemple `python -m http.server 8000` à la racine) et ouvrir `http://localhost:8000/bfc/bibliotheque-3d/`. Choisir un modèle, puis LOD 0/1/2. Vérifier WebGL, requêtes CORS, animation et textures sur Safari et PC. Le GLB local est chargé en mémoire sans être envoyé. Aucun test navigateur n'a été exécuté à la création de cette branche.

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
