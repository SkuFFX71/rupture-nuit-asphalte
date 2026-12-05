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
