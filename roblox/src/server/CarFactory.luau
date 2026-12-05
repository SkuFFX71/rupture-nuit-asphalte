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
