-- Rupture · version Roblox : installateur pour Roblox Studio (fichier généré par tools/build_installer.py).
-- 1. Ouvre une place vide (modèle « Baseplate »).
-- 2. Affichage > Barre de commande (View > Command Bar).
-- 3. Colle tout ce fichier dans la barre de commande et appuie sur Entrée.
-- 4. Clique sur Jouer (F5).

local function install(parent, name, className, source)
	local script = Instance.new(className)
	script.Name = name
	script.Source = source
	script.Parent = parent
end

local function freshFolder(parent)
	local old = parent:FindFirstChild("Rupture")
	if old then old:Destroy() end
	local folder = Instance.new("Folder")
	folder.Name = "Rupture"
	folder.Parent = parent
	return folder
end

local dossier_shared = freshFolder(game:GetService("ReplicatedStorage"))
install(dossier_shared, "ClientState", "ModuleScript", [=[
-- État partagé entre les LocalScripts du joueur (le même module est renvoyé à chaque require côté client).
return {
	inCar = false,
	speedKmh = 0,
	carName = "",
	handbrake = false,
}
]=])
install(dossier_shared, "Config", "ModuleScript", [=[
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
]=])
install(dossier_shared, "Roads", "ModuleScript", [=[
-- Réseau routier du Méridien (version Roblox simplifiée).
-- Toutes les routes sont plates (y = 0) ; la chaussée fait WIDTH studs de large.
-- 1 stud ≈ 0,28 m : la carte fait environ 450 m de côté entre les bords du périphérique.

local Roads = {}

Roads.WIDTH = 40
Roads.TOP = 1 -- hauteur du dessus de la chaussée

local function P(x, z)
	return Vector3.new(x, 0, z)
end
Roads.P = P

-- lights = true : lampadaires le long de la route
Roads.Lines = {
	{ name = "Périphérique", lights = true, points = { P(-800, -800), P(800, -800), P(800, 800), P(-800, 800), P(-800, -800) } },
	{ name = "Avenue Nord-Sud", lights = true, points = { P(0, -800), P(0, 800) } },
	{ name = "Avenue Est-Ouest", lights = true, points = { P(-800, 0), P(800, 0) } },
	{ name = "Route de la Côte", points = { P(0, 400), P(150, 300), P(300, 450), P(450, 300), P(600, 500), P(800, 400) } },
	{ name = "Route des Collines", points = { P(0, -300), P(200, -200), P(350, -450), P(550, -300), P(650, -600), P(800, -500) } },
	{ name = "Route de la Forêt", points = { P(-800, 500), P(-600, 300), P(-400, 550), P(-200, 300), P(0, 500) } },
}

-- Quadrillage de la ville (quart sud-ouest)
for _, c in ipairs({ -600, -400, -200 }) do
	table.insert(Roads.Lines, { name = "Rue " .. -c, points = { P(c, -800), P(c, 0) } })
	table.insert(Roads.Lines, { name = "Boulevard " .. -c, points = { P(-800, c), P(0, c) } })
end

Roads.Segments = {}
for _, line in ipairs(Roads.Lines) do
	for i = 1, #line.points - 1 do
		table.insert(Roads.Segments, { a = line.points[i], b = line.points[i + 1], line = line })
	end
end

-- Point de route le plus proche : renvoie (point, direction unitaire du tronçon, distance horizontale)
function Roads.nearest(pos)
	local p = Vector3.new(pos.X, 0, pos.Z)
	local best, bestDir, bestD = nil, nil, math.huge
	for _, s in ipairs(Roads.Segments) do
		local ab = s.b - s.a
		local t = math.clamp((p - s.a):Dot(ab) / ab:Dot(ab), 0, 1)
		local q = s.a + ab * t
		local d = (p - q).Magnitude
		if d < bestD then
			best, bestDir, bestD = q, ab.Unit, d
		end
	end
	return best, bestDir, bestD
end

function Roads.distance(pos)
	local _, _, d = Roads.nearest(pos)
	return d
end

return Roads
]=])

local dossier_server = freshFolder(game:GetService("ServerScriptService"))
install(dossier_server, "CarFactory", "ModuleScript", [=[
-- Construit une voiture à partir de pièces simples.
-- La physique (suspension, adhérence, moteur) est calculée par le client du conducteur
-- dans CarController : le châssis est la seule pièce qui a une masse et des collisions.

local CollectionService = game:GetService("CollectionService")

local CarFactory = {}

CarFactory.WHEEL_RADIUS = 1.5
CarFactory.SUSPENSION_REST = 1.0

local BLACK = Color3.fromRGB(22, 22, 26)

local function newPart(className, props)
	local part = Instance.new(className)
	part.TopSurface = Enum.SurfaceType.Smooth
	part.BottomSurface = Enum.SurfaceType.Smooth
	for k, v in pairs(props) do
		part[k] = v
	end
	return part
end

function CarFactory.build(def, player, kmhPerStud)
	local model = Instance.new("Model")
	model.Name = "Voiture_" .. player.Name

	local chassis = newPart("Part", {
		Name = "Chassis",
		Size = Vector3.new(7, 1.6, 14),
		CFrame = CFrame.new(),
		Color = def.color,
		Material = Enum.Material.SmoothPlastic,
		CustomPhysicalProperties = PhysicalProperties.new(0.6, 0.25, 0, 1, 1),
	})
	chassis.Parent = model
	model.PrimaryPart = chassis

	-- Pièce décorative soudée au châssis (sans masse ni collision)
	local function attach(className, name, size, cframe, props)
		local part = newPart(className, {
			Name = name,
			Size = size,
			CFrame = cframe,
			Massless = true,
			CanCollide = false,
			CanTouch = false,
			CanQuery = false,
		})
		for k, v in pairs(props or {}) do
			part[k] = v
		end
		local weld = Instance.new("WeldConstraint")
		weld.Part0 = chassis
		weld.Part1 = part
		weld.Parent = part
		part.Parent = model
		return part
	end

	attach("Part", "Habitacle", Vector3.new(6.2, 2.8, 6.6), CFrame.new(0, 2.2, 1.2), {
		Color = Color3.fromRGB(18, 22, 30),
		Material = Enum.Material.Glass,
		Transparency = 0.35,
	})
	attach("Part", "Toit", Vector3.new(6.0, 0.3, 5.6), CFrame.new(0, 3.75, 1.4), { Color = def.color, Material = Enum.Material.SmoothPlastic })
	attach("Part", "PareChocsAvant", Vector3.new(7.2, 0.8, 0.6), CFrame.new(0, -0.4, -7.0), { Color = BLACK })
	attach("Part", "PareChocsArriere", Vector3.new(7.2, 0.8, 0.6), CFrame.new(0, -0.4, 7.0), { Color = BLACK })

	if def.spoiler then
		attach("Part", "Aileron", Vector3.new(6.6, 0.25, 1.4), CFrame.new(0, 2.3, 6.3), { Color = BLACK })
		attach("Part", "MatAileronG", Vector3.new(0.3, 1.5, 0.5), CFrame.new(-2.4, 1.5, 6.3), { Color = BLACK })
		attach("Part", "MatAileronD", Vector3.new(0.3, 1.5, 0.5), CFrame.new(2.4, 1.5, 6.3), { Color = BLACK })
	end

	for _, x in ipairs({ -2.5, 2.5 }) do
		local headlight = attach("Part", "Phare", Vector3.new(1.6, 0.5, 0.2), CFrame.new(x, 0.25, -7.05), {
			Material = Enum.Material.Neon,
			Color = Color3.fromRGB(255, 244, 214),
		})
		local spot = Instance.new("SpotLight")
		spot.Face = Enum.NormalId.Front
		spot.Range = 70
		spot.Angle = 60
		spot.Brightness = 4
		spot.Color = Color3.fromRGB(255, 240, 210)
		spot.Shadows = false
		spot.Parent = headlight
		CollectionService:AddTag(spot, "NightLight")

		attach("Part", "Feu", Vector3.new(1.6, 0.4, 0.2), CFrame.new(x, 0.25, 7.05), {
			Material = Enum.Material.Neon,
			Color = Color3.fromRGB(200, 15, 25),
		})
	end

	-- Siège conducteur à gauche, enfoncé dans le châssis pour que la tête tienne sous le toit
	local seat = newPart("VehicleSeat", {
		Name = "Siege",
		Size = Vector3.new(2, 0.6, 2),
		CFrame = CFrame.new(-1.4, 0.1, 1.2),
		Transparency = 1,
		Massless = true,
		CanCollide = false,
		MaxSpeed = 0,
		Torque = 0,
		TurnSpeed = 0,
		HeadsUpDisplay = false,
	})
	local seatWeld = Instance.new("WeldConstraint")
	seatWeld.Part0 = chassis
	seatWeld.Part1 = seat
	seatWeld.Parent = seat
	seat.Parent = model

	-- Roues : visuelles, positionnées chaque image par le client via la soudure « Suspension »
	local wheels = {
		{ "RoueAVG", -3.3, -4.6, true },
		{ "RoueAVD", 3.3, -4.6, true },
		{ "RoueARG", -3.3, 4.6, false },
		{ "RoueARD", 3.3, 4.6, false },
	}
	for _, w in ipairs(wheels) do
		local offset = Vector3.new(w[2], -0.8, w[3]) -- point d'ancrage sous le châssis
		local rest = CFrame.new(offset - Vector3.new(0, CarFactory.SUSPENSION_REST, 0))
		local wheel = newPart("Part", {
			Name = w[1],
			Shape = Enum.PartType.Cylinder,
			Size = Vector3.new(1.4, CarFactory.WHEEL_RADIUS * 2, CarFactory.WHEEL_RADIUS * 2),
			CFrame = rest,
			Color = BLACK,
			Material = Enum.Material.SmoothPlastic,
			Massless = true,
			CanCollide = false,
			CanTouch = false,
			CanQuery = false,
		})
		local rim = newPart("Part", {
			Name = "Jante",
			Shape = Enum.PartType.Cylinder,
			Size = Vector3.new(1.5, 1.8, 1.8),
			CFrame = rest,
			Color = Color3.fromRGB(170, 175, 185),
			Material = Enum.Material.Metal,
			Massless = true,
			CanCollide = false,
			CanTouch = false,
			CanQuery = false,
		})
		local rimWeld = Instance.new("WeldConstraint")
		rimWeld.Part0 = wheel
		rimWeld.Part1 = rim
		rimWeld.Parent = rim
		rim.Parent = wheel

		local weld = Instance.new("Weld")
		weld.Name = "Suspension"
		weld.Part0 = chassis
		weld.Part1 = wheel
		weld.C0 = rest
		weld.Parent = wheel

		wheel:SetAttribute("Offset", offset)
		wheel:SetAttribute("Front", w[4])
		CollectionService:AddTag(wheel, "CarWheel")
		wheel.Parent = model
	end

	model:SetAttribute("Owner", player.UserId)
	model:SetAttribute("CarId", def.id)
	model:SetAttribute("CarName", def.name)
	model:SetAttribute("TopSpeed", def.topSpeed / kmhPerStud)
	model:SetAttribute("Accel", def.accel)
	model:SetAttribute("Grip", def.grip)
	model:SetAttribute("WheelRadius", CarFactory.WHEEL_RADIUS)
	model:SetAttribute("SuspensionRest", CarFactory.SUSPENSION_REST)

	-- Personne d'autre que le propriétaire ne peut s'asseoir au volant
	seat:GetPropertyChangedSignal("Occupant"):Connect(function()
		local occupant = seat.Occupant
		if occupant and occupant.Parent ~= player.Character then
			task.defer(function()
				local w = seat:FindFirstChild("SeatWeld")
				if w then
					w:Destroy()
				end
			end)
		end
	end)

	return model
end

return CarFactory
]=])
install(dossier_server, "Data", "ModuleScript", [=[
-- Sauvegarde des joueurs (argent, voitures, rivaux battus, records) avec DataStore.
-- Dans Studio, active « Game Settings > Security > Enable Studio Access to API Services »
-- pour tester la sauvegarde ; sinon le jeu marche quand même, sans sauvegarder.

local DataStoreService = game:GetService("DataStoreService")
local Players = game:GetService("Players")
local ReplicatedStorage = game:GetService("ReplicatedStorage")

local Config = require(ReplicatedStorage:WaitForChild("Rupture"):WaitForChild("Config"))

local Data = {}

local store = nil
do
	local ok, result = pcall(function()
		return DataStoreService:GetDataStore("RuptureNuitAsphalte_v1")
	end)
	if ok then
		store = result
	else
		warn("[Rupture] DataStore indisponible, pas de sauvegarde : " .. tostring(result))
	end
end

local profiles = {}
local canSave = {}
local remotes = nil

local function defaults()
	return {
		money = Config.Economy.startMoney,
		owned = { [Config.Cars[1].id] = true },
		selected = Config.Cars[1].id,
		rivals = 0,
		best = {},
	}
end

local function reconcile(saved)
	local profile = defaults()
	if type(saved) ~= "table" then
		return profile
	end
	if type(saved.money) == "number" then
		profile.money = math.max(0, math.floor(saved.money))
	end
	if type(saved.owned) == "table" then
		for id, owned in pairs(saved.owned) do
			if owned and Config.carById(id) then
				profile.owned[id] = true
			end
		end
	end
	if type(saved.selected) == "string" and profile.owned[saved.selected] then
		profile.selected = saved.selected
	end
	if type(saved.rivals) == "number" then
		profile.rivals = math.clamp(math.floor(saved.rivals), 0, #Config.Races)
	end
	if type(saved.best) == "table" then
		for id, t in pairs(saved.best) do
			if type(t) == "number" then
				profile.best[id] = t
			end
		end
	end
	return profile
end

local function key(player)
	return "joueur_" .. player.UserId
end

function Data.init(remoteFolder)
	remotes = remoteFolder
end

function Data.get(player)
	return profiles[player]
end

function Data.waitFor(player, timeout)
	local started = os.clock()
	while not profiles[player] and player.Parent and os.clock() - started < (timeout or 15) do
		task.wait(0.1)
	end
	return profiles[player]
end

function Data.changed(player)
	local profile = profiles[player]
	if not profile then
		return
	end
	local stats = player:FindFirstChild("leaderstats")
	if stats then
		stats.Argent.Value = profile.money
		stats.Rivaux.Value = profile.rivals
	end
	if remotes then
		remotes.Profile:FireClient(player, profile)
	end
end

function Data.addMoney(player, amount)
	local profile = profiles[player]
	if not profile then
		return 0
	end
	local before = profile.money
	profile.money = math.max(0, math.floor(profile.money + amount))
	Data.changed(player)
	return profile.money - before
end

function Data.load(player)
	local stats = Instance.new("Folder")
	stats.Name = "leaderstats"
	local money = Instance.new("IntValue")
	money.Name = "Argent"
	money.Parent = stats
	local rivals = Instance.new("IntValue")
	rivals.Name = "Rivaux"
	rivals.Parent = stats
	stats.Parent = player

	local saved, loaded = nil, store == nil
	if store then
		for attempt = 1, 3 do
			local ok, result = pcall(function()
				return store:GetAsync(key(player))
			end)
			if ok then
				saved, loaded = result, true
				break
			end
			warn(("[Rupture] Chargement échoué (%d/3) pour %s : %s"):format(attempt, player.Name, tostring(result)))
			task.wait(2)
		end
	end
	if not player.Parent then
		return
	end
	-- Si le chargement a échoué, on ne sauvegarde pas pour ne pas écraser la vraie partie.
	canSave[player] = store ~= nil and loaded
	profiles[player] = reconcile(saved)
	Data.changed(player)
end

function Data.save(player)
	local profile = profiles[player]
	if not (store and profile and canSave[player]) then
		return
	end
	local ok, err = pcall(function()
		store:SetAsync(key(player), profile)
	end)
	if not ok then
		warn("[Rupture] Sauvegarde échouée pour " .. player.Name .. " : " .. tostring(err))
	end
end

function Data.release(player)
	Data.save(player)
	profiles[player] = nil
	canSave[player] = nil
end

function Data.start()
	Players.PlayerAdded:Connect(Data.load)
	for _, player in ipairs(Players:GetPlayers()) do
		task.spawn(Data.load, player)
	end
	Players.PlayerRemoving:Connect(Data.release)
	game:BindToClose(function()
		for _, player in ipairs(Players:GetPlayers()) do
			Data.save(player)
		end
	end)
	task.spawn(function()
		while true do
			task.wait(120)
			for _, player in ipairs(Players:GetPlayers()) do
				Data.save(player)
			end
		end
	end)
end

return Data
]=])
install(dossier_server, "Main", "Script", [=[
-- Point d'entrée serveur de Rupture (version Roblox).

local Players = game:GetService("Players")
local ReplicatedStorage = game:GetService("ReplicatedStorage")
local Lighting = game:GetService("Lighting")
local CollectionService = game:GetService("CollectionService")

local shared = ReplicatedStorage:WaitForChild("Rupture")
local Config = require(shared:WaitForChild("Config"))
local Roads = require(shared:WaitForChild("Roads"))

local Data = require(script.Parent:WaitForChild("Data"))
local MapBuilder = require(script.Parent:WaitForChild("MapBuilder"))
local CarFactory = require(script.Parent:WaitForChild("CarFactory"))
local Races = require(script.Parent:WaitForChild("Races"))
local Police = require(script.Parent:WaitForChild("Police"))

------------------------------------------------------------------------
-- Événements réseau
------------------------------------------------------------------------
local old = shared:FindFirstChild("Remotes")
if old then
	old:Destroy()
end
local remotes = Instance.new("Folder")
remotes.Name = "Remotes"
local function remote(className, name)
	local r = Instance.new(className)
	r.Name = name
	r.Parent = remotes
	return r
end
remote("RemoteEvent", "RequestCar")
remote("RemoteFunction", "Garage")
remote("RemoteFunction", "GetProfile")
remote("RemoteEvent", "Profile")
remote("RemoteEvent", "RaceState")
remote("RemoteEvent", "CancelRace")
remote("RemoteEvent", "PoliceState")
remote("RemoteEvent", "Notify")
remote("RemoteEvent", "OpenPanel")
remotes.Parent = shared

------------------------------------------------------------------------
-- Carte, ambiance
------------------------------------------------------------------------
local map = MapBuilder.build()

Lighting.ClockTime = Config.World.startClock
Lighting.Brightness = 2
Lighting.OutdoorAmbient = Color3.fromRGB(90, 95, 115)
Lighting.Ambient = Color3.fromRGB(40, 42, 52)
if not Lighting:FindFirstChildOfClass("Atmosphere") then
	local atmosphere = Instance.new("Atmosphere")
	atmosphere.Density = 0.32
	atmosphere.Haze = 1.2
	atmosphere.Color = Color3.fromRGB(150, 160, 190)
	atmosphere.Parent = Lighting
end
if not Lighting:FindFirstChildOfClass("BloomEffect") then
	local bloom = Instance.new("BloomEffect")
	bloom.Intensity = 0.6
	bloom.Size = 30
	bloom.Threshold = 1.6
	bloom.Parent = Lighting
end

------------------------------------------------------------------------
-- Voitures des joueurs
------------------------------------------------------------------------
local carsFolder = Instance.new("Folder")
carsFolder.Name = "Voitures"
carsFolder.Parent = workspace

local cars = {}
local lastRequest = {}

local function getCar(player)
	local car = cars[player]
	if car and car.Parent and car.PrimaryPart then
		return car
	end
	cars[player] = nil
	return nil
end

local function getHumanoid(player)
	local character = player.Character
	return character and character:FindFirstChildOfClass("Humanoid")
end

local function isDriving(player)
	local car = getCar(player)
	local humanoid = getHumanoid(player)
	local seat = car and car:FindFirstChild("Siege")
	return seat ~= nil and humanoid ~= nil and seat.Occupant == humanoid
end

local function notify(player, text)
	remotes.Notify:FireClient(player, text)
end

-- mode : "spawn" (près du joueur), "reset" ou "replace" (à l'endroit de la voiture actuelle)
local function spawnCar(player, mode)
	local profile = Data.get(player)
	local humanoid = getHumanoid(player)
	local root = player.Character and player.Character:FindFirstChild("HumanoidRootPart")
	if not (profile and humanoid and root) or humanoid.Health <= 0 then
		return
	end

	local current = getCar(player)
	local refCFrame = root.CFrame
	if current and mode ~= "spawn" then
		refCFrame = current.PrimaryPart.CFrame
	end
	local point, dir = Roads.nearest(refCFrame.Position)
	if dir:Dot(refCFrame.LookVector) < 0 then
		dir = -dir
	end
	-- Voie de droite
	local right = dir:Cross(Vector3.new(0, 1, 0))
	local pos = point + right * 9 + Vector3.new(0, Roads.TOP + 4, 0)

	if current then
		current:Destroy()
	end
	local def = Config.carById(profile.selected) or Config.Cars[1]
	local car = CarFactory.build(def, player, Config.KMH_PER_STUD)
	car:PivotTo(CFrame.lookAt(pos, pos + dir))
	car.Parent = carsFolder
	cars[player] = car
	car.PrimaryPart:SetNetworkOwner(player)

	local night = Lighting.ClockTime >= 18.5 or Lighting.ClockTime < 6.5
	for _, light in ipairs(car:GetDescendants()) do
		if light:IsA("Light") then
			light.Enabled = night
		end
	end

	local seat = car:FindFirstChild("Siege")
	task.defer(function()
		if seat and seat.Parent and humanoid.Parent and humanoid.Health > 0 then
			seat:Sit(humanoid)
		end
	end)
	return car
end

remotes.RequestCar.OnServerEvent:Connect(function(player, mode)
	if mode ~= "spawn" and mode ~= "reset" then
		return
	end
	if os.clock() - (lastRequest[player] or 0) < 1.5 then
		return
	end
	lastRequest[player] = os.clock()
	if mode == "reset" and not getCar(player) then
		mode = "spawn"
	end
	spawnCar(player, mode)
end)

map.carPrompt.Triggered:Connect(function(player)
	spawnCar(player, "spawn")
end)
map.garagePrompt.Triggered:Connect(function(player)
	remotes.OpenPanel:FireClient(player, "garage")
end)

------------------------------------------------------------------------
-- Garage
------------------------------------------------------------------------
remotes.GetProfile.OnServerInvoke = function(player)
	return Data.waitFor(player, 15)
end

remotes.Garage.OnServerInvoke = function(player, action, id)
	local profile = Data.get(player)
	local def = type(id) == "string" and Config.carById(id)
	if not (profile and def) then
		return false, "Voiture inconnue."
	end
	if action == "buy" then
		if profile.owned[id] then
			return false, "Tu as déjà cette voiture."
		end
		if profile.money < def.price then
			return false, "Pas assez d'argent."
		end
		profile.money -= def.price
		profile.owned[id] = true
		profile.selected = id
		Data.changed(player)
		Data.save(player)
		if getCar(player) and not Races.inRace(player) then
			spawnCar(player, "replace")
		end
		return true, def.name .. " achetée !"
	elseif action == "select" then
		if not profile.owned[id] then
			return false, "Achète d'abord cette voiture."
		end
		profile.selected = id
		Data.changed(player)
		if getCar(player) and not Races.inRace(player) then
			spawnCar(player, "replace")
		end
		return true, def.name .. " sélectionnée."
	end
	return false, "Action inconnue."
end

------------------------------------------------------------------------
-- Modules de jeu
------------------------------------------------------------------------
local context = {
	remotes = remotes,
	Data = Data,
	getCar = getCar,
	isDriving = isDriving,
	inRace = Races.inRace,
	Police = Police,
	notify = notify,
}

Data.init(remotes)
Races.init(context)
Police.init(context)
Data.start()

Players.PlayerRemoving:Connect(function(player)
	local car = cars[player]
	if car then
		car:Destroy()
	end
	cars[player] = nil
	lastRequest[player] = nil
end)

------------------------------------------------------------------------
-- Cycle jour / nuit et éclairage
------------------------------------------------------------------------
task.spawn(function()
	local wasNight = nil
	while true do
		local dt = task.wait(1)
		Lighting.ClockTime = (Lighting.ClockTime + dt * 24 / Config.World.dayLengthSeconds) % 24
		local night = Lighting.ClockTime >= 18.5 or Lighting.ClockTime < 6.5
		if night ~= wasNight then
			wasNight = night
			for _, light in ipairs(CollectionService:GetTagged("NightLight")) do
				light.Enabled = night
			end
		end
	end
end)

print("[Rupture] Le Méridien est prêt.")
]=])
install(dossier_server, "MapBuilder", "ModuleScript", [=[
-- Génère la carte au lancement du serveur : terrain, routes, ville, forêt, lampadaires, garage.
-- Tout est créé par script : aucun modèle à importer.

local CollectionService = game:GetService("CollectionService")
local ReplicatedStorage = game:GetService("ReplicatedStorage")

local shared = ReplicatedStorage:WaitForChild("Rupture")
local Roads = require(shared:WaitForChild("Roads"))

local MapBuilder = {}

local W = Roads.WIDTH
local UP = Vector3.new(0, 1, 0)
local ASPHALT = Color3.fromRGB(48, 50, 56)
local rng = Random.new(1987)

local function part(props, parent)
	local p = Instance.new(props.ClassName or "Part")
	props.ClassName = nil
	p.Anchored = true
	p.TopSurface = Enum.SurfaceType.Smooth
	p.BottomSurface = Enum.SurfaceType.Smooth
	for k, v in pairs(props) do
		p[k] = v
	end
	p.Parent = parent
	return p
end

local function folder(name, parent)
	local f = Instance.new("Folder")
	f.Name = name
	f.Parent = parent
	return f
end

local function nightLight(className, parent, props)
	local light = Instance.new(className)
	for k, v in pairs(props) do
		light[k] = v
	end
	light.Parent = parent
	CollectionService:AddTag(light, "NightLight")
	return light
end

local function buildTerrain()
	local terrain = workspace.Terrain
	terrain:Clear()
	-- Herbe partout, dessus à y = 0
	terrain:FillBlock(CFrame.new(0, -10, 0), Vector3.new(2400, 20, 2400), Enum.Material.Grass)
	-- Sol urbain sous la ville (quart sud-ouest)
	terrain:FillBlock(CFrame.new(-400, -10, -400), Vector3.new(800, 20, 800), Enum.Material.Pavement)
	-- Plage puis mer au nord
	terrain:FillBlock(CFrame.new(0, -10, 1050), Vector3.new(2400, 20, 300), Enum.Material.Sand)
	terrain:FillBlock(CFrame.new(0, -24, 1500), Vector3.new(2400, 8, 600), Enum.Material.Sand)
	terrain:FillBlock(CFrame.new(0, -10, 1500), Vector3.new(2400, 20, 600), Enum.Material.Water)
end

local function buildRoads(parent)
	local roads = folder("Routes", parent)
	local lines = folder("Marquage", parent)
	local y = Roads.TOP - 0.5

	for _, seg in ipairs(Roads.Segments) do
		local a, b = seg.a, seg.b
		local length = (b - a).Magnitude
		local dir = (b - a).Unit
		local mid = (a + b) / 2 + Vector3.new(0, y, 0)
		local cf = CFrame.lookAt(mid, mid + dir)
		part({ Name = "Route", Size = Vector3.new(W, 1, length), CFrame = cf, Color = ASPHALT, Material = Enum.Material.Asphalt }, roads)

		-- Pointillés au centre (ignorés par les rayons des roues)
		local count = math.floor((length - 30) / 22)
		for i = 0, count - 1 do
			local z = -length / 2 + 20 + i * 22
			part({
				Name = "Pointille",
				Size = Vector3.new(0.8, 0.1, 10),
				CFrame = cf * CFrame.new(0, 0.55, z),
				Color = Color3.fromRGB(235, 225, 190),
				Material = Enum.Material.SmoothPlastic,
				CanCollide = false,
				CanQuery = false,
				CanTouch = false,
			}, lines)
		end
	end

	-- Disques aux sommets pour boucher les angles et les carrefours
	for _, line in ipairs(Roads.Lines) do
		for _, v in ipairs(line.points) do
			part({
				Name = "Carrefour",
				Shape = Enum.PartType.Cylinder,
				Size = Vector3.new(1, W, W),
				CFrame = CFrame.new(v + Vector3.new(0, y, 0)) * CFrame.Angles(0, 0, math.pi / 2),
				Color = ASPHALT,
				Material = Enum.Material.Asphalt,
			}, roads)
		end
	end
end

local function lamp(parent, pos, facing)
	local model = Instance.new("Model")
	model.Name = "Lampadaire"
	part({ Name = "Mat", Size = Vector3.new(0.8, 18, 0.8), CFrame = CFrame.new(pos + Vector3.new(0, 9, 0)), Color = Color3.fromRGB(40, 42, 48), Material = Enum.Material.Metal }, model)
	part({
		Name = "Bras",
		Size = Vector3.new(0.5, 0.5, 4),
		CFrame = CFrame.lookAt(pos + Vector3.new(0, 18, 0) + facing * 2, pos + Vector3.new(0, 18, 0) + facing * 4),
		Color = Color3.fromRGB(40, 42, 48),
		Material = Enum.Material.Metal,
	}, model)
	local head = part({
		Name = "Lampe",
		Size = Vector3.new(1.6, 0.5, 1.6),
		CFrame = CFrame.new(pos + Vector3.new(0, 17.7, 0) + facing * 4),
		Color = Color3.fromRGB(255, 205, 130),
		Material = Enum.Material.Neon,
		CanCollide = false,
	}, model)
	nightLight("PointLight", head, { Range = 55, Brightness = 1.6, Color = Color3.fromRGB(255, 196, 120), Shadows = false })
	model.Parent = parent
end

local function buildLights(parent)
	local lamps = folder("Lampadaires", parent)
	local spacing = 150
	for _, seg in ipairs(Roads.Segments) do
		if seg.line.lights then
			local length = (seg.b - seg.a).Magnitude
			local dir = (seg.b - seg.a).Unit
			local right = dir:Cross(UP)
			local side = 1
			local t = 60
			while t < length - 40 do
				local pos = seg.a + dir * t + right * side * (W / 2 + 3)
				lamp(lamps, pos, -right * side)
				side = -side
				t += spacing
			end
		end
	end
end

local WINDOW_COLORS = {
	Color3.fromRGB(255, 210, 140),
	Color3.fromRGB(140, 200, 255),
	Color3.fromRGB(255, 120, 200),
	Color3.fromRGB(255, 240, 200),
}

local function building(parent, center, size)
	local model = Instance.new("Model")
	model.Name = "Immeuble"
	local shade = rng:NextInteger(38, 70)
	part({
		Name = "Facade",
		Size = size,
		CFrame = CFrame.new(center + Vector3.new(0, size.Y / 2, 0)),
		Color = Color3.fromRGB(shade, shade, shade + 8),
		Material = Enum.Material.Concrete,
	}, model)
	-- Bandes lumineuses : les étages éclairés la nuit
	local floors = math.floor(size.Y / 14)
	local color = WINDOW_COLORS[rng:NextInteger(1, #WINDOW_COLORS)]
	for f = 1, floors do
		if rng:NextNumber() < 0.7 then
			part({
				Name = "Fenetres",
				Size = Vector3.new(size.X + 0.3, 2.2, size.Z + 0.3),
				CFrame = CFrame.new(center + Vector3.new(0, f * 14 - 4, 0)),
				Color = color,
				Material = Enum.Material.Neon,
				Transparency = 0.15,
				CanCollide = false,
				CanQuery = false,
				CanTouch = false,
			}, model)
		end
	end
	model.Parent = parent
end

local function buildCity(parent)
	local city = folder("Ville", parent)
	local streets = { -800, -600, -400, -200 }
	for _, gx in ipairs(streets) do
		for _, gz in ipairs(streets) do
			local c = Vector3.new(gx + 100, 0, gz + 100)
			part({
				Name = "Trottoir",
				Size = Vector3.new(156, 1.4, 156),
				CFrame = CFrame.new(c + Vector3.new(0, 0.7, 0)),
				Color = Color3.fromRGB(120, 120, 126),
				Material = Enum.Material.Concrete,
			}, city)
			for _, ox in ipairs({ -38, 38 }) do
				for _, oz in ipairs({ -38, 38 }) do
					local size = Vector3.new(rng:NextInteger(52, 68), rng:NextInteger(30, 150), rng:NextInteger(52, 68))
					building(city, c + Vector3.new(ox, 1.4, oz), size)
				end
			end
		end
	end
end

local function tree(parent, pos)
	local model = Instance.new("Model")
	model.Name = "Arbre"
	local h = rng:NextNumber(10, 18)
	part({
		Name = "Tronc",
		Shape = Enum.PartType.Cylinder,
		Size = Vector3.new(h, 2, 2),
		CFrame = CFrame.new(pos + Vector3.new(0, h / 2, 0)) * CFrame.Angles(0, 0, math.pi / 2),
		Color = Color3.fromRGB(90, 62, 40),
		Material = Enum.Material.Wood,
	}, model)
	local r = rng:NextNumber(9, 14)
	part({
		Name = "Feuillage",
		Shape = Enum.PartType.Ball,
		Size = Vector3.new(r, r, r),
		CFrame = CFrame.new(pos + Vector3.new(0, h + r * 0.3, 0)),
		Color = Color3.fromRGB(rng:NextInteger(30, 60), rng:NextInteger(90, 125), rng:NextInteger(35, 60)),
		Material = Enum.Material.Grass,
	}, model)
	model.Parent = parent
end

local function inHub(pos)
	return pos.X > 25 and pos.X < 160 and pos.Z > 25 and pos.Z < 160
end

local function buildNature(parent)
	local trees = folder("Arbres", parent)
	-- Forêt dense au nord-ouest, arbres épars ailleurs hors de la ville
	local zones = {
		{ minX = -1150, maxX = -10, minZ = 10, maxZ = 880, count = 260 },
		{ minX = 10, maxX = 1150, minZ = -1150, maxZ = -10, count = 110 },
		{ minX = 10, maxX = 1150, minZ = 10, maxZ = 880, count = 70 },
		{ minX = -1150, maxX = -840, minZ = -1150, maxZ = 0, count = 40 },
	}
	for _, zone in ipairs(zones) do
		local placed, tries = 0, 0
		while placed < zone.count and tries < zone.count * 10 do
			tries += 1
			local pos = Vector3.new(rng:NextNumber(zone.minX, zone.maxX), 0, rng:NextNumber(zone.minZ, zone.maxZ))
			if Roads.distance(pos) > W / 2 + 12 and not inHub(pos) and (pos - Vector3.new(400, 0, 150)).Magnitude > 60 then
				tree(trees, pos)
				placed += 1
			end
		end
	end
end

local function buildHub(parent)
	local hub = folder("Garage", parent)
	part({
		Name = "Parking",
		Size = Vector3.new(120, 1, 120),
		CFrame = CFrame.new(90, 0.5, 90),
		Color = Color3.fromRGB(60, 62, 70),
		Material = Enum.Material.Asphalt,
	}, hub)

	local garage = part({
		Name = "Batiment",
		Size = Vector3.new(44, 22, 34),
		CFrame = CFrame.new(118, 12, 120),
		Color = Color3.fromRGB(28, 30, 38),
		Material = Enum.Material.Metal,
	}, hub)
	local sign = Instance.new("SurfaceGui")
	sign.Face = Enum.NormalId.Front
	sign.SizingMode = Enum.SurfaceGuiSizingMode.PixelsPerStud
	sign.PixelsPerStud = 20
	sign.LightInfluence = 0
	sign.Parent = garage
	local text = Instance.new("TextLabel")
	text.Size = UDim2.fromScale(1, 0.4)
	text.Position = UDim2.fromScale(0, 0.08)
	text.BackgroundTransparency = 1
	text.Text = "GARAGE"
	text.TextScaled = true
	text.Font = Enum.Font.GothamBlack
	text.TextColor3 = Color3.fromRGB(255, 140, 40)
	text.Parent = sign

	local door = part({
		Name = "Porte",
		Size = Vector3.new(20, 12, 1),
		CFrame = CFrame.new(118, 7, 102.6),
		Color = Color3.fromRGB(255, 140, 40),
		Material = Enum.Material.Neon,
		Transparency = 0.4,
		CanCollide = false,
	}, hub)
	nightLight("PointLight", door, { Range = 40, Brightness = 2, Color = Color3.fromRGB(255, 150, 60) })
	local garagePrompt = Instance.new("ProximityPrompt")
	garagePrompt.ActionText = "Ouvrir le garage"
	garagePrompt.ObjectText = "Garage"
	garagePrompt.KeyboardKeyCode = Enum.KeyCode.E
	garagePrompt.GamepadKeyCode = Enum.KeyCode.ButtonB
	garagePrompt.MaxActivationDistance = 22
	garagePrompt.RequiresLineOfSight = false
	garagePrompt.Parent = door

	local pad = part({
		Name = "Borne",
		Size = Vector3.new(3, 5, 3),
		CFrame = CFrame.new(50, 3.5, 75),
		Color = Color3.fromRGB(255, 140, 40),
		Material = Enum.Material.Neon,
	}, hub)
	local carPrompt = Instance.new("ProximityPrompt")
	carPrompt.ActionText = "Sortir ma voiture"
	carPrompt.ObjectText = "Borne"
	carPrompt.KeyboardKeyCode = Enum.KeyCode.E
	carPrompt.GamepadKeyCode = Enum.KeyCode.ButtonB
	carPrompt.MaxActivationDistance = 14
	carPrompt.RequiresLineOfSight = false
	carPrompt.Parent = pad

	local spawn = Instance.new("SpawnLocation")
	spawn.Name = "Depart"
	spawn.Anchored = true
	spawn.Size = Vector3.new(12, 1, 12)
	spawn.CFrame = CFrame.new(70, 1.5, 60)
	spawn.Color = Color3.fromRGB(255, 140, 40)
	spawn.Material = Enum.Material.SmoothPlastic
	spawn.Neutral = true
	spawn.Duration = 0
	spawn.TopSurface = Enum.SurfaceType.Smooth
	spawn.Parent = hub

	return garagePrompt, carPrompt
end

local function buildExtras(parent)
	local extras = folder("Decor", parent)
	-- Tremplin en dehors des routes, près de l'avenue Est-Ouest
	part({
		ClassName = "WedgePart",
		Name = "Tremplin",
		Size = Vector3.new(30, 7, 44),
		CFrame = CFrame.lookAt(Vector3.new(400, 3.5, 150), Vector3.new(401, 3.5, 150)),
		Color = Color3.fromRGB(255, 140, 40),
		Material = Enum.Material.DiamondPlate,
	}, extras)

	-- Murs invisibles au bord du monde
	local edge, h = 1190, 80
	for _, w in ipairs({
		{ Vector3.new(edge, h / 2, 0), Vector3.new(4, h, 2400) },
		{ Vector3.new(-edge, h / 2, 0), Vector3.new(4, h, 2400) },
		{ Vector3.new(0, h / 2, -edge), Vector3.new(2400, h, 4) },
		{ Vector3.new(0, h / 2, edge), Vector3.new(2400, h, 4) },
	}) do
		part({ Name = "Limite", Size = w[2], CFrame = CFrame.new(w[1]), Transparency = 1 }, extras)
	end
end

function MapBuilder.build()
	-- Retire la plaque et le point d'apparition du modèle « Baseplate »
	for _, child in ipairs(workspace:GetChildren()) do
		if child.Name == "Baseplate" or (child:IsA("SpawnLocation")) then
			child:Destroy()
		end
	end
	local old = workspace:FindFirstChild("Meridien")
	if old then
		old:Destroy()
	end

	local map = Instance.new("Folder")
	map.Name = "Meridien"
	buildTerrain()
	buildRoads(map)
	buildLights(map)
	buildCity(map)
	buildNature(map)
	local garagePrompt, carPrompt = buildHub(map)
	buildExtras(map)
	map.Parent = workspace

	return { garagePrompt = garagePrompt, carPrompt = carPrompt }
end

return MapBuilder
]=])
install(dossier_server, "Police", "ModuleScript", [=[
-- Deux patrouilles de police. Un excès de vitesse sous leurs yeux déclenche une poursuite.
-- Sème-les (hors de portée pendant quelques secondes) pour toucher une prime,
-- ou fais-toi arrêter (immobile près d'elles) et paie une amende.
-- Simplification : les voitures de police sont cinématiques et traversent le décor.

local RunService = game:GetService("RunService")
local ReplicatedStorage = game:GetService("ReplicatedStorage")

local shared = ReplicatedStorage:WaitForChild("Rupture")
local Config = require(shared:WaitForChild("Config"))

local Police = {}

local P = Config.Police
local HEIGHT = 3.3 -- hauteur du centre du châssis au-dessus du sol
local BLUE = Color3.fromRGB(40, 90, 255)
local DARK_BLUE = Color3.fromRGB(10, 18, 50)

local ctx = nil
local units = {}
local cooldowns = {}

local function v(x, z)
	return Vector3.new(x, HEIGHT, z)
end

local PATROLS = {
	{ v(-800, -800), v(800, -800), v(800, 800), v(-800, 800) },
	{ v(0, 0), v(0, -800), v(800, -800), v(800, 0), v(0, 0), v(0, 800), v(-800, 800), v(-800, 0) },
}

local function buildModel(name)
	local model = Instance.new("Model")
	model.Name = name
	local function add(partName, size, cframe, color, material, shape)
		local p = Instance.new("Part")
		p.Name = partName
		p.Size = size
		p.CFrame = cframe
		p.Color = color
		p.Material = material or Enum.Material.SmoothPlastic
		p.Shape = shape or Enum.PartType.Block
		p.Anchored = true
		p.CanCollide = false
		p.CanQuery = false
		p.CanTouch = false
		p.TopSurface = Enum.SurfaceType.Smooth
		p.BottomSurface = Enum.SurfaceType.Smooth
		p.Parent = model
		return p
	end
	local chassis = add("Chassis", Vector3.new(7, 1.6, 14), CFrame.new(), Color3.fromRGB(235, 236, 240))
	model.PrimaryPart = chassis
	add("Bande", Vector3.new(7.1, 0.5, 9), CFrame.new(0, 0.2, 0), BLUE)
	add("Habitacle", Vector3.new(6.2, 2.4, 6.6), CFrame.new(0, 2, 1.2), Color3.fromRGB(18, 22, 30), Enum.Material.Glass)
	add("Toit", Vector3.new(6, 0.3, 5.6), CFrame.new(0, 3.35, 1.4), Color3.fromRGB(235, 236, 240))
	local left = add("GyroG", Vector3.new(2.4, 0.6, 1.2), CFrame.new(-1.3, 3.8, 1.4), DARK_BLUE, Enum.Material.Neon)
	local right = add("GyroD", Vector3.new(2.4, 0.6, 1.2), CFrame.new(1.3, 3.8, 1.4), DARK_BLUE, Enum.Material.Neon)
	local glow = Instance.new("PointLight")
	glow.Color = BLUE
	glow.Range = 35
	glow.Brightness = 3
	glow.Enabled = false
	glow.Parent = left
	for _, x in ipairs({ -3.3, 3.3 }) do
		for _, z in ipairs({ -4.6, 4.6 }) do
			add("Roue", Vector3.new(1.4, 3, 3), CFrame.new(x, -1.8, z), Color3.fromRGB(22, 22, 26), nil, Enum.PartType.Cylinder)
		end
	end
	for _, face in ipairs({ Enum.NormalId.Left, Enum.NormalId.Right }) do
		local gui = Instance.new("SurfaceGui")
		gui.Face = face
		gui.SizingMode = Enum.SurfaceGuiSizingMode.PixelsPerStud
		gui.PixelsPerStud = 30
		gui.Parent = chassis
		local label = Instance.new("TextLabel")
		label.Size = UDim2.fromScale(1, 1)
		label.BackgroundTransparency = 1
		label.Text = "POLICE"
		label.TextScaled = true
		label.Font = Enum.Font.GothamBlack
		label.TextColor3 = BLUE
		label.Parent = gui
	end
	return model, left, right, glow
end

local function nearestWaypoint(unit)
	local best, bestD = 1, math.huge
	for i, p in ipairs(unit.path) do
		local d = (p - unit.pos).Magnitude
		if d < bestD then
			best, bestD = i, d
		end
	end
	return best
end

local function send(player, data)
	if player and player.Parent then
		ctx.remotes.PoliceState:FireClient(player, data)
	end
end

local function endChase(unit, data)
	local target = unit.target
	unit.target = nil
	unit.mode = "return"
	unit.wp = nearestWaypoint(unit)
	unit.escape, unit.bust = 0, 0
	if target then
		cooldowns[target] = os.clock()
		send(target, data or { state = "none" })
	end
end

function Police.release(player)
	for _, unit in ipairs(units) do
		if unit.target == player then
			endChase(unit)
		end
	end
end

function Police.isChased(player)
	for _, unit in ipairs(units) do
		if unit.target == player then
			return true
		end
	end
	return false
end

local function flatDistance(a, b)
	return Vector3.new(a.X - b.X, 0, a.Z - b.Z).Magnitude
end

local function move(unit, dt)
	local target, speed
	if unit.mode == "chase" then
		local car = unit.target and ctx.getCar(unit.target)
		if not car then
			endChase(unit)
			return
		end
		local p = car.PrimaryPart.Position
		target, speed = Vector3.new(p.X, HEIGHT, p.Z), P.chaseSpeed
	else
		target = unit.path[unit.wp]
		speed = unit.mode == "return" and P.patrolSpeed * 2 or P.patrolSpeed
		if (target - unit.pos).Magnitude < 4 then
			unit.mode = "patrol"
			unit.wp = unit.wp % #unit.path + 1
			target = unit.path[unit.wp]
		end
	end
	local delta = Vector3.new(target.X - unit.pos.X, 0, target.Z - unit.pos.Z)
	local dist = delta.Magnitude
	if unit.mode == "chase" and dist < 9 then
		dist = 0 -- on reste collé derrière la voiture
	end
	if dist > 0.05 then
		local dir = delta.Unit
		unit.pos += dir * math.min(dist, speed * dt)
		unit.dir = unit.dir:Lerp(dir, math.min(1, dt * 5))
		if unit.dir.Magnitude < 0.01 then
			unit.dir = dir
		end
	end
	unit.model:PivotTo(CFrame.lookAt(unit.pos, unit.pos + unit.dir.Unit))
end

local function tick(unit, dt)
	if unit.mode == "chase" then
		local player = unit.target
		local car = player and ctx.getCar(player)
		if not car or not player.Parent or ctx.inRace(player) then
			endChase(unit)
			return
		end
		local chassis = car.PrimaryPart
		local d = flatDistance(chassis.Position, unit.pos)
		local speed = chassis.AssemblyLinearVelocity.Magnitude

		if d > P.escapeDistance then
			unit.escape += dt
		else
			unit.escape = 0
		end
		if d < P.bustDistance and speed < P.bustSpeed then
			unit.bust += dt
		else
			unit.bust = math.max(0, unit.bust - dt)
		end

		if unit.escape >= P.escapeTime then
			local gained = ctx.Data.addMoney(player, P.escapeBonus)
			endChase(unit, { state = "escaped", amount = gained })
		elseif unit.bust >= P.bustTime then
			local profile = ctx.Data.get(player)
			local fine = profile and math.min(profile.money, P.fine) or 0
			ctx.Data.addMoney(player, -fine)
			endChase(unit, { state = "busted", amount = fine })
		else
			send(player, {
				state = "chase",
				escape = unit.escape / P.escapeTime,
				bust = unit.bust / P.bustTime,
				distance = d,
			})
		end
		return
	end

	-- Patrouille : repère un excès de vitesse à portée
	local limit = P.speedLimitKmh / Config.KMH_PER_STUD
	for _, player in ipairs(game:GetService("Players"):GetPlayers()) do
		local car = ctx.getCar(player)
		if car and ctx.isDriving(player) and not ctx.inRace(player) and not Police.isChased(player)
			and os.clock() - (cooldowns[player] or -math.huge) > P.cooldown then
			local chassis = car.PrimaryPart
			if flatDistance(chassis.Position, unit.pos) < P.sightDistance and chassis.AssemblyLinearVelocity.Magnitude > limit then
				unit.mode = "chase"
				unit.target = player
				unit.escape, unit.bust = 0, 0
				send(player, { state = "start" })
				break
			end
		end
	end
end

function Police.init(context)
	ctx = context
	local folder = Instance.new("Folder")
	folder.Name = "Police"
	folder.Parent = workspace

	for i, path in ipairs(PATROLS) do
		local model, left, right, glow = buildModel("Patrouille" .. i)
		local unit = {
			model = model,
			left = left,
			right = right,
			glow = glow,
			path = path,
			wp = 2,
			pos = path[1],
			dir = (path[2] - path[1]).Unit,
			mode = "patrol",
			escape = 0,
			bust = 0,
			flash = 0,
		}
		model:PivotTo(CFrame.lookAt(unit.pos, unit.pos + unit.dir))
		model.Parent = folder
		table.insert(units, unit)
	end

	RunService.Heartbeat:Connect(function(dt)
		for _, unit in ipairs(units) do
			move(unit, dt)
			-- Gyrophares
			if unit.mode == "chase" then
				unit.flash += dt
				local on = math.floor(unit.flash * 6) % 2 == 0
				unit.left.Color = on and BLUE or DARK_BLUE
				unit.right.Color = on and DARK_BLUE or BLUE
				unit.glow.Enabled = on
			elseif unit.flash ~= 0 then
				unit.flash = 0
				unit.left.Color = DARK_BLUE
				unit.right.Color = DARK_BLUE
				unit.glow.Enabled = false
			end
		end
	end)

	task.spawn(function()
		while true do
			local dt = task.wait(0.1)
			for _, unit in ipairs(units) do
				tick(unit, dt)
			end
		end
	end)

	game:GetService("Players").PlayerRemoving:Connect(function(player)
		Police.release(player)
		cooldowns[player] = nil
	end)
end

return Police
]=])
install(dossier_server, "Races", "ModuleScript", [=[
-- Épreuves contre les six rivaux (façon Blacklist).
-- Rejoins la balise de départ en voiture, lance l'épreuve, passe toutes les balises
-- et bats le chrono du rival pour débloquer le suivant.

local ReplicatedStorage = game:GetService("ReplicatedStorage")
local Players = game:GetService("Players")

local shared = ReplicatedStorage:WaitForChild("Rupture")
local Config = require(shared:WaitForChild("Config"))

local Races = {}

local ctx = nil
local active = {}

local function notify(player, text)
	ctx.remotes.Notify:FireClient(player, text)
end

local function send(player, st, extra)
	local race = st.race
	local data = {
		phase = st.phase,
		raceId = race.id,
		name = race.name,
		rival = race.rival,
		rivalTime = race.rivalTime,
		startAt = st.startAt,
		index = st.idx,
		total = #race.checkpoints,
		target = race.checkpoints[st.idx],
		lap = math.min(race.laps, math.floor((st.idx - 1) / race.perLap) + 1),
		laps = race.laps,
	}
	for k, v in pairs(extra or {}) do
		data[k] = v
	end
	ctx.remotes.RaceState:FireClient(player, data)
end

function Races.inRace(player)
	return active[player] ~= nil
end

function Races.cancel(player, reason)
	local st = active[player]
	if not st then
		return
	end
	active[player] = nil
	local car = ctx.getCar(player)
	if car and car.PrimaryPart.Anchored then
		car.PrimaryPart.Anchored = false
		pcall(function()
			car.PrimaryPart:SetNetworkOwner(player)
		end)
	end
	if player.Parent then
		ctx.remotes.RaceState:FireClient(player, { phase = "none" })
		if reason then
			notify(player, reason)
		end
	end
end

function Races.start(player, race)
	if active[player] then
		notify(player, "Tu es déjà en épreuve.")
		return
	end
	if not ctx.isDriving(player) then
		notify(player, "Monte dans ta voiture pour lancer l'épreuve (touche V).")
		return
	end
	local profile = ctx.Data.get(player)
	if not profile then
		return
	end
	if race.order > profile.rivals + 1 then
		local needed = Config.Races[profile.rivals + 1]
		notify(player, ("Bats d'abord %s (%s)."):format(needed.rival, needed.name))
		return
	end
	if ctx.Police.isChased(player) then
		notify(player, "Sème d'abord la police !")
		return
	end

	local car = ctx.getCar(player)
	local chassis = car.PrimaryPart
	local start, first = race.points[1], race.points[2]
	local pos = start + Vector3.new(0, 4, 0)
	chassis.Anchored = true
	car:PivotTo(CFrame.lookAt(pos, pos + (first - start).Unit))
	chassis.AssemblyLinearVelocity = Vector3.zero
	chassis.AssemblyAngularVelocity = Vector3.zero

	local st = {
		race = race,
		idx = 1,
		phase = "countdown",
		startAt = workspace:GetServerTimeNow() + Config.Race.countdown,
		outSince = nil,
	}
	active[player] = st
	send(player, st)

	task.delay(Config.Race.countdown, function()
		if active[player] ~= st then
			return
		end
		st.phase = "running"
		local current = ctx.getCar(player)
		if current and current.PrimaryPart.Anchored then
			current.PrimaryPart.Anchored = false
			pcall(function()
				current.PrimaryPart:SetNetworkOwner(player)
			end)
		end
		send(player, st)
	end)
end

local function finish(player, st)
	active[player] = nil
	local race = st.race
	local time = workspace:GetServerTimeNow() - st.startAt
	local profile = ctx.Data.get(player)
	if not profile then
		return
	end

	local beat = time <= race.rivalTime
	local alreadyBeaten = race.order <= profile.rivals
	local reward
	if beat and not alreadyBeaten then
		reward = race.reward
	elseif beat then
		reward = race.reward * Config.Economy.repeatShare
	else
		reward = race.reward * Config.Economy.lossShare
	end
	reward = math.floor(reward / 10) * 10

	local newRival = beat and race.order == profile.rivals + 1
	if newRival then
		profile.rivals = race.order
	end
	local best = profile.best[race.id]
	local record = best == nil or time < best
	if record then
		profile.best[race.id] = time
	end
	profile.money += reward
	ctx.Data.changed(player)

	send(player, st, {
		phase = "finished",
		time = time,
		beat = beat,
		reward = reward,
		record = record,
		newRival = newRival,
		champion = newRival and race.order == #Config.Races,
	})
end

function Races.init(context)
	ctx = context

	-- Balises de départ
	local folder = Instance.new("Folder")
	folder.Name = "Epreuves"
	for _, race in ipairs(Config.Races) do
		local start = race.points[1]
		local marker = Instance.new("Part")
		marker.Name = race.id
		marker.Anchored = true
		marker.CanCollide = false
		marker.CanQuery = false
		marker.CanTouch = false
		marker.Shape = Enum.PartType.Cylinder
		marker.Size = Vector3.new(40, 26, 26)
		marker.CFrame = CFrame.new(start + Vector3.new(0, 20, 0)) * CFrame.Angles(0, 0, math.pi / 2)
		marker.Material = Enum.Material.Neon
		marker.Color = Color3.fromRGB(255, 140, 40)
		marker.Transparency = 0.82

		local billboard = Instance.new("BillboardGui")
		billboard.Size = UDim2.fromOffset(240, 60)
		billboard.StudsOffsetWorldSpace = Vector3.new(0, 26, 0)
		billboard.MaxDistance = 600
		billboard.LightInfluence = 0
		billboard.Parent = marker
		local label = Instance.new("TextLabel")
		label.Size = UDim2.fromScale(1, 1)
		label.BackgroundTransparency = 1
		label.Font = Enum.Font.GothamBold
		label.TextScaled = true
		label.TextColor3 = Color3.new(1, 1, 1)
		label.TextStrokeTransparency = 0.4
		label.Text = ("Rival n°%d · %s\n%s"):format(race.rank, race.rival, race.name)
		label.Parent = billboard

		local prompt = Instance.new("ProximityPrompt")
		prompt.ActionText = "Lancer l'épreuve"
		prompt.ObjectText = race.name .. " contre " .. race.rival
		prompt.KeyboardKeyCode = Enum.KeyCode.E
		prompt.GamepadKeyCode = Enum.KeyCode.ButtonB
		prompt.HoldDuration = 0
		prompt.MaxActivationDistance = 28
		prompt.RequiresLineOfSight = false
		-- L'axe local X du cylindre est la verticale : on place l'invite au ras du sol
		local anchor = Instance.new("Attachment")
		anchor.Position = Vector3.new(-17, 0, 0)
		anchor.Parent = marker
		prompt.Parent = anchor
		prompt.Triggered:Connect(function(player)
			Races.start(player, race)
		end)

		marker.Parent = folder
	end
	folder.Parent = workspace

	ctx.remotes.CancelRace.OnServerEvent:Connect(function(player)
		Races.cancel(player, "Épreuve abandonnée.")
	end)
	Players.PlayerRemoving:Connect(function(player)
		active[player] = nil
	end)

	-- Suivi des balises
	task.spawn(function()
		while true do
			task.wait(0.1)
			for player, st in pairs(active) do
				if st.phase == "running" then
					local car = ctx.getCar(player)
					if not car or not ctx.isDriving(player) then
						st.outSince = st.outSince or os.clock()
						if os.clock() - st.outSince > Config.Race.leaveCarTimeout then
							Races.cancel(player, "Épreuve abandonnée : tu as quitté ta voiture.")
						end
					else
						st.outSince = nil
						local pos = car.PrimaryPart.Position
						local target = st.race.checkpoints[st.idx]
						if Vector3.new(pos.X - target.X, 0, pos.Z - target.Z).Magnitude < Config.Race.checkpointRadius then
							st.idx += 1
							if st.idx > #st.race.checkpoints then
								finish(player, st)
							else
								send(player, st)
							end
						end
					end
				end
			end
		end
	end)
end

return Races
]=])

local dossier_client = freshFolder(game:GetService("StarterPlayer"):WaitForChild("StarterPlayerScripts"))
install(dossier_client, "CarController", "LocalScript", [=[
-- Physique de la voiture du joueur (voiture « à rayons ») :
-- chaque roue lance un rayon vers le sol ; on applique ressort + amortisseur,
-- adhérence latérale, moteur et freins sous forme d'impulsions sur le châssis.
-- Le client du conducteur possède la physique de sa voiture (SetNetworkOwner côté serveur).
--
-- Entrées : celles du siège de conduite (ZQSD / flèches, gâchettes de la manette, joystick tactile).
-- Frein à main : Maj gauche, bouton X de la manette, ou le bouton tactile de l'interface.

local Players = game:GetService("Players")
local ReplicatedStorage = game:GetService("ReplicatedStorage")
local RunService = game:GetService("RunService")
local UserInputService = game:GetService("UserInputService")

local player = Players.LocalPlayer
local shared = ReplicatedStorage:WaitForChild("Rupture")
local Config = require(shared:WaitForChild("Config"))
local ClientState = require(shared:WaitForChild("ClientState"))

local D = Config.Driving
local UP = Vector3.new(0, 1, 0)

local car, chassis, seat = nil, nil, nil
local setupCharacter = nil
local wheels = {}
local steer = 0
local rayParams = RaycastParams.new()
rayParams.FilterType = Enum.RaycastFilterType.Exclude

local function currentCar()
	local character = player.Character
	local humanoid = character and character:FindFirstChildOfClass("Humanoid")
	local seatPart = humanoid and humanoid.SeatPart
	if seatPart and seatPart:IsA("VehicleSeat") then
		local model = seatPart.Parent
		if model and model:IsA("Model") and model:GetAttribute("Owner") == player.UserId and model.PrimaryPart then
			return model, seatPart
		end
	end
	return nil, nil
end

local function setup(model, seatPart)
	car, seat = model, seatPart
	setupCharacter = player.Character
	wheels = {}
	steer = 0
	if not model then
		chassis = nil
		return
	end
	chassis = model.PrimaryPart
	for _, child in ipairs(model:GetChildren()) do
		local weld = child:FindFirstChild("Suspension")
		if child:IsA("BasePart") and weld and weld:IsA("Weld") then
			table.insert(wheels, {
				part = child,
				weld = weld,
				offset = child:GetAttribute("Offset"),
				front = child:GetAttribute("Front"),
				spin = 0,
			})
		end
	end
	rayParams.FilterDescendantsInstances = { model, player.Character }
	ClientState.carName = model:GetAttribute("CarName") or ""
end

local function handbrakeDown()
	if ClientState.handbrake then
		return true
	end
	if UserInputService:IsKeyDown(Enum.KeyCode.LeftShift) or UserInputService:IsKeyDown(Enum.KeyCode.RightShift) then
		return true
	end
	local ok, down = pcall(function()
		return UserInputService:IsGamepadButtonDown(Enum.UserInputType.Gamepad1, Enum.KeyCode.ButtonX)
	end)
	return ok and down
end

RunService.Heartbeat:Connect(function(rawDt)
	local model, seatPart = currentCar()
	if model ~= car or (model and player.Character ~= setupCharacter) then
		setup(model, seatPart)
	end
	if not car or not chassis or not chassis.Parent then
		ClientState.inCar = false
		ClientState.speedKmh = 0
		return
	end
	ClientState.inCar = true
	if chassis.Anchored then
		ClientState.speedKmh = 0
		return -- compte à rebours d'une épreuve
	end

	local dt = math.min(rawDt, 1 / 30)
	local cf = chassis.CFrame
	local up, fwd = cf.UpVector, cf.LookVector
	local mass = chassis.AssemblyMass
	local g = workspace.Gravity
	local vel = chassis.AssemblyLinearVelocity
	local fSpeed = vel:Dot(fwd)
	ClientState.speedKmh = vel.Magnitude * Config.KMH_PER_STUD

	local topSpeed = car:GetAttribute("TopSpeed") or 140
	local accel = car:GetAttribute("Accel") or 30
	local grip = car:GetAttribute("Grip") or 1
	local radius = car:GetAttribute("WheelRadius") or 1.5
	local rest = car:GetAttribute("SuspensionRest") or 1
	local rayLength = rest + radius

	local throttle = seat.ThrottleFloat
	local steerInput = seat.SteerFloat
	local handbrake = handbrakeDown()

	-- Direction : braquage réduit avec la vitesse, lissé
	local speedRatio = math.clamp(math.abs(fSpeed) / topSpeed, 0, 1)
	local maxSteer = math.rad(D.maxSteerDeg + (D.minSteerDeg - D.maxSteerDeg) * speedRatio)
	steer += (steerInput * maxSteer - steer) * math.min(1, dt * 8)

	-- Ressort réglé pour ~0,55 stud d'enfoncement au repos
	local wheelMass = mass / 4
	local k = wheelMass * g / 0.55
	local c = 2 * 0.55 * math.sqrt(k * wheelMass)

	local grounded = 0
	for _, w in ipairs(wheels) do
		local origin = cf:PointToWorldSpace(w.offset)
		local hit = workspace:Raycast(origin, -up * rayLength, rayParams)
		local suspension = rest
		local wheelFwd = fwd
		if w.front then
			wheelFwd = CFrame.fromAxisAngle(up, -steer):VectorToWorldSpace(fwd)
		end
		local wheelRight = wheelFwd:Cross(up)

		if hit then
			grounded += 1
			suspension = math.max(0, hit.Distance - radius)
			local compression = rayLength - hit.Distance
			local pointVel = chassis:GetVelocityAtPosition(origin)
			local spring = math.max(0, k * compression - c * pointVel:Dot(up))
			chassis:ApplyImpulseAtPosition(up * spring * dt, origin)

			-- Adhérence latérale, limitée par la charge de la roue
			local tireGrip = grip
			if handbrake and not w.front then
				tireGrip *= D.handbrakeRearGrip
			end
			local lateral = pointVel:Dot(wheelRight)
			local wanted = -lateral * wheelMass * 0.6
			local limit = tireGrip * 1.25 * spring * dt
			local impulse = math.clamp(wanted, -limit, limit)
			chassis:ApplyImpulseAtPosition(wheelRight * impulse, origin + up * 0.6)
		end

		-- Roue visuelle : suspension, braquage, rotation
		w.spin -= fSpeed * dt / radius
		local yaw = w.front and -steer or 0
		w.weld.C0 = CFrame.new(w.offset - Vector3.new(0, suspension, 0)) * CFrame.Angles(0, yaw, 0) * CFrame.Angles(w.spin, 0, 0)
	end

	if grounded > 0 then
		local onGround = grounded / 4
		local force = 0
		if handbrake then
			force = -math.sign(fSpeed) * math.min(math.abs(fSpeed) / dt, D.brakeDecel * 0.5)
		elseif throttle > 0.05 then
			if fSpeed < -2 then
				force = D.brakeDecel
			else
				local ratio = math.clamp(fSpeed / topSpeed, 0, 1)
				force = accel * (1 - ratio * ratio) * throttle
			end
		elseif throttle < -0.05 then
			if fSpeed > 2 then
				force = -D.brakeDecel * -throttle
			elseif fSpeed > -D.reverseSpeed then
				force = -accel * 0.6 * -throttle
			end
		else
			force = -math.sign(fSpeed) * math.min(math.abs(fSpeed) / dt, D.coastDecel)
		end
		local flatFwd = (fwd - up * fwd:Dot(up)).Unit
		chassis:ApplyImpulse(flatFwd * force * mass * dt * onGround)

		-- Appui aérodynamique léger pour rester collé à la route à haute vitesse
		chassis:ApplyImpulse(-up * mass * 30 * speedRatio * dt)
	else
		-- En l'air : on amortit les rotations pour retomber sur les roues
		local ang = chassis.AssemblyAngularVelocity
		chassis.AssemblyAngularVelocity = ang * (1 - math.min(1, dt * 1.5))
	end
end)
]=])
install(dossier_client, "Hud", "LocalScript", [=[
-- Interface : compteur, argent, classement des rivaux, épreuves, garage, police, GPS.
-- Touches : V voiture · R replacer · G garage · M épreuves · Maj frein à main · Espace sortir.
-- Manette : flèche haut voiture · Y replacer · flèche gauche garage · Affichage épreuves · X frein à main.

local Players = game:GetService("Players")
local ReplicatedStorage = game:GetService("ReplicatedStorage")
local RunService = game:GetService("RunService")
local UserInputService = game:GetService("UserInputService")
local ContextActionService = game:GetService("ContextActionService")

local player = Players.LocalPlayer
local shared = ReplicatedStorage:WaitForChild("Rupture")
local Config = require(shared:WaitForChild("Config"))
local ClientState = require(shared:WaitForChild("ClientState"))
local remoteFolder = shared:WaitForChild("Remotes")

local R = {}
for _, name in ipairs({ "RequestCar", "Garage", "GetProfile", "Profile", "RaceState", "CancelRace", "PoliceState", "Notify", "OpenPanel" }) do
	R[name] = remoteFolder:WaitForChild(name)
end

------------------------------------------------------------------------
-- Outils
------------------------------------------------------------------------
local ORANGE = Color3.fromRGB(255, 140, 40)
local PANEL = Color3.fromRGB(12, 14, 20)
local WHITE = Color3.new(1, 1, 1)
local GREY = Color3.fromRGB(170, 175, 190)

local function make(className, props, parent)
	local obj = Instance.new(className)
	for k, v in pairs(props) do
		obj[k] = v
	end
	obj.Parent = parent
	return obj
end

local function corner(obj, radius)
	make("UICorner", { CornerRadius = UDim.new(0, radius or 10) }, obj)
end

local function panel(props, parent)
	props.BackgroundColor3 = props.BackgroundColor3 or PANEL
	props.BackgroundTransparency = props.BackgroundTransparency or 0.2
	props.BorderSizePixel = 0
	local frame = make("Frame", props, parent)
	corner(frame)
	return frame
end

local function text(props, parent)
	props.BackgroundTransparency = 1
	props.Font = props.Font or Enum.Font.GothamBold
	props.TextColor3 = props.TextColor3 or WHITE
	props.TextSize = props.TextSize or 16
	props.TextXAlignment = props.TextXAlignment or Enum.TextXAlignment.Left
	return make("TextLabel", props, parent)
end

local function button(label, props, parent)
	props.BackgroundColor3 = props.BackgroundColor3 or ORANGE
	props.BorderSizePixel = 0
	props.AutoButtonColor = true
	props.Font = Enum.Font.GothamBold
	props.TextSize = props.TextSize or 15
	props.TextColor3 = props.TextColor3 or Color3.fromRGB(20, 12, 4)
	props.Text = label
	local b = make("TextButton", props, parent)
	corner(b, 8)
	return b
end

local function formatTime(t)
	if not t then
		return "—"
	end
	local minutes = math.floor(t / 60)
	return string.format("%d:%04.1f", minutes, t - minutes * 60)
end

local function formatMoney(n)
	local s = tostring(math.floor(n or 0))
	local grouped = s:reverse():gsub("(%d%d%d)", "%1 "):reverse()
	grouped = grouped:gsub("^ ", "")
	return grouped .. " €"
end

local function meters(studs)
	local m = studs * Config.METERS_PER_STUD
	if m >= 1000 then
		return string.format("%.1f km", m / 1000)
	end
	return string.format("%d m", math.floor(m))
end

------------------------------------------------------------------------
-- Écran
------------------------------------------------------------------------
local gui = make("ScreenGui", {
	Name = "RuptureHUD",
	ResetOnSpawn = false,
	ZIndexBehavior = Enum.ZIndexBehavior.Sibling,
}, player:WaitForChild("PlayerGui"))

-- Argent et classement (en haut à gauche)
local info = panel({ AnchorPoint = Vector2.new(0, 0), Position = UDim2.new(0, 16, 0, 12), Size = UDim2.fromOffset(300, 64) }, gui)
local moneyLabel = text({ Position = UDim2.fromOffset(14, 8), Size = UDim2.new(1, -28, 0, 24), TextSize = 22, TextColor3 = ORANGE, Text = "…" }, info)
local rivalLabel = text({ Position = UDim2.fromOffset(14, 36), Size = UDim2.new(1, -28, 0, 20), TextSize = 14, TextColor3 = GREY, Text = "Chargement de la partie…" }, info)

-- Compteur (en bas au centre)
local speedo = panel({ AnchorPoint = Vector2.new(0.5, 1), Position = UDim2.new(0.5, 0, 1, -16), Size = UDim2.fromOffset(190, 84), Visible = false }, gui)
local speedLabel = text({ Size = UDim2.new(1, 0, 0, 52), Position = UDim2.fromOffset(0, 4), TextSize = 46, Font = Enum.Font.GothamBlack, TextXAlignment = Enum.TextXAlignment.Center, Text = "0" }, speedo)
local carLabel = text({ Size = UDim2.new(1, 0, 0, 20), Position = UDim2.fromOffset(0, 56), TextSize = 13, TextColor3 = GREY, TextXAlignment = Enum.TextXAlignment.Center, Text = "km/h" }, speedo)

-- Épreuve en cours (en haut au centre)
local racePanel = panel({ AnchorPoint = Vector2.new(0.5, 0), Position = UDim2.new(0.5, 0, 0, 12), Size = UDim2.fromOffset(340, 86), Visible = false }, gui)
local raceTitle = text({ Position = UDim2.fromOffset(14, 6), Size = UDim2.new(1, -28, 0, 20), TextSize = 14, TextColor3 = ORANGE, Text = "" }, racePanel)
local raceTimer = text({ Position = UDim2.fromOffset(14, 26), Size = UDim2.new(1, -28, 0, 32), TextSize = 30, Font = Enum.Font.GothamBlack, Text = "0:00.0" }, racePanel)
local raceInfo = text({ Position = UDim2.fromOffset(14, 60), Size = UDim2.new(1, -28, 0, 18), TextSize = 13, TextColor3 = GREY, Text = "" }, racePanel)

local countdownLabel = text({
	AnchorPoint = Vector2.new(0.5, 0.5),
	Position = UDim2.fromScale(0.5, 0.38),
	Size = UDim2.fromOffset(400, 140),
	TextSize = 120,
	Font = Enum.Font.GothamBlack,
	TextXAlignment = Enum.TextXAlignment.Center,
	TextStrokeTransparency = 0.3,
	Visible = false,
	Text = "",
}, gui)

-- Police
local policePanel = panel({
	AnchorPoint = Vector2.new(0.5, 0),
	Position = UDim2.new(0.5, 0, 0, 108),
	Size = UDim2.fromOffset(340, 72),
	BackgroundColor3 = Color3.fromRGB(20, 30, 90),
	Visible = false,
}, gui)
local policeTitle = text({ Position = UDim2.fromOffset(14, 6), Size = UDim2.new(1, -28, 0, 22), TextSize = 18, Font = Enum.Font.GothamBlack, Text = "POURSUITE" }, policePanel)
local function bar(y, color, caption)
	text({ Position = UDim2.fromOffset(14, y), Size = UDim2.fromOffset(70, 14), TextSize = 12, TextColor3 = GREY, Text = caption }, policePanel)
	local back = make("Frame", { Position = UDim2.fromOffset(86, y + 2), Size = UDim2.new(1, -100, 0, 10), BackgroundColor3 = Color3.fromRGB(0, 0, 0), BackgroundTransparency = 0.5, BorderSizePixel = 0 }, policePanel)
	corner(back, 5)
	local fill = make("Frame", { Size = UDim2.fromScale(0, 1), BackgroundColor3 = color, BorderSizePixel = 0 }, back)
	corner(fill, 5)
	return fill
end
local escapeBar = bar(32, Color3.fromRGB(80, 220, 120), "Semer")
local bustBar = bar(50, Color3.fromRGB(240, 70, 70), "Arrestation")

-- Messages
local toast = panel({ AnchorPoint = Vector2.new(0.5, 0), Position = UDim2.new(0.5, 0, 0.22, 0), Size = UDim2.fromOffset(420, 46), Visible = false }, gui)
local toastLabel = text({ Size = UDim2.new(1, -24, 1, 0), Position = UDim2.fromOffset(12, 0), TextSize = 16, TextWrapped = true, TextXAlignment = Enum.TextXAlignment.Center, Text = "" }, toast)
local toastId = 0
local function showToast(message, duration)
	toastId += 1
	local id = toastId
	toastLabel.Text = message
	toast.Size = UDim2.fromOffset(420, message:find("\n") and 70 or 46)
	toast.Visible = true
	task.delay(duration or 4, function()
		if toastId == id then
			toast.Visible = false
		end
	end)
end

-- Boutons (à droite) : utiles à la souris et sur mobile
local buttons = make("Frame", { AnchorPoint = Vector2.new(1, 0.5), Position = UDim2.new(1, -14, 0.45, 0), Size = UDim2.fromOffset(150, 300), BackgroundTransparency = 1 }, gui)
make("UIListLayout", { Padding = UDim.new(0, 8), SortOrder = Enum.SortOrder.LayoutOrder, VerticalAlignment = Enum.VerticalAlignment.Center }, buttons)
local function sideButton(label, order)
	return button(label, { Size = UDim2.new(1, 0, 0, 38), LayoutOrder = order, BackgroundTransparency = 0.1 }, buttons)
end
local carButton = sideButton("Voiture  [V]", 1)
local resetButton = sideButton("Replacer  [R]", 2)
local garageButton = sideButton("Garage  [G]", 3)
local racesButton = sideButton("Épreuves  [M]", 4)
local cancelButton = sideButton("Abandonner", 5)
cancelButton.BackgroundColor3 = Color3.fromRGB(200, 60, 60)
cancelButton.Visible = false
local handbrakeButton = sideButton("Frein à main", 6)
handbrakeButton.BackgroundColor3 = Color3.fromRGB(230, 230, 235)
handbrakeButton.Visible = UserInputService.TouchEnabled

------------------------------------------------------------------------
-- Fenêtres : garage et épreuves
------------------------------------------------------------------------
local function modal(title)
	local frame = panel({ AnchorPoint = Vector2.new(0.5, 0.5), Position = UDim2.fromScale(0.5, 0.5), Size = UDim2.new(0, 560, 0.8, 0), BackgroundTransparency = 0.05, Visible = false, ZIndex = 5 }, gui)
	make("UISizeConstraint", { MaxSize = Vector2.new(560, 520) }, frame)
	text({ Position = UDim2.fromOffset(18, 12), Size = UDim2.new(1, -80, 0, 30), TextSize = 24, Font = Enum.Font.GothamBlack, Text = title, ZIndex = 5 }, frame)
	local close = button("X", { AnchorPoint = Vector2.new(1, 0), Position = UDim2.new(1, -12, 0, 12), Size = UDim2.fromOffset(34, 34), ZIndex = 6 }, frame)
	close.MouseButton1Click:Connect(function()
		frame.Visible = false
	end)
	local list = make("ScrollingFrame", {
		Position = UDim2.fromOffset(12, 56),
		Size = UDim2.new(1, -24, 1, -68),
		BackgroundTransparency = 1,
		BorderSizePixel = 0,
		ScrollBarThickness = 6,
		AutomaticCanvasSize = Enum.AutomaticSize.Y,
		CanvasSize = UDim2.new(),
		ZIndex = 5,
	}, frame)
	make("UIListLayout", { Padding = UDim.new(0, 8), SortOrder = Enum.SortOrder.LayoutOrder }, list)
	return frame, list
end

local garageFrame, garageList = modal("Garage")
local racesFrame, racesList = modal("Épreuves · Classement des rivaux")

local profile = nil
local waypoint = nil -- { pos, label }

local function clear(list)
	for _, child in ipairs(list:GetChildren()) do
		if child:IsA("GuiObject") then
			child:Destroy()
		end
	end
end

local function statBar(parent, y, caption, value)
	text({ Position = UDim2.fromOffset(12, y), Size = UDim2.fromOffset(100, 14), TextSize = 12, TextColor3 = GREY, Text = caption, ZIndex = 6 }, parent)
	local back = make("Frame", { Position = UDim2.fromOffset(112, y + 3), Size = UDim2.fromOffset(200, 8), BackgroundColor3 = Color3.new(0, 0, 0), BackgroundTransparency = 0.4, BorderSizePixel = 0, ZIndex = 6 }, parent)
	corner(back, 4)
	local fill = make("Frame", { Size = UDim2.fromScale(math.clamp(value, 0.05, 1), 1), BackgroundColor3 = ORANGE, BorderSizePixel = 0, ZIndex = 7 }, back)
	corner(fill, 4)
end

local function renderGarage()
	clear(garageList)
	if not profile then
		return
	end
	for i, def in ipairs(Config.Cars) do
		local row = panel({ Size = UDim2.new(1, -8, 0, 104), LayoutOrder = i, BackgroundColor3 = Color3.fromRGB(28, 30, 40), BackgroundTransparency = 0, ZIndex = 5 }, garageList)
		local swatch = make("Frame", { Position = UDim2.fromOffset(12, 14), Size = UDim2.fromOffset(10, 22), BackgroundColor3 = def.color, BorderSizePixel = 0, ZIndex = 6 }, row)
		corner(swatch, 3)
		text({ Position = UDim2.fromOffset(30, 12), Size = UDim2.fromOffset(300, 26), TextSize = 19, Text = def.name, ZIndex = 6 }, row)
		statBar(row, 44, ("Vitesse %d km/h"):format(def.topSpeed), (def.topSpeed - 100) / 150)
		statBar(row, 62, "Accélération", def.accel / 65)
		statBar(row, 80, "Adhérence", (def.grip - 0.7) / 0.8)

		local owned = profile.owned[def.id]
		local selected = profile.selected == def.id
		local label, action, color
		if selected then
			label, color = "Au volant", Color3.fromRGB(80, 200, 120)
		elseif owned then
			label, action = "Choisir", "select"
		else
			label, action = "Acheter · " .. formatMoney(def.price), "buy"
			if profile.money < def.price then
				color = Color3.fromRGB(110, 110, 120)
			end
		end
		local b = button(label, { AnchorPoint = Vector2.new(1, 0.5), Position = UDim2.new(1, -12, 0.5, 0), Size = UDim2.fromOffset(170, 40), ZIndex = 6 }, row)
		if color then
			b.BackgroundColor3 = color
		end
		if action then
			b.MouseButton1Click:Connect(function()
				local ok, message = R.Garage:InvokeServer(action, def.id)
				showToast(message or (ok and "C'est fait." or "Impossible."))
			end)
		end
	end
end

local function renderRaces()
	clear(racesList)
	if not profile then
		return
	end
	for i, race in ipairs(Config.Races) do
		local beaten = race.order <= profile.rivals
		local available = race.order <= profile.rivals + 1
		local row = panel({ Size = UDim2.new(1, -8, 0, 84), LayoutOrder = i, BackgroundColor3 = Color3.fromRGB(28, 30, 40), BackgroundTransparency = 0, ZIndex = 5 }, racesList)
		text({
			Position = UDim2.fromOffset(12, 8),
			Size = UDim2.fromOffset(340, 24),
			TextSize = 18,
			Text = ("n°%d · %s"):format(race.rank, race.rival),
			TextColor3 = beaten and Color3.fromRGB(120, 220, 140) or (available and ORANGE or GREY),
			ZIndex = 6,
		}, row)
		local laps = race.laps > 1 and (" · %d tours"):format(race.laps) or ""
		text({ Position = UDim2.fromOffset(12, 32), Size = UDim2.fromOffset(340, 18), TextSize = 14, Text = race.name .. laps .. " · " .. meters(race.length), ZIndex = 6 }, row)
		text({
			Position = UDim2.fromOffset(12, 54),
			Size = UDim2.fromOffset(340, 18),
			TextSize = 13,
			TextColor3 = GREY,
			Text = ("Chrono à battre %s · Ton record %s · Prime %s"):format(formatTime(race.rivalTime), formatTime(profile.best[race.id]), formatMoney(race.reward)),
			ZIndex = 6,
		}, row)
		local label = beaten and "GPS · Rejouer" or (available and "GPS · Défier" or "Verrouillé")
		local b = button(label, { AnchorPoint = Vector2.new(1, 0.5), Position = UDim2.new(1, -12, 0.5, 0), Size = UDim2.fromOffset(140, 40), ZIndex = 6 }, row)
		if not available then
			b.BackgroundColor3 = Color3.fromRGB(110, 110, 120)
		else
			b.MouseButton1Click:Connect(function()
				waypoint = { pos = race.points[1], label = race.name }
				racesFrame.Visible = false
				showToast("GPS : départ de « " .. race.name .. " ». Arrête-toi dans la balise et appuie sur E.")
			end)
		end
	end
end

local function updateProfile(newProfile)
	profile = newProfile
	if not profile then
		return
	end
	moneyLabel.Text = formatMoney(profile.money)
	local nextRace = Config.Races[profile.rivals + 1]
	if nextRace then
		rivalLabel.Text = ("Rivaux battus %d/%d · Prochain : %s"):format(profile.rivals, #Config.Races, nextRace.rival)
	else
		rivalLabel.Text = "Champion du Méridien !"
	end
	if garageFrame.Visible then
		renderGarage()
	end
	if racesFrame.Visible then
		renderRaces()
	end
end

local function toggleGarage()
	racesFrame.Visible = false
	garageFrame.Visible = not garageFrame.Visible
	if garageFrame.Visible then
		renderGarage()
	end
end

local function toggleRaces()
	garageFrame.Visible = false
	racesFrame.Visible = not racesFrame.Visible
	if racesFrame.Visible then
		renderRaces()
	end
end

------------------------------------------------------------------------
-- Repère 3D (GPS et balises d'épreuve), visible seulement par ce joueur
------------------------------------------------------------------------
local markerAnchor = make("Part", { Name = "RepereGPS", Anchored = true, CanCollide = false, CanQuery = false, CanTouch = false, Transparency = 1, Size = Vector3.one }, workspace)
local markerGui = make("BillboardGui", { AlwaysOnTop = true, Size = UDim2.fromOffset(220, 46), StudsOffsetWorldSpace = Vector3.new(0, 14, 0), LightInfluence = 0, Enabled = false }, markerAnchor)
local markerText = text({ Size = UDim2.fromScale(1, 1), TextSize = 16, TextXAlignment = Enum.TextXAlignment.Center, TextStrokeTransparency = 0.3, Text = "" }, markerGui)
local column = make("Part", {
	Name = "Balise",
	Anchored = true,
	CanCollide = false,
	CanQuery = false,
	CanTouch = false,
	Shape = Enum.PartType.Cylinder,
	Size = Vector3.new(60, Config.Race.checkpointRadius * 2, Config.Race.checkpointRadius * 2),
	Material = Enum.Material.Neon,
	Color = ORANGE,
	Transparency = 1,
}, workspace)

------------------------------------------------------------------------
-- États réseau
------------------------------------------------------------------------
local race = nil

R.Profile.OnClientEvent:Connect(updateProfile)
task.spawn(function()
	local ok, initial = pcall(function()
		return R.GetProfile:InvokeServer()
	end)
	if ok and initial and not profile then
		updateProfile(initial)
	end
end)

R.Notify.OnClientEvent:Connect(function(message)
	showToast(message)
end)

R.OpenPanel.OnClientEvent:Connect(function(name)
	if name == "garage" and not garageFrame.Visible then
		toggleGarage()
	end
end)

R.RaceState.OnClientEvent:Connect(function(data)
	if data.phase == "finished" then
		race = nil
		local lines = {}
		if data.beat then
			table.insert(lines, ("Victoire contre %s ! %s (rival %s)"):format(data.rival, formatTime(data.time), formatTime(data.rivalTime)))
		else
			table.insert(lines, ("%s garde la tête : %s contre %s"):format(data.rival, formatTime(data.time), formatTime(data.rivalTime)))
		end
		local extra = "+" .. formatMoney(data.reward)
		if data.record then
			extra ..= " · Nouveau record"
		end
		if data.champion then
			extra ..= " · Tu es le nouveau n°1 du Méridien !"
		elseif data.newRival then
			extra ..= " · Rival suivant débloqué"
		end
		table.insert(lines, extra)
		showToast(table.concat(lines, "\n"), 7)
	elseif data.phase == "none" then
		race = nil
	else
		race = data
		waypoint = nil
	end
	racePanel.Visible = race ~= nil
	cancelButton.Visible = race ~= nil
	if race then
		raceTitle.Text = ("%s · contre %s"):format(race.name, race.rival)
	end
end)

local police = nil
R.PoliceState.OnClientEvent:Connect(function(data)
	if data.state == "start" then
		police = { escape = 0, bust = 0 }
		showToast("La police t'a vu ! Sème-la ou range-toi.")
	elseif data.state == "chase" then
		police = data
	elseif data.state == "escaped" then
		police = nil
		showToast("Police semée ! Prime : +" .. formatMoney(data.amount))
	elseif data.state == "busted" then
		police = nil
		showToast("Arrêté ! Amende : " .. formatMoney(data.amount))
	else
		police = nil
	end
	policePanel.Visible = police ~= nil
end)

------------------------------------------------------------------------
-- Commandes
------------------------------------------------------------------------
local function requestCar(mode)
	R.RequestCar:FireServer(mode)
end

carButton.MouseButton1Click:Connect(function()
	requestCar("spawn")
end)
resetButton.MouseButton1Click:Connect(function()
	requestCar("reset")
end)
garageButton.MouseButton1Click:Connect(toggleGarage)
racesButton.MouseButton1Click:Connect(toggleRaces)
cancelButton.MouseButton1Click:Connect(function()
	R.CancelRace:FireServer()
end)
handbrakeButton.InputBegan:Connect(function(input)
	if input.UserInputType == Enum.UserInputType.Touch or input.UserInputType == Enum.UserInputType.MouseButton1 then
		ClientState.handbrake = true
	end
end)
handbrakeButton.InputEnded:Connect(function(input)
	if input.UserInputType == Enum.UserInputType.Touch or input.UserInputType == Enum.UserInputType.MouseButton1 then
		ClientState.handbrake = false
	end
end)

local actions = {
	RuptureVoiture = { function() requestCar("spawn") end, Enum.KeyCode.V, Enum.KeyCode.DPadUp },
	RuptureReplacer = { function() requestCar("reset") end, Enum.KeyCode.R, Enum.KeyCode.ButtonY },
	RuptureGarage = { toggleGarage, Enum.KeyCode.G, Enum.KeyCode.DPadLeft },
	RuptureEpreuves = { toggleRaces, Enum.KeyCode.M, Enum.KeyCode.ButtonSelect },
}
for name, spec in pairs(actions) do
	local callback = spec[1]
	ContextActionService:BindAction(name, function(_, state)
		if state == Enum.UserInputState.Begin then
			callback()
		end
		return Enum.ContextActionResult.Sink
	end, false, spec[2], spec[3])
end

------------------------------------------------------------------------
-- Mise à jour à chaque image
------------------------------------------------------------------------
RunService.RenderStepped:Connect(function()
	-- Compteur
	speedo.Visible = ClientState.inCar
	if ClientState.inCar then
		speedLabel.Text = tostring(math.floor(ClientState.speedKmh + 0.5))
		carLabel.Text = "km/h · " .. ClientState.carName
	end

	local now = workspace:GetServerTimeNow()

	-- Épreuve
	if race then
		local remaining = race.startAt - now
		if race.phase == "countdown" or remaining > -0.8 then
			countdownLabel.Visible = true
			countdownLabel.Text = remaining > 0 and tostring(math.ceil(remaining)) or "GO !"
		else
			countdownLabel.Visible = false
		end
		raceTimer.Text = formatTime(math.max(0, now - race.startAt))
		local lap = race.laps > 1 and (" · Tour %d/%d"):format(race.lap, race.laps) or ""
		raceInfo.Text = ("Balise %d/%d%s · Rival %s"):format(race.index, race.total, lap, formatTime(race.rivalTime))
	else
		countdownLabel.Visible = false
	end

	-- Police
	if police then
		escapeBar.Size = UDim2.fromScale(math.clamp(police.escape or 0, 0, 1), 1)
		bustBar.Size = UDim2.fromScale(math.clamp(police.bust or 0, 0, 1), 1)
		policeTitle.Text = (police.bust or 0) > 0.05 and "POURSUITE · Ne t'arrête pas !" or "POURSUITE · Sème la police"
	end

	-- Repère
	local target, label
	if race and race.target then
		target, label = race.target, (race.index == race.total and "Arrivée" or ("Balise %d"):format(race.index))
	elseif waypoint then
		target, label = waypoint.pos, waypoint.label
	end
	local character = player.Character
	local root = character and character:FindFirstChild("HumanoidRootPart")
	if target then
		markerAnchor.Position = target
		column.CFrame = CFrame.new(target + Vector3.new(0, 30, 0)) * CFrame.Angles(0, 0, math.pi / 2)
		column.Transparency = race and 0.8 or 1
		markerGui.Enabled = true
		local distance = root and Vector3.new(root.Position.X - target.X, 0, root.Position.Z - target.Z).Magnitude or 0
		markerText.Text = ("▼ %s · %s"):format(label, meters(distance))
		if waypoint and not race and distance < 30 then
			waypoint = nil
		end
	else
		markerGui.Enabled = false
		column.Transparency = 1
	end
end)

showToast("Bienvenue au Méridien ! Va à la borne orange ou appuie sur V pour sortir ta voiture.", 6)
]=])

print("[Rupture] Installation terminée : clique sur Jouer (F5).")
