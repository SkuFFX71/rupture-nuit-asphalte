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
