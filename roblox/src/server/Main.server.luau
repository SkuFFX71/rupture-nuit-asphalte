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
