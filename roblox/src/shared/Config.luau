-- Réglages du jeu : voitures, épreuves, rivaux, police, économie.
-- Les voitures et les rivaux sont fictifs. Modifie les valeurs ici pour équilibrer le jeu.

local Config = {}

-- 1 stud/s ≈ 1,008 km/h (1 stud ≈ 0,28 m)
Config.KMH_PER_STUD = 1.008
Config.METERS_PER_STUD = 0.28

local function P(x, z)
	return Vector3.new(x, 0, z)
end

------------------------------------------------------------------------
-- Voitures (topSpeed en km/h, accel en studs/s², grip = coefficient d'adhérence)
------------------------------------------------------------------------
Config.Cars = {
	{ id = "citadine", name = "Citadine GT", price = 0, topSpeed = 140, accel = 30, grip = 1.0, color = Color3.fromRGB(215, 218, 225) },
	{ id = "compacte", name = "Compacte RS", price = 4000, topSpeed = 165, accel = 36, grip = 1.1, color = Color3.fromRGB(40, 110, 220) },
	{ id = "coupe", name = "Coupé Nocturne", price = 12000, topSpeed = 190, accel = 44, grip = 1.2, color = Color3.fromRGB(200, 30, 40), spoiler = true },
	{ id = "sportive", name = "Sportive R", price = 25000, topSpeed = 215, accel = 52, grip = 1.3, color = Color3.fromRGB(245, 200, 30), spoiler = true },
	{ id = "supercar", name = "Supercar V8", price = 50000, topSpeed = 245, accel = 62, grip = 1.45, color = Color3.fromRGB(255, 120, 20), spoiler = true },
}

function Config.carById(id)
	for _, car in ipairs(Config.Cars) do
		if car.id == id then
			return car
		end
	end
	return nil
end

------------------------------------------------------------------------
-- Conduite
------------------------------------------------------------------------
Config.Driving = {
	brakeDecel = 95, -- studs/s²
	reverseSpeed = 35, -- studs/s
	coastDecel = 12, -- décélération sans gaz
	maxSteerDeg = 32, -- braquage à l'arrêt
	minSteerDeg = 7, -- braquage à vitesse maximale
	handbrakeRearGrip = 0.3, -- adhérence arrière au frein à main (drift)
}

------------------------------------------------------------------------
-- Épreuves : une par rival, du 6e (le plus facile) au 1er.
-- points[1] = départ ; les autres sont les balises dans l'ordre.
-- Pour un circuit (laps > 1), le dernier point est égal au premier.
-- rivalSpeed = vitesse moyenne du rival en studs/s, qui fixe son chrono.
------------------------------------------------------------------------
Config.Races = {
	{
		id = "ville", name = "Sprint en ville", rival = "Le Bleu", rank = 6, laps = 1, rivalSpeed = 52, reward = 1500,
		points = { P(-100, 0), P(-200, 0), P(-200, -400), P(-600, -400), P(-600, -800), P(-200, -800), P(-200, -600), P(0, -600) },
	},
	{
		id = "grandtour", name = "Grand Tour", rival = "Mécano", rank = 5, laps = 1, rivalSpeed = 78, reward = 3000,
		points = { P(0, -800), P(800, -800), P(800, 800), P(-800, 800), P(-800, -800), P(-100, -800) },
	},
	{
		id = "cote", name = "Route de la Côte", rival = "Marée", rank = 4, laps = 1, rivalSpeed = 70, reward = 5000,
		points = { P(0, 200), P(0, 400), P(150, 300), P(300, 450), P(450, 300), P(600, 500), P(800, 400), P(800, 800), P(0, 800) },
	},
	{
		id = "foret", name = "Traversée de la forêt", rival = "Le Forestier", rank = 3, laps = 1, rivalSpeed = 76, reward = 8000,
		points = { P(-800, 300), P(-800, 500), P(-600, 300), P(-400, 550), P(-200, 300), P(0, 500), P(0, 0) },
	},
	{
		id = "collines", name = "Circuit des Collines", rival = "Lame", rank = 2, laps = 2, rivalSpeed = 86, reward = 12000,
		points = { P(0, -300), P(200, -200), P(350, -450), P(550, -300), P(650, -600), P(800, -500), P(800, 0), P(0, 0), P(0, -300) },
	},
	{
		id = "finale", name = "La Rupture", rival = "Le Méridien", rank = 1, laps = 1, rivalSpeed = 98, reward = 25000,
		points = {
			P(0, 0), P(-200, 0), P(-200, -800), P(-800, -800), P(-800, 500), P(-600, 300), P(-400, 550), P(-200, 300),
			P(0, 500), P(0, 400), P(150, 300), P(300, 450), P(450, 300), P(600, 500), P(800, 400), P(800, -500),
			P(650, -600), P(550, -300), P(350, -450), P(200, -200), P(0, -300), P(0, 0),
		},
	},
}

Config.Race = {
	checkpointRadius = 34, -- studs
	countdown = 3, -- secondes
	leaveCarTimeout = 4, -- secondes hors de la voiture avant abandon
}

-- Calcule les balises (tours compris), la longueur et le chrono de chaque rival
for i, race in ipairs(Config.Races) do
	race.order = i
	local cps = {}
	for _ = 1, race.laps do
		for j = 2, #race.points do
			table.insert(cps, race.points[j])
		end
	end
	race.checkpoints = cps
	race.perLap = #race.points - 1
	local length, prev = 0, race.points[1]
	for _, c in ipairs(cps) do
		length += (c - prev).Magnitude
		prev = c
	end
	race.length = length
	race.rivalTime = math.floor(length / race.rivalSpeed * 10 + 0.5) / 10
end

------------------------------------------------------------------------
-- Police
------------------------------------------------------------------------
Config.Police = {
	speedLimitKmh = 95, -- au-delà, excès de vitesse si une patrouille te voit
	sightDistance = 160, -- studs
	patrolSpeed = 45, -- studs/s
	chaseSpeed = 118, -- studs/s (≈ 119 km/h) : une voiture plus rapide peut la semer
	escapeDistance = 380, -- studs (≈ 106 m)
	escapeTime = 12, -- secondes hors de portée pour semer la police
	bustDistance = 28,
	bustSpeed = 18, -- si tu roules moins vite que ça près de la police…
	bustTime = 2.5, -- …pendant ce temps, tu es arrêté
	fine = 600,
	escapeBonus = 700,
	cooldown = 20, -- secondes de répit après une poursuite
}

------------------------------------------------------------------------
-- Monde et économie
------------------------------------------------------------------------
Config.World = {
	startClock = 20.5, -- on commence de nuit
	dayLengthSeconds = 1440, -- une journée complète en 24 minutes
}

Config.Economy = {
	startMoney = 1000,
	lossShare = 0.25, -- part de la prime si le rival n'est pas battu
	repeatShare = 0.5, -- part de la prime contre un rival déjà battu
}

return Config
